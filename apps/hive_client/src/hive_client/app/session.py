"""Connection and lobby state of a networked game, and its read-only snapshot."""

from __future__ import annotations

from collections.abc import Iterable
from dataclasses import dataclass, field
from enum import Enum, auto

from hive_client.domain.game import GameResult

__all__ = ["JOINED_STATES", "ConnectionState", "Session", "SessionStatus"]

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
    """Mutable session data with transitions owned by this class."""

    lobby: str | None = None
    state: ConnectionState = ConnectionState.CHOOSING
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

    def enter_picker(
        self,
        *,
        error: str | None = None,
        reject_code: str | None = None,
        clear_lobbies: bool = False,
    ) -> None:
        """Return to the lobby picker, discarding any lobby or game state."""
        self.state = ConnectionState.CHOOSING
        self.lobby = None
        self.error = error
        self.reject_code = reject_code
        self.lobby_status = None
        self.lobby_count = None
        if clear_lobbies:
            self.lobbies.clear()
        self.awaiting_join = False
        self.opponent = None
        self.opponent_away = False
        self.end_reason = None
        self.rematch_voted = False

    def enter_lobby(self) -> None:
        """Mark the session as waiting in its lobby."""
        self.state = ConnectionState.LOBBY
        self.error = None
        self.reject_code = None
        self.lobby_status = None
        self.lobby_count = None
        self.awaiting_join = False

    def begin_join(self, lobby: str) -> None:
        """Record a LOGIN command sent for ``lobby``."""
        self.lobby = lobby
        self.state = ConnectionState.CONNECTING
        self.error = None
        self.reject_code = None
        self.awaiting_join = True

    def start_game(self, opponent: str) -> None:
        """Enter an active game against ``opponent``."""
        self.state = ConnectionState.PLAYING
        self.opponent = opponent
        self.error = None
        self.reject_code = None
        self.awaiting_join = False
        self.opponent_away = False
        self.end_reason = None
        self.rematch_voted = False

    def resume_game(self, opponent: str, state: ConnectionState) -> None:
        """Restore the game metadata carried by a RESUME message."""
        self.state = state
        self.opponent = opponent
        self.error = None
        self.reject_code = None
        self.awaiting_join = False
        self.opponent_away = False
        self.rematch_voted = False

    def finish_game(self, reason: str) -> None:
        """Enter the finished-game state with ``reason``."""
        self.state = ConnectionState.FINISHED
        self.end_reason = reason
        self.reject_code = None
        self.opponent_away = False
        self.rematch_voted = False

    def apply_lobby_status(self, status: str, count: int | None) -> None:
        """Apply a LOBBY status message to the lobby and game state."""
        self.lobby_status = status
        self.lobby_count = count
        self.awaiting_join = False
        if status == "REMATCH_WAIT" and self.state is ConnectionState.FINISHED:
            self.rematch_voted = True
        elif status in ("WAITING", "QUEUED", "PROMOTED") and self.state is (
            ConnectionState.FINISHED
        ):
            # A finished game returned to the lobby after a forced forfeit or
            # a finished-game leave.
            self.state = ConnectionState.LOBBY
            self.opponent = None
            self.end_reason = None
            self.rematch_voted = False
        if self.state in (
            ConnectionState.CONNECTING,
            ConnectionState.RECONNECTING,
        ):
            self.state = ConnectionState.LOBBY

    def begin_reconnect(self) -> None:
        """Enter the reconnect state and clear stale errors."""
        self.state = ConnectionState.RECONNECTING
        self.error = None
        self.reject_code = None

    def clear_reject(self) -> None:
        """Forget the last rejected-action reason."""
        self.reject_code = None

    def set_reject(self, code: str) -> None:
        """Record a rejected action."""
        self.reject_code = code

    def mark_rematch_voted(self) -> None:
        """Record a successful rematch vote."""
        self.rematch_voted = True
        self.reject_code = None

    def reject_rematch(self, code: str) -> None:
        """Clear a rematch vote after a server rejection."""
        self.rematch_voted = False
        self.reject_code = code

    def set_lobbies(self, entries: Iterable[LobbyEntry]) -> None:
        """Replace the lobby listing."""
        self.lobbies = list(entries)

    def set_opponent_away(self, *, away: bool) -> None:
        """Record whether the opponent is currently unavailable."""
        self.opponent_away = away

    def fail(self, message: str) -> None:
        """Enter the error state with ``message`` and clear transient state."""
        self.state = ConnectionState.ERROR
        self.error = message
        self.lobby = None
        self.reject_code = None
        self.lobby_status = None
        self.lobby_count = None
        self.awaiting_join = False
        self.opponent = None
        self.opponent_away = False
        self.end_reason = None
        self.rematch_voted = False

    def snapshot(
        self,
        *,
        game_result: GameResult,
        your_turn: bool,
        awaiting_confirmation: bool,
    ) -> SessionStatus:
        """Return a presentation snapshot of this session."""
        return SessionStatus(
            state=self.state,
            lobby=self.lobby,
            lobby_status=self.lobby_status,
            lobby_count=self.lobby_count,
            opponent=self.opponent,
            opponent_away=self.opponent_away,
            reject_code=self.reject_code,
            error=self.error,
            awaiting_confirmation=awaiting_confirmation,
            your_turn=your_turn,
            result=game_result,
            end_reason=self.end_reason,
            rematch_voted=self.rematch_voted,
        )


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
