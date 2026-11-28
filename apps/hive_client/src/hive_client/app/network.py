"""Networked game session built on the wire protocol and the native engine."""

from __future__ import annotations

import contextlib
from dataclasses import dataclass
from enum import Enum, auto

import hive_native

from hive_client.app.controller import GameController
from hive_client.domain.game import GameResult
from hive_client.domain.moves import Move
from hive_client.domain.names import LOBBY_MAX_LENGTH, is_valid_name
from hive_client.domain.pieces import Player
from hive_client.wire.codec import player_from_colour, to_domain_move, to_wire_command
from hive_client.wire.messages import (
    Ack,
    IncomingMessage,
    Leave,
    ListRequest,
    Lobbies,
    LobbyStatus,
    Login,
    MoveCommand,
    Over,
    PlaceCommand,
    Reject,
    Start,
)
from hive_client.wire.transport import DEFAULT_CONNECT_TIMEOUT, HiveClient

__all__ = ["ConnectionState", "NetworkGame", "SessionStatus"]


class ConnectionState(Enum):
    """Lifecycle of a networked game session."""

    CONNECTING = auto()
    CHOOSING = auto()
    LOBBY = auto()
    PLAYING = auto()
    FINISHED = auto()
    ERROR = auto()


_JOINED_STATES = frozenset(
    {
        ConnectionState.CONNECTING,
        ConnectionState.LOBBY,
        ConnectionState.PLAYING,
        ConnectionState.FINISHED,
    }
)


@dataclass(frozen=True)
class SessionStatus:
    """Read-only view of a networked session, formatted by the UI layer."""

    state: ConnectionState
    lobby: str | None
    lobby_status: str | None
    lobby_count: int | None
    opponent: str | None
    reject_code: str | None
    error: str | None
    awaiting_confirmation: bool
    your_turn: bool
    result: GameResult
    end_reason: str | None


class NetworkGame:
    """
    A Hive game played against a server.

    Local moves are applied optimistically and rolled back when the server
    rejects them.  Remote moves are applied through the native engine, which
    remains the single source of truth for the board and turn state.
    """

    def __init__(
        self,
        host: str,
        port: int,
        nick: str,
        lobby: str | None,
        *,
        client: HiveClient | None = None,
    ) -> None:
        """Create a session for ``nick``, optionally in ``lobby``."""
        self.host = host
        self.port = port
        self.nick = nick
        self.lobby = lobby
        self.client = client or HiveClient(host, port)

        self.controller = GameController(submit=self.submit_move, enabled=False)
        self.local_player: Player | None = None
        self.opponent: str | None = None
        self.pending_move: Move | None = None
        self.snapshot: hive_native.Game | None = None
        self.deferred: list[Move] = []
        self.end_reason: str | None = None

        self.state = ConnectionState.CONNECTING
        self.error: str | None = None
        self.reject_code: str | None = None
        self.lobby_status: str | None = None
        self.lobby_count: int | None = None
        self.lobbies: list[tuple[str, int]] = []
        self._awaiting_join = False

    @property
    def game(self) -> hive_native.Game:
        """Return the native game owned by the controller."""
        return self.controller.game

    def connect(self, timeout: float = DEFAULT_CONNECT_TIMEOUT) -> None:
        """Open the transport and join the lobby, or request the lobby list."""
        try:
            self.client.connect(timeout)
            if self.lobby is None:
                self.client.send(ListRequest())
                self.state = ConnectionState.CHOOSING
                self._sync_input()
                return
            self.client.send(Login(nick=self.nick, lobby=self.lobby))
        except (OSError, RuntimeError) as exc:
            self._fail(f"connection failed: {exc}")
            return

        self.state = ConnectionState.LOBBY
        self._sync_input()

    def select_lobby(self, lobby: str) -> bool:
        """Join ``lobby`` after the picker chose it."""
        if self.state is not ConnectionState.CHOOSING:
            return False

        name = lobby.strip()
        if not is_valid_name(name, LOBBY_MAX_LENGTH):
            self.reject_code = "BAD_NAME"
            return False

        try:
            self.client.send(Login(nick=self.nick, lobby=name))
        except (OSError, RuntimeError) as exc:
            self._fail(f"send failed: {exc}")
            return False

        self.lobby = name
        self.reject_code = None
        self._awaiting_join = True
        self.state = ConnectionState.CONNECTING
        self._sync_input()
        return True

    def refresh_lobbies(self) -> None:
        """Ask the server for a fresh lobby list while the picker is open."""
        if self.state is not ConnectionState.CHOOSING:
            return
        try:
            self.client.send(ListRequest())
        except (OSError, RuntimeError) as exc:
            self._fail(f"send failed: {exc}")

    def poll(self, timeout: float = 0.0) -> None:
        """Drain available server messages without blocking the render loop."""
        if self.state is ConnectionState.ERROR:
            return

        try:
            messages = self.client.poll(timeout)
        except (ConnectionError, OSError, ValueError) as exc:
            self._fail(str(exc))
            return

        for message in messages:
            self._handle(message)
            self._sync_input()

    def submit_move(self, move: Move) -> bool:
        """Submit a local move, applying it optimistically."""
        if self.state is not ConnectionState.PLAYING:
            return False
        if self.pending_move is not None or self.local_player is None:
            return False
        if self.game.current_player is not self.local_player:
            return False

        snapshot = self.game.clone()
        if not self.game.submit(move):
            return False
        self._pass_if_stuck()

        self.snapshot = snapshot
        self.pending_move = move
        self.reject_code = None
        self._sync_input()

        try:
            self.client.send(to_wire_command(move))
        except (OSError, RuntimeError) as exc:
            self.controller.game = snapshot
            self.pending_move = None
            self.snapshot = None
            self._fail(f"send failed: {exc}")
            return False

        return True

    def close(self) -> None:
        """Leave any lobby or game, then close the connection."""
        self.controller.enabled = False
        if self.state in _JOINED_STATES:
            with contextlib.suppress(OSError, RuntimeError):
                self.client.send(Leave())
        self.client.close()

    def session_status(self) -> SessionStatus:
        """Return a snapshot of the session for presentation."""
        return SessionStatus(
            state=self.state,
            lobby=self.lobby,
            lobby_status=self.lobby_status,
            lobby_count=self.lobby_count,
            opponent=self.opponent,
            reject_code=self.reject_code,
            error=self.error,
            awaiting_confirmation=self.pending_move is not None,
            your_turn=(
                self.local_player is not None
                and self.game.current_player is self.local_player
            ),
            result=self.game.result,
            end_reason=self.end_reason,
        )

    def _handle(self, message: IncomingMessage) -> None:
        match message:
            case Start():
                self._start(message)
            case PlaceCommand() | MoveCommand():
                self._remote_move(to_domain_move(message))
            case Ack():
                self._confirm()
            case Reject():
                self._reject(message.code)
            case Over():
                self._finish(message)
            case LobbyStatus():
                self.lobby_status = message.state
                self.lobby_count = message.count
                self._awaiting_join = False
                if self.state is ConnectionState.CONNECTING:
                    self.state = ConnectionState.LOBBY
            case Lobbies():
                self.lobbies = list(message.entries)

    def _start(self, message: Start) -> None:
        local_player = player_from_colour(message.color)
        if local_player is None:
            self._fail(f"invalid start colour: {message.color}")
            return

        self.local_player = local_player
        self.controller.local_player = local_player
        self.opponent = message.nick
        self._awaiting_join = False
        self.game.reset()
        self.pending_move = None
        self.snapshot = None
        self.deferred.clear()
        self.end_reason = None
        self.reject_code = None
        self.state = ConnectionState.PLAYING

    def _remote_move(self, move: Move) -> None:
        if self.pending_move is not None:
            if move == self.pending_move:
                self.pending_move = None
                self.snapshot = None
                self._flush_deferred()
            else:
                self.deferred.append(move)
            return

        self.game.apply(move)
        self._pass_if_stuck()

    def _confirm(self) -> None:
        self.pending_move = None
        self.snapshot = None
        self.reject_code = None
        self._flush_deferred()

    def _reject(self, code: str) -> None:
        self.reject_code = code
        if self._awaiting_join:
            self._awaiting_join = False
            self.lobby = None
            self.state = ConnectionState.CHOOSING
            self.refresh_lobbies()
            return
        if self.snapshot is not None:
            self.controller.game = self.snapshot
        self.snapshot = None
        self.pending_move = None
        self._flush_deferred()

    def _finish(self, message: Over) -> None:
        winner = player_from_colour(message.color)
        if winner is None:
            self._fail(f"invalid over colour: {message.color}")
            return

        result = (
            GameResult.WHITE_WINS if winner is Player.White else GameResult.BLACK_WINS
        )
        self.game.set_result(result)
        self.end_reason = message.reason
        self.pending_move = None
        self.snapshot = None
        self.state = ConnectionState.FINISHED

    def _flush_deferred(self) -> None:
        deferred, self.deferred = self.deferred, []
        for move in deferred:
            self.game.apply(move)
            self._pass_if_stuck()

    def _pass_if_stuck(self) -> None:
        # Both clients apply the same rule to the same position, so the turn
        # stays in sync without a PASS message on the wire.
        self.game.pass_if_stuck()

    def _sync_input(self) -> None:
        self.controller.enabled = (
            self.state is ConnectionState.PLAYING and self.pending_move is None
        )

    def _fail(self, message: str) -> None:
        self.state = ConnectionState.ERROR
        self.error = message
        self.controller.enabled = False
