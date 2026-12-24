"""Encoding and decoding for the Hive text protocol."""

# Pure functions only; no I/O.

from __future__ import annotations

import sys
from collections.abc import Collection
from dataclasses import fields, is_dataclass
from enum import Enum, StrEnum
from functools import cache
from typing import (
    Annotated,
    Any,
    NamedTuple,
    cast,
    get_args,
    get_origin,
    get_type_hints,
)

from hive_client.domain.game import GameResult
from hive_client.domain.geometry import TilePointer
from hive_client.domain.moves import Move as MoveRecord
from hive_client.domain.names import NAME_MAX_LENGTH, is_valid_name
from hive_client.domain.pieces import PIECE_LETTERS, PieceKind, Player
from hive_client.wire.messages import (
    MAGIC,
    Command,
    EndReason,
    IncomingMessage,
    LobbyState,
    MoveCommand,
    OpponentState,
    PlaceCommand,
    RejectCode,
    ServerMessage,
)

_LETTER_TO_KIND: dict[str, PieceKind] = {
    letter: kind for kind, letter in PIECE_LETTERS.items()
}

_COLOUR_TO_PLAYER: dict[str, Player] = {"W": Player.White, "B": Player.Black}
_PLAYER_TO_COLOUR: dict[Player, str] = {
    player: colour for colour, player in _COLOUR_TO_PLAYER.items()
}

_KEYWORD_TO_RESULT: dict[str, GameResult] = {
    "ONGOING": GameResult.ONGOING,
    "WHITE": GameResult.WHITE_WINS,
    "BLACK": GameResult.BLACK_WINS,
}
_RESULT_TO_KEYWORD: dict[GameResult, str] = {
    result: keyword for keyword, result in _KEYWORD_TO_RESULT.items()
}

#: Width of the decimal length prefix on name fields.
NAME_LENGTH_WIDTH = 2

#: Largest complete frame, excluding its trailing newline.
MAX_MESSAGE_SIZE = 16 * 1024

_INT32_MIN = -(1 << 31)
_INT32_MAX = (1 << 31) - 1
#: C++ server counts are stored as std::size_t.
_UINT_MAX = sys.maxsize * 2 + 1


class _EnumSpec(NamedTuple):
    """Bidirectional spelling table for one enum wire type."""

    label: str
    to_wire: dict[object, str]
    from_wire: dict[str, object]


def _strenum_spec(enum_type: type[StrEnum], label: str) -> _EnumSpec:
    return _EnumSpec(
        label,
        {member: member.value for member in enum_type},
        {member.value: member for member in enum_type},
    )


_ENUM_SPECS: dict[type[Enum], _EnumSpec] = {
    Player: _EnumSpec(
        "colour",
        cast(dict[object, str], _PLAYER_TO_COLOUR),
        cast(dict[str, object], _COLOUR_TO_PLAYER),
    ),
    PieceKind: _EnumSpec(
        "piece letter",
        cast(dict[object, str], PIECE_LETTERS),
        cast(dict[str, object], _LETTER_TO_KIND),
    ),
    GameResult: _EnumSpec(
        "result",
        cast(dict[object, str], _RESULT_TO_KEYWORD),
        cast(dict[str, object], _KEYWORD_TO_RESULT),
    ),
    RejectCode: _strenum_spec(RejectCode, "reject code"),
    EndReason: _strenum_spec(EndReason, "end reason"),
    LobbyState: _strenum_spec(LobbyState, "lobby state"),
    OpponentState: _strenum_spec(OpponentState, "opponent state"),
}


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


def _read_name(reader: _Reader) -> str:
    prefix = reader.take(NAME_LENGTH_WIDTH)
    if not _is_digits(prefix):
        raise ValueError(f"invalid name length: {prefix!r}")
    name = reader.take(int(prefix))
    if not is_valid_name(name, NAME_MAX_LENGTH):
        raise ValueError(f"invalid name: {name!r}")
    return name


def _write_name(name: str) -> str:
    return f"{len(name):0{NAME_LENGTH_WIDTH}d}{name}"


def _read_enum(reader: _Reader, enum_type: type[Enum]) -> object:
    token = reader.read_token()
    spec = _ENUM_SPECS[enum_type]
    try:
        return spec.from_wire[token]
    except KeyError as exc:
        raise ValueError(f"unknown {spec.label}: {token!r}") from exc


def _write_enum(enum_type: type[Enum], value: object) -> str:
    spec = _ENUM_SPECS[enum_type]
    if value in spec.to_wire:
        return spec.to_wire[value]
    if isinstance(value, str) and value in spec.from_wire:
        return value
    raise ValueError(f"unknown {spec.label}: {value!r}")


def _split_annotated(hint: object) -> tuple[object, frozenset[object]]:
    metadata: list[object] = []
    while get_origin(hint) is Annotated:
        args = get_args(hint)
        hint = args[0]
        metadata.extend(args[1:])
    return hint, frozenset(metadata)


@cache
def _type_hints(cls: type) -> dict[str, object]:
    return cast(dict[str, object], get_type_hints(cls, include_extras=True))


@cache
def _field_specs(cls: type) -> tuple[tuple[str, object], ...]:
    hints = _type_hints(cls)
    if is_dataclass(cls):
        names = tuple(field.name for field in fields(cast(Any, cls)))
    else:
        names = tuple(cast(Any, cls)._fields)
    return tuple((name, hints[name]) for name in names)


def _is_namedtuple_type(tp: object) -> bool:
    return isinstance(tp, type) and issubclass(tp, tuple) and hasattr(tp, "_fields")


def _is_struct_type(tp: object) -> bool:
    return (isinstance(tp, type) and is_dataclass(tp)) or _is_namedtuple_type(tp)


def _write_fields(values: tuple[object, ...], hints: tuple[object, ...]) -> str:
    return " ".join(
        _write_value(value, hint) for value, hint in zip(values, hints, strict=True)
    )


def _write_struct(value: object, cls: type) -> str:
    specs = _field_specs(cls)
    return " ".join(_write_value(getattr(value, name), hint) for name, hint in specs)


def _write_sequence(values: Collection[object], element_hint: object) -> str:
    items = list(values)
    if not items:
        return "0"
    encoded = " ".join(_write_value(item, element_hint) for item in items)
    return f"{len(items)} {encoded}"


def _write_compound(value: object, base: object, hint: object) -> str:
    origin = get_origin(base)
    if origin is list:
        return _write_sequence(cast(Collection[object], value), get_args(base)[0])
    if origin is tuple:
        args = get_args(base)
        match args:
            case (element, _) if args[1] is Ellipsis:
                return _write_sequence(cast(Collection[object], value), element)
            case _:
                return _write_fields(tuple(cast(Collection[object], value)), args)
    if _is_struct_type(base):
        return _write_struct(value, cast(type, base))
    raise TypeError(f"unsupported wire type: {hint!r}")


def _write_value(value: object, hint: object) -> str:
    base, _metadata = _split_annotated(hint)
    if base is str:
        return _write_name(cast(str, value))
    if base is int:
        return str(cast(int, value))
    if isinstance(base, type) and issubclass(base, Enum):
        return _write_enum(base, value)
    return _write_compound(value, base, hint)


def _read_sequence(reader: _Reader, element_hint: object, *, as_tuple: bool) -> object:
    count = _read_uint(reader)
    values: list[object] = []
    for _ in range(count):
        reader.expect_sep()
        values.append(_read_value(reader, element_hint))
    return tuple(values) if as_tuple else values


def _read_struct(cls: type, reader: _Reader) -> object:
    values: list[object] = []
    for index, (_, hint) in enumerate(_field_specs(cls)):
        if index:
            reader.expect_sep()
        values.append(_read_value(reader, hint))
    return cls(*values)


def _read_compound(reader: _Reader, base: object, hint: object) -> object:
    origin = get_origin(base)
    if origin is list:
        return _read_sequence(reader, get_args(base)[0], as_tuple=False)
    if origin is tuple:
        args = get_args(base)
        match args:
            case (element, _) if args[1] is Ellipsis:
                return _read_sequence(reader, element, as_tuple=True)
            case _:
                values: list[object] = []
                for index, arg in enumerate(args):
                    if index:
                        reader.expect_sep()
                    values.append(_read_value(reader, arg))
                return tuple(values)
    if _is_struct_type(base):
        return _read_struct(cast(type, base), reader)
    raise ValueError(f"unsupported wire type: {hint!r}")


def _read_value(reader: _Reader, hint: object) -> object:
    base, metadata = _split_annotated(hint)
    if base is str:
        return _read_name(reader)
    if base is int:
        if "uint" in metadata:
            return _read_uint(reader)
        return _read_coord(reader)
    if isinstance(base, type) and issubclass(base, Enum):
        return _read_enum(reader, base)
    return _read_compound(reader, base, hint)


_MESSAGE_TYPES: dict[str, type] = {
    cls.KEYWORD: cls for cls in (*get_args(Command), *get_args(ServerMessage))
}


def parse_command(tokens: list[str]) -> IncomingMessage:
    """Parse a command line without the HIVE magic."""
    payload = " ".join(tokens)
    reader = _Reader(payload)
    name = reader.read_token()
    if not name:
        raise ValueError("empty command")
    cls = _MESSAGE_TYPES.get(name)
    if cls is None:
        raise ValueError(f"unknown command: {name}")
    if _field_specs(cls):
        reader.expect_sep()
        message = _read_struct(cls, reader)
    else:
        message = cls()
    reader.expect_end()
    return cast(IncomingMessage, message)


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


def serialize(cmd: IncomingMessage) -> str:
    """Serialize a message dataclass into its wire representation."""
    cls = type(cmd)
    if not _is_struct_type(cls):
        raise TypeError(f"cannot serialize {cmd!r}")
    keyword = cast(Any, cmd).KEYWORD
    body = _write_struct(cmd, cls)
    return f"{MAGIC} {keyword}" if not body else f"{MAGIC} {keyword} {body}"
