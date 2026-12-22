"""Encoding and decoding for the Hive text protocol."""

# Pure functions only; no I/O.

from __future__ import annotations

import sys
from collections.abc import Callable, Collection

from hive_client.domain.game import GameResult
from hive_client.domain.geometry import TilePointer
from hive_client.domain.moves import Move as MoveRecord
from hive_client.domain.names import (
    LOBBY_MAX_LENGTH,
    NICK_MAX_LENGTH,
    is_valid_name,
)
from hive_client.domain.pieces import PIECE_LETTERS, Piece, PieceKind, Player
from hive_client.wire.messages import (
    MAGIC,
    Ack,
    Command,
    Forfeit,
    IncomingMessage,
    Leave,
    ListRequest,
    Lobbies,
    LobbyStatus,
    Login,
    MoveCommand,
    OpponentStatus,
    Over,
    Ping,
    PlaceCommand,
    Reconnect,
    Reject,
    Rematch,
    Resume,
    Stack,
    Start,
)

_LETTER_TO_KIND: dict[str, PieceKind] = {
    letter: kind for kind, letter in PIECE_LETTERS.items()
}

_COLOUR_TO_PLAYER: dict[str, Player] = {"W": Player.White, "B": Player.Black}

_KEYWORD_TO_RESULT: dict[str, GameResult] = {
    "ONGOING": GameResult.ONGOING,
    "WHITE": GameResult.WHITE_WINS,
    "BLACK": GameResult.BLACK_WINS,
}

_REJECT_CODES = frozenset({"BAD_SYNTAX", "NOT_YOUR_TURN", "ILLEGAL_MOVE", "BAD_STATE"})
_END_REASONS = frozenset({"SURROUND", "FORFEIT", "DISCONNECT"})
_LOBBY_STATES = frozenset({"WAITING", "QUEUED", "PROMOTED", "REMATCH_WAIT"})
_OPPONENT_STATES = frozenset({"AWAY", "BACK"})

#: Width of the decimal length prefix on LOGIN nick and lobby fields.
NAME_LENGTH_WIDTH = 2

#: Largest complete frame, excluding its trailing newline.
MAX_MESSAGE_SIZE = 16 * 1024

_INT32_MIN = -(1 << 31)
_INT32_MAX = (1 << 31) - 1
#: C++ server counts are stored as std::size_t.
_UINT_MAX = sys.maxsize * 2 + 1


def player_from_colour(code: str) -> Player | None:
    """Return the player for a wire colour code (``W``/``B``), or None."""
    return _COLOUR_TO_PLAYER.get(code)


def piece_kind_from_letter(letter: str) -> PieceKind:
    """Convert a wire-protocol piece letter to a PieceKind."""
    try:
        return _LETTER_TO_KIND[letter]
    except KeyError as exc:
        raise ValueError(f"unknown piece letter: {letter!r}") from exc


def piece_letter_from_kind(kind: PieceKind) -> str:
    """Convert a PieceKind to its wire-protocol letter."""
    try:
        return PIECE_LETTERS[kind]
    except KeyError as exc:
        raise ValueError(f"unknown piece kind: {kind!r}") from exc


def to_wire_command(move: MoveRecord) -> PlaceCommand | MoveCommand:
    """Convert a domain move record into its wire command."""
    if move.is_placement:
        pos = move.to_tile
        return PlaceCommand(p=pos.p, q=pos.q, piece=move.kind)

    from_ = move.from_tile
    to = move.to_tile
    return MoveCommand(
        from_p=from_.p,
        from_q=from_.q,
        to_p=to.p,
        to_q=to.q,
        piece=move.kind,
    )


def to_domain_move(message: PlaceCommand | MoveCommand) -> MoveRecord:
    """Convert a wire ``PLACE``/``MOVE`` command into a domain move record."""
    if isinstance(message, PlaceCommand):
        return MoveRecord.place(
            TilePointer(message.p, message.q),
            message.piece,
        )

    return MoveRecord.move(
        TilePointer(message.from_p, message.from_q),
        TilePointer(message.to_p, message.to_q),
        message.piece,
    )


class _Reader:
    """A cursor over one command payload without the HIVE magic."""

    def __init__(self, text: str) -> None:
        self._text = text
        self._pos = 0

    def take(self, count: int) -> str:
        end = self._pos + count
        if end > len(self._text):
            raise ValueError("truncated frame")
        value = self._text[self._pos : end]
        self._pos = end
        return value

    def read_token(self) -> str:
        end = self._text.find(" ", self._pos)
        if end == -1:
            end = len(self._text)
        token = self._text[self._pos : end]
        self._pos = end
        return token

    def expect_sep(self) -> None:
        if not self._text.startswith(" ", self._pos):
            raise ValueError(f"expected separator at offset {self._pos}")
        self._pos += 1

    def expect_end(self) -> None:
        if self._pos != len(self._text):
            remaining = self._text[self._pos :]
            raise ValueError(f"unexpected trailing data: {remaining!r}")


def _is_digits(token: str) -> bool:
    return bool(token) and token.isascii() and token.isdigit()


def _read_uint(reader: _Reader) -> int:
    token = reader.read_token()
    if not _is_digits(token):
        raise ValueError(f"invalid unsigned integer: {token!r}")
    value = int(token)
    if value > _UINT_MAX:
        raise ValueError(f"unsigned integer out of range: {token!r}")
    return value


def _read_coord(reader: _Reader) -> int:
    token = reader.read_token()
    if not _is_digits(token.removeprefix("-")):
        raise ValueError(f"invalid coordinate: {token!r}")
    value = int(token)
    if not _INT32_MIN <= value <= _INT32_MAX:
        raise ValueError(f"coordinate out of range: {token!r}")
    return value


def _read_name(reader: _Reader, max_length: int) -> str:
    prefix = reader.take(NAME_LENGTH_WIDTH)
    if not _is_digits(prefix):
        raise ValueError(f"invalid name length: {prefix!r}")
    name = reader.take(int(prefix))
    if not is_valid_name(name, max_length):
        raise ValueError(f"invalid name: {name!r}")
    return name


def _read_choice(reader: _Reader, choices: Collection[str], what: str) -> str:
    token = reader.read_token()
    if token not in choices:
        raise ValueError(f"unknown {what}: {token!r}")
    return token


def _read_colour(reader: _Reader) -> str:
    return _read_choice(reader, _COLOUR_TO_PLAYER, "colour")


def _read_player(reader: _Reader) -> Player:
    colour = _read_colour(reader)
    return _COLOUR_TO_PLAYER[colour]


def _read_piece(reader: _Reader) -> PieceKind:
    return piece_kind_from_letter(reader.read_token())


def _read_pos(reader: _Reader) -> TilePointer:
    p = _read_coord(reader)
    reader.expect_sep()
    q = _read_coord(reader)
    return TilePointer(p, q)


def _read_result(reader: _Reader) -> GameResult:
    token = reader.read_token()
    try:
        return _KEYWORD_TO_RESULT[token]
    except KeyError as exc:
        raise ValueError(f"unknown result: {token!r}") from exc


def _parse_login(reader: _Reader) -> Login:
    reader.expect_sep()
    nick = _read_name(reader, NICK_MAX_LENGTH)
    reader.expect_sep()
    lobby = _read_name(reader, LOBBY_MAX_LENGTH)
    reader.expect_end()
    return Login(nick=nick, lobby=lobby)


def _parse_reconnect(reader: _Reader) -> Reconnect:
    reader.expect_sep()
    nick = _read_name(reader, NICK_MAX_LENGTH)
    reader.expect_sep()
    lobby = _read_name(reader, LOBBY_MAX_LENGTH)
    reader.expect_end()
    return Reconnect(nick=nick, lobby=lobby)


def _parse_place(reader: _Reader) -> PlaceCommand:
    reader.expect_sep()
    pos = _read_pos(reader)
    reader.expect_sep()
    piece = _read_piece(reader)
    reader.expect_end()
    return PlaceCommand(p=pos.p, q=pos.q, piece=piece)


def _parse_move(reader: _Reader) -> MoveCommand:
    reader.expect_sep()
    from_ = _read_pos(reader)
    reader.expect_sep()
    to = _read_pos(reader)
    reader.expect_sep()
    piece = _read_piece(reader)
    reader.expect_end()
    return MoveCommand(
        from_p=from_.p,
        from_q=from_.q,
        to_p=to.p,
        to_q=to.q,
        piece=piece,
    )


def _parse_reject(reader: _Reader) -> Reject:
    reader.expect_sep()
    code = _read_choice(reader, _REJECT_CODES, "reject code")
    reader.expect_end()
    return Reject(code=code)


def _parse_start(reader: _Reader) -> Start:
    reader.expect_sep()
    color = _read_colour(reader)
    reader.expect_sep()
    nick = _read_name(reader, NICK_MAX_LENGTH)
    reader.expect_end()
    return Start(color=color, nick=nick)


def _parse_over(reader: _Reader) -> Over:
    reader.expect_sep()
    color = _read_colour(reader)
    reader.expect_sep()
    reason = _read_choice(reader, _END_REASONS, "end reason")
    reader.expect_end()
    return Over(color=color, reason=reason)


def _parse_lobby_status(reader: _Reader) -> LobbyStatus:
    reader.expect_sep()
    state = _read_choice(reader, _LOBBY_STATES, "lobby state")
    count = None
    if state == "QUEUED":
        reader.expect_sep()
        count = _read_uint(reader)
        if count < 1:
            raise ValueError("queue position must be at least 1")
    reader.expect_end()
    return LobbyStatus(state=state, count=count)


def _parse_opponent_status(reader: _Reader) -> OpponentStatus:
    reader.expect_sep()
    state = _read_choice(reader, _OPPONENT_STATES, "opponent state")
    reader.expect_end()
    return OpponentStatus(state=state)


def _parse_lobbies(reader: _Reader) -> Lobbies:
    reader.expect_sep()
    count = _read_uint(reader)
    entries: list[tuple[str, int]] = []
    for _ in range(count):
        reader.expect_sep()
        lobby = _read_name(reader, LOBBY_MAX_LENGTH)
        reader.expect_sep()
        entries.append((lobby, _read_uint(reader)))
    reader.expect_end()
    return Lobbies(entries=entries)


def _parse_resume(reader: _Reader) -> Resume:
    reader.expect_sep()
    color = _read_player(reader)
    reader.expect_sep()
    opponent = _read_name(reader, NICK_MAX_LENGTH)
    reader.expect_sep()
    current = _read_player(reader)
    reader.expect_sep()
    result = _read_result(reader)
    reader.expect_sep()
    white_turns = _read_uint(reader)
    reader.expect_sep()
    black_turns = _read_uint(reader)
    reader.expect_sep()
    stack_count = _read_uint(reader)

    stacks: list[Stack] = []
    for _ in range(stack_count):
        reader.expect_sep()
        pos = _read_pos(reader)
        reader.expect_sep()
        piece_count = _read_uint(reader)
        pieces: list[Piece] = []
        for _ in range(piece_count):
            reader.expect_sep()
            kind = _read_piece(reader)
            reader.expect_sep()
            owner = _read_player(reader)
            pieces.append(Piece(kind, owner))
        stacks.append(Stack(pos=pos, pieces=tuple(pieces)))

    reader.expect_end()
    return Resume(
        color=color,
        opponent=opponent,
        current=current,
        result=result,
        white_turns=white_turns,
        black_turns=black_turns,
        stacks=tuple(stacks),
    )


_BARE_KEYWORDS: dict[type, str] = {
    Rematch: "REMATCH",
    Leave: "LEAVE",
    Forfeit: "FORFEIT",
    ListRequest: "LIST",
    Ack: "ACK",
}

_NO_ARGUMENT_COMMANDS: dict[str, Callable[[], IncomingMessage]] = {
    **{name: cls for cls, name in _BARE_KEYWORDS.items()},
    "PING": Ping,
}

_PARSERS: dict[str, Callable[[_Reader], IncomingMessage]] = {
    "LOGIN": _parse_login,
    "RECONNECT": _parse_reconnect,
    "RESUME": _parse_resume,
    "PLACE": _parse_place,
    "MOVE": _parse_move,
    "REJECT": _parse_reject,
    "START": _parse_start,
    "OVER": _parse_over,
    "LOBBY": _parse_lobby_status,
    "OPPONENT": _parse_opponent_status,
    "LOBBIES": _parse_lobbies,
}


def parse_command(tokens: list[str]) -> IncomingMessage:
    """Parse a command line without the HIVE magic."""
    reader = _Reader(" ".join(tokens))
    name = reader.read_token()
    if not name:
        raise ValueError("empty command")
    if parser := _PARSERS.get(name):
        return parser(reader)
    if name in _NO_ARGUMENT_COMMANDS:
        reader.expect_end()
        return _NO_ARGUMENT_COMMANDS[name]()

    raise ValueError(f"unknown command: {name}")


def decode_frames(buffer: str) -> tuple[list[IncomingMessage], str]:
    """Parse every complete line in ``buffer`` and return the unfinished tail."""
    *lines, tail = buffer.split("\n")
    return [_parse_frame(line) for line in lines], tail


def _parse_frame(line: str) -> IncomingMessage:
    if len(line) > MAX_MESSAGE_SIZE:
        raise ValueError("frame too large")
    prefix = f"{MAGIC} "
    if not line.startswith(prefix):
        magic = line.split(" ", 1)[0]
        raise ValueError(f"bad magic: {magic!r}")
    return parse_command([line.removeprefix(prefix)])


def serialize(cmd: Command) -> str:
    """Serialize a command dataclass into its wire representation."""
    match cmd:
        case Login() | Reconnect():
            keyword = "LOGIN" if isinstance(cmd, Login) else "RECONNECT"
            nick = _name_field(cmd.nick)
            return f"{MAGIC} {keyword} {nick} {_name_field(cmd.lobby)}"
        case PlaceCommand():
            return _serialize_place(cmd)
        case MoveCommand():
            return _serialize_move(cmd)
    keyword = _BARE_KEYWORDS.get(type(cmd))
    if keyword is None:
        raise TypeError(f"cannot serialize {cmd!r}")
    return f"{MAGIC} {keyword}"


def _name_field(name: str) -> str:
    return f"{len(name):0{NAME_LENGTH_WIDTH}d}{name}"


def _serialize_place(cmd: PlaceCommand) -> str:
    letter = piece_letter_from_kind(cmd.piece)
    return f"{MAGIC} PLACE {cmd.p} {cmd.q} {letter}"


def _serialize_move(cmd: MoveCommand) -> str:
    letter = piece_letter_from_kind(cmd.piece)
    return f"{MAGIC} MOVE {cmd.from_p} {cmd.from_q} {cmd.to_p} {cmd.to_q} {letter}"
