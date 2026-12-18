"""
Encoding and decoding for the Hive text protocol.

The codec is pure: it turns strings/token lists into message dataclasses and
back.  It does not perform any I/O.
"""

from __future__ import annotations

from collections.abc import Callable

from hive_client.domain.game import GameResult
from hive_client.domain.geometry import TilePointer
from hive_client.domain.moves import Move as MoveRecord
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

__all__ = [
    "decode_frames",
    "parse_command",
    "piece_kind_from_letter",
    "piece_letter_from_kind",
    "player_from_colour",
    "serialize",
    "to_domain_move",
    "to_wire_command",
]

_LETTER_TO_KIND: dict[str, PieceKind] = {
    letter: kind for kind, letter in PIECE_LETTERS.items()
}

_COLOUR_TO_PLAYER: dict[str, Player] = {"W": Player.White, "B": Player.Black}

_KEYWORD_TO_RESULT: dict[str, GameResult] = {
    "ONGOING": GameResult.ONGOING,
    "WHITE": GameResult.WHITE_WINS,
    "BLACK": GameResult.BLACK_WINS,
}

#: Width of the decimal length prefix on LOGIN nick and lobby fields.
NAME_LENGTH_WIDTH = 2


def player_from_colour(code: str) -> Player | None:
    """Return the player for a wire colour code (``W``/``B``), or None."""
    return _COLOUR_TO_PLAYER.get(code)


def piece_kind_from_letter(letter: str) -> PieceKind:
    """Convert a wire-protocol piece letter to a PieceKind."""
    try:
        return _LETTER_TO_KIND[letter.upper()]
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


def _read_nick_or_lobby(tokens: list[str], index: int) -> tuple[str, int]:
    """Read a length-prefixed name field (decimal length prefix + chars)."""
    field = tokens[index]
    length = int(field[:NAME_LENGTH_WIDTH])
    name = field[NAME_LENGTH_WIDTH : NAME_LENGTH_WIDTH + length]
    return name, index + 1


def _read_name_pair(rest: list[str]) -> tuple[str, str]:
    nick, index = _read_nick_or_lobby(rest, 0)
    lobby, _ = _read_nick_or_lobby(rest, index)
    return nick, lobby


def _parse_login(rest: list[str]) -> Login:
    nick, lobby = _read_name_pair(rest)
    return Login(nick=nick, lobby=lobby)


def _parse_reconnect(rest: list[str]) -> Reconnect:
    nick, lobby = _read_name_pair(rest)
    return Reconnect(nick=nick, lobby=lobby)


def _parse_place(rest: list[str]) -> PlaceCommand:
    p, q = int(rest[0]), int(rest[1])
    return PlaceCommand(p=p, q=q, piece=piece_kind_from_letter(rest[2]))


def _parse_move(rest: list[str]) -> MoveCommand:
    return MoveCommand(
        from_p=int(rest[0]),
        from_q=int(rest[1]),
        to_p=int(rest[2]),
        to_q=int(rest[3]),
        piece=piece_kind_from_letter(rest[4]),
    )


def _parse_reject(rest: list[str]) -> Reject:
    return Reject(code=rest[0])


def _parse_start(rest: list[str]) -> Start:
    return Start(color=rest[0], nick=_read_nick_or_lobby(rest, 1)[0])


def _parse_over(rest: list[str]) -> Over:
    return Over(color=rest[0], reason=rest[1])


def _parse_lobby_status(rest: list[str]) -> LobbyStatus:
    count = int(rest[1]) if len(rest) > 1 else None
    return LobbyStatus(state=rest[0], count=count)


def _parse_opponent_status(rest: list[str]) -> OpponentStatus:
    if len(rest) != 1 or rest[0] not in ("AWAY", "BACK"):
        raise ValueError(f"invalid opponent state: {' '.join(rest)!r}")
    return OpponentStatus(state=rest[0])


def _parse_lobbies(rest: list[str]) -> Lobbies:
    count = int(rest[0])
    entries: list[tuple[str, int]] = []
    i = 1
    for _ in range(count):
        lobby, i = _read_nick_or_lobby(rest, i)
        entries.append((lobby, int(rest[i])))
        i += 1
    return Lobbies(entries=entries)


def _player(code: str) -> Player:
    player = player_from_colour(code)
    if player is None:
        raise ValueError(f"unknown colour: {code!r}")
    return player


def _result(keyword: str) -> GameResult:
    try:
        return _KEYWORD_TO_RESULT[keyword]
    except KeyError as exc:
        raise ValueError(f"unknown result: {keyword!r}") from exc


def _parse_resume(rest: list[str]) -> Resume:
    i = 0
    color = _player(rest[i])
    opponent, i = _read_nick_or_lobby(rest, i + 1)
    current = _player(rest[i])
    result = _result(rest[i + 1])
    white_turns = int(rest[i + 2])
    black_turns = int(rest[i + 3])
    stack_count = int(rest[i + 4])
    i += 5

    stacks: list[Stack] = []
    for _ in range(stack_count):
        p, q = int(rest[i]), int(rest[i + 1])
        piece_count = int(rest[i + 2])
        i += 3
        pieces: list[Piece] = []
        for _ in range(piece_count):
            kind = piece_kind_from_letter(rest[i])
            pieces.append(Piece(kind, _player(rest[i + 1])))
            i += 2
        stacks.append(Stack(pos=TilePointer(p, q), pieces=tuple(pieces)))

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

_PARSERS: dict[str, Callable[[list[str]], IncomingMessage]] = {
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
    """
    Parse a command line (without the HIVE magic) into a dataclass.

    The first token is the command name; the rest are its arguments.
    """
    if not tokens:
        raise ValueError("empty command")

    name = tokens[0]
    if name in _NO_ARGUMENT_COMMANDS:
        return _NO_ARGUMENT_COMMANDS[name]()
    if name in _PARSERS:
        return _PARSERS[name](tokens[1:])

    raise ValueError(f"unknown command: {name}")


def decode_frames(buffer: str) -> tuple[list[IncomingMessage], str]:
    """Parse every complete line in ``buffer`` and return the unfinished tail."""
    *lines, tail = buffer.split("\n")
    return [_parse_frame(line) for line in lines], tail


def _parse_frame(line: str) -> IncomingMessage:
    magic, *tokens = line.split(" ")
    if magic != MAGIC:
        raise ValueError(f"bad magic: {magic!r}")
    return parse_command(tokens)


def serialize(cmd: Command) -> str:
    """Serialize a command dataclass into its wire representation."""
    match cmd:
        case Login():
            return _serialize_login(cmd)
        case Reconnect():
            return _serialize_reconnect(cmd)
        case PlaceCommand():
            return _serialize_place(cmd)
        case MoveCommand():
            return _serialize_move(cmd)
    keyword = _BARE_KEYWORDS.get(type(cmd))
    if keyword is None:
        raise TypeError(f"cannot serialize {cmd!r}")
    return f"{MAGIC} {keyword}"


def _serialize_login(cmd: Login) -> str:
    return f"{MAGIC} LOGIN {_name_field(cmd.nick)} {_name_field(cmd.lobby)}"


def _serialize_reconnect(cmd: Reconnect) -> str:
    return f"{MAGIC} RECONNECT {_name_field(cmd.nick)} {_name_field(cmd.lobby)}"


def _name_field(name: str) -> str:
    return f"{len(name):0{NAME_LENGTH_WIDTH}d}{name}"


def _serialize_place(cmd: PlaceCommand) -> str:
    letter = piece_letter_from_kind(cmd.piece)
    return f"{MAGIC} PLACE {cmd.p} {cmd.q} {letter}"


def _serialize_move(cmd: MoveCommand) -> str:
    letter = piece_letter_from_kind(cmd.piece)
    return f"{MAGIC} MOVE {cmd.from_p} {cmd.from_q} {cmd.to_p} {cmd.to_q} {letter}"
