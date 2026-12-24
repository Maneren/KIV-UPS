"""Wire-protocol message value objects."""

from __future__ import annotations

from dataclasses import dataclass, field
from enum import StrEnum
from typing import Annotated, ClassVar

from hive_client.domain.game import GameResult
from hive_client.domain.geometry import TilePointer
from hive_client.domain.pieces import Piece, PieceKind, Player

MAGIC = "HIVE"

#: Signed 32-bit coordinate, encoded as a variable-width decimal.
Coord = Annotated[int, "coord"]
#: Non-negative integer encoded as a variable-width decimal.
UInt = Annotated[int, "uint"]


class RejectCode(StrEnum):
    """Reason a command was rejected."""

    BAD_SYNTAX = "BAD_SYNTAX"
    NOT_YOUR_TURN = "NOT_YOUR_TURN"
    ILLEGAL_MOVE = "ILLEGAL_MOVE"
    BAD_STATE = "BAD_STATE"


class EndReason(StrEnum):
    """Why a game ended."""

    SURROUND = "SURROUND"
    FORFEIT = "FORFEIT"
    DISCONNECT = "DISCONNECT"


class LobbyState(StrEnum):
    """Lobby lifecycle state."""

    WAITING = "WAITING"
    QUEUED = "QUEUED"
    PROMOTED = "PROMOTED"
    REMATCH_WAIT = "REMATCH_WAIT"


class OpponentState(StrEnum):
    """Opponent availability during an active game."""

    AWAY = "AWAY"
    BACK = "BACK"


@dataclass(frozen=True)
class Login:
    """Client -> server: join or create a lobby with a nick."""

    KEYWORD: ClassVar[str] = "LOGIN"

    nick: str
    lobby: str


@dataclass(frozen=True)
class Reconnect:
    """Client -> server: resume a session whose TCP connection was lost."""

    KEYWORD: ClassVar[str] = "RECONNECT"

    nick: str
    lobby: str


@dataclass(frozen=True)
class PlaceCommand:
    """Client -> server: place a piece at (p, q)."""

    KEYWORD: ClassVar[str] = "PLACE"

    p: Coord
    q: Coord
    piece: PieceKind


@dataclass(frozen=True)
class MoveCommand:
    """Client -> server: move a piece from one cell to another."""

    KEYWORD: ClassVar[str] = "MOVE"

    from_p: Coord
    from_q: Coord
    to_p: Coord
    to_q: Coord
    piece: PieceKind


@dataclass(frozen=True)
class Rematch:
    """Client -> server: vote to play again."""

    KEYWORD: ClassVar[str] = "REMATCH"


@dataclass(frozen=True)
class Leave:
    """Client -> server: leave the lobby or game."""

    KEYWORD: ClassVar[str] = "LEAVE"


@dataclass(frozen=True)
class ListRequest:
    """Client -> server: request the lobby listing."""

    KEYWORD: ClassVar[str] = "LIST"


@dataclass(frozen=True)
class Forfeit:
    """Client -> server: forfeit an active game."""

    KEYWORD: ClassVar[str] = "FORFEIT"


@dataclass(frozen=True)
class Ack:
    """Either direction: generic accept, answering a message that needs no reply."""

    KEYWORD: ClassVar[str] = "ACK"


@dataclass(frozen=True)
class Ping:
    """Server -> client: heartbeat, answered with an ACK."""

    KEYWORD: ClassVar[str] = "PING"


@dataclass(frozen=True)
class Reject:
    """Server -> client: command was rejected, with a reason code."""

    KEYWORD: ClassVar[str] = "REJECT"

    code: RejectCode


@dataclass(frozen=True)
class Start:
    """Server -> client: game start, your colour and opponent nick."""

    KEYWORD: ClassVar[str] = "START"

    color: Player
    nick: str  # opponent nick


@dataclass(frozen=True)
class Over:
    """Server -> client: game end with colour and reason."""

    KEYWORD: ClassVar[str] = "OVER"

    color: Player
    reason: EndReason


@dataclass(frozen=True)
class LobbyStatus:
    """Server -> client: lobby state transition."""

    KEYWORD: ClassVar[str] = "LOBBY"

    state: LobbyState
    position: UInt

    def __post_init__(self) -> None:
        """Validate the state/position invariant."""
        if self.state == LobbyState.QUEUED:
            if self.position < 1:
                raise ValueError("queue position must be at least 1")
        elif self.position != 0:
            raise ValueError("non-queued lobby position must be 0")


@dataclass(frozen=True)
class OpponentStatus:
    """Server -> client: opponent availability during an active game."""

    KEYWORD: ClassVar[str] = "OPPONENT"

    state: OpponentState


@dataclass(frozen=True)
class Lobbies:
    """Server -> client: list of lobbies with occupant counts."""

    KEYWORD: ClassVar[str] = "LOBBIES"

    entries: list[tuple[str, UInt]] = field(default_factory=list)


@dataclass(frozen=True)
class Stack:
    """One board stack, ordered bottom-to-top."""

    pos: TilePointer
    pieces: tuple[Piece, ...]


@dataclass(frozen=True)
class Resume:
    """Server -> client: full game state after a successful reconnect."""

    KEYWORD: ClassVar[str] = "RESUME"

    color: Player
    opponent: str
    current: Player
    result: GameResult
    white_turns: UInt
    black_turns: UInt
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

# Incoming server messages (ACK is also sent by the client).
ServerMessage = (
    Ack | Ping | Reject | Start | Over | Resume | LobbyStatus | OpponentStatus | Lobbies
)

IncomingMessage = Command | ServerMessage
