"""
Wire-protocol message value objects.

These mirror ``src/hive/PROTOCOL.md``.  They contain no parsing, socket, or
game logic; see :mod:`hive_client.wire.codec` and
:mod:`hive_client.wire.transport`.
"""

from __future__ import annotations

from dataclasses import dataclass, field

from hive_client.domain.game import GameResult
from hive_client.domain.geometry import TilePointer
from hive_client.domain.pieces import Piece, PieceKind, Player

__all__ = [
    "MAGIC",
    "Ack",
    "Command",
    "Forfeit",
    "IncomingMessage",
    "Leave",
    "ListRequest",
    "Lobbies",
    "LobbyStatus",
    "Login",
    "MoveCommand",
    "OpponentStatus",
    "Over",
    "Ping",
    "PlaceCommand",
    "Reconnect",
    "Reject",
    "Rematch",
    "Resume",
    "ServerMessage",
    "Stack",
    "Start",
]

MAGIC = "HIVE"


@dataclass(frozen=True)
class Login:
    """Client -> server: join or create a lobby with a nick."""

    nick: str
    lobby: str


@dataclass(frozen=True)
class Reconnect:
    """Client -> server: resume a session whose TCP connection was lost."""

    nick: str
    lobby: str


@dataclass(frozen=True)
class PlaceCommand:
    """Client -> server: place a piece at (p, q)."""

    p: int
    q: int
    piece: PieceKind


@dataclass(frozen=True)
class MoveCommand:
    """Client -> server: move a piece from one cell to another."""

    from_p: int
    from_q: int
    to_p: int
    to_q: int
    piece: PieceKind


@dataclass(frozen=True)
class Rematch:
    """Client -> server: vote to play again."""


@dataclass(frozen=True)
class Leave:
    """Client -> server: leave the lobby or game."""


@dataclass(frozen=True)
class ListRequest:
    """Client -> server: request the lobby listing."""


@dataclass(frozen=True)
class Forfeit:
    """Client -> server: forfeit an active game."""


@dataclass(frozen=True)
class Ack:
    """Either direction: generic accept, answering a message that needs no reply."""


@dataclass(frozen=True)
class Ping:
    """Server -> client: heartbeat, answered with an ACK."""


@dataclass(frozen=True)
class Reject:
    """Server -> client: command was rejected, with a reason code."""

    code: str  # BAD_SYNTAX / NOT_YOUR_TURN / ILLEGAL_MOVE / BAD_STATE


@dataclass(frozen=True)
class Start:
    """Server -> client: game start, your colour and opponent nick."""

    color: str  # "W" / "B"
    nick: str  # opponent nick


@dataclass(frozen=True)
class Over:
    """Server -> client: game end with colour and reason."""

    color: str  # "W" / "B"
    reason: str  # SURROUND / FORFEIT / DISCONNECT


@dataclass(frozen=True)
class LobbyStatus:
    """Server -> client: lobby state transition."""

    state: str  # WAITING / QUEUED / PROMOTED / REMATCH_WAIT
    count: int | None = None


@dataclass(frozen=True)
class OpponentStatus:
    """Server -> client: opponent availability during an active game."""

    state: str  # AWAY / BACK


@dataclass(frozen=True)
class Lobbies:
    """Server -> client: list of lobbies with occupant counts."""

    entries: list[tuple[str, int]] = field(default_factory=list)


@dataclass(frozen=True)
class Stack:
    """One board stack, ordered bottom-to-top."""

    pos: TilePointer
    pieces: tuple[Piece, ...]


@dataclass(frozen=True)
class Resume:
    """Server -> client: full game state after a successful reconnect."""

    color: Player
    opponent: str
    current: Player
    result: GameResult
    white_turns: int
    black_turns: int
    stacks: tuple[Stack, ...] = ()


Command = (
    Login
    | Reconnect
    | PlaceCommand
    | MoveCommand
    | Rematch
    | Leave
    | Forfeit
    | ListRequest
    | Ack
)

# Server -> client messages (not sent by the client).
ServerMessage = (
    Ack | Ping | Reject | Start | Over | Resume | LobbyStatus | OpponentStatus | Lobbies
)

IncomingMessage = Command | ServerMessage
