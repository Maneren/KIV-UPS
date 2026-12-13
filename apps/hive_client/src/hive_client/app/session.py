"""Connection and lobby state of a networked game, and its read-only snapshot."""

from __future__ import annotations

from dataclasses import dataclass, field
from enum import Enum, auto

import hive_native

from hive_client.domain.game import GameResult

__all__ = ["JOINED_STATES", "ConnectionState", "Session", "SessionStatus", "status"]

type LobbyEntry = tuple[str, int]


class ConnectionState(Enum):
    """Lifecycle of a networked game session."""

    CONNECTING = auto()
    CHOOSING = auto()
    LOBBY = auto()
    PLAYING = auto()
    FINISHED = auto()
    RECONNECTING = auto()
    ERROR = auto()


JOINED_STATES = frozenset(
    {
        ConnectionState.CONNECTING,
        ConnectionState.LOBBY,
        ConnectionState.PLAYING,
        ConnectionState.FINISHED,
    }
)


@dataclass
class Session:
    """Mutable session data updated by the network layer."""

    lobby: str | None
    state: ConnectionState = ConnectionState.CONNECTING
    error: str | None = None
    reject_code: str | None = None
    lobby_status: str | None = None
    lobby_count: int | None = None
    lobbies: list[LobbyEntry] = field(default_factory=list)
    awaiting_join: bool = False
    opponent: str | None = None
    opponent_away: bool = False
    end_reason: str | None = None
    rematch_voted: bool = False

    def fail(self, message: str) -> None:
        """Enter the error state with ``message``."""
        self.state = ConnectionState.ERROR
        self.error = message
        self.rematch_voted = False


@dataclass(frozen=True)
class SessionStatus:
    """Read-only view of a networked session, formatted by the UI layer."""

    state: ConnectionState
    lobby: str | None
    lobby_status: str | None
    lobby_count: int | None
    opponent: str | None
    opponent_away: bool
    reject_code: str | None
    error: str | None
    awaiting_confirmation: bool
    your_turn: bool
    result: GameResult
    end_reason: str | None
    rematch_voted: bool


def status(
    session: Session,
    *,
    game: hive_native.Game,
    your_turn: bool,
    awaiting_confirmation: bool,
) -> SessionStatus:
    """Return a presentation snapshot of ``session``."""
    return SessionStatus(
        state=session.state,
        lobby=session.lobby,
        lobby_status=session.lobby_status,
        lobby_count=session.lobby_count,
        opponent=session.opponent,
        opponent_away=session.opponent_away,
        reject_code=session.reject_code,
        error=session.error,
        awaiting_confirmation=awaiting_confirmation,
        your_turn=your_turn,
        result=game.result,
        end_reason=session.end_reason,
        rematch_voted=session.rematch_voted,
    )
