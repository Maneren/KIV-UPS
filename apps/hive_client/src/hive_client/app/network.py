"""Networked game session built on the wire protocol and the native engine."""

from __future__ import annotations

import re
from enum import Enum, auto

import hive_native

from hive_client.app.controller import GameController
from hive_client.domain.game import GameResult
from hive_client.domain.moves import Move
from hive_client.domain.pieces import Player
from hive_client.wire.codec import to_domain_move, to_wire_command
from hive_client.wire.messages import (
    Ack,
    IncomingMessage,
    ListRequest,
    Lobbies,
    LobbyStatus,
    Login,
    Over,
    Place,
    Reject,
    Start,
)
from hive_client.wire.messages import Move as WireMove
from hive_client.wire.transport import HiveClient

__all__ = ["ConnectionState", "NetworkGame"]

MAX_LOBBY_LENGTH = 32
_NAME_PATTERN = re.compile(r"[A-Za-z0-9_-]+")


class ConnectionState(Enum):
    """Lifecycle of a networked game session."""

    CONNECTING = auto()
    CHOOSING = auto()
    LOBBY = auto()
    PLAYING = auto()
    FINISHED = auto()
    ERROR = auto()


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

    def connect(self, timeout: float = 5.0) -> None:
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
        if not self._valid_lobby(name):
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
        """Close the connection and stop accepting input."""
        self.controller.enabled = False
        self.client.close()

    @property
    def status_text(self) -> str:
        """Return a one-line status message for the renderer."""
        match self.state:
            case ConnectionState.CONNECTING:
                return "Connecting..."
            case ConnectionState.CHOOSING:
                return self._choosing_text()
            case ConnectionState.LOBBY:
                return self._lobby_text()
            case ConnectionState.PLAYING:
                return self._playing_text()
            case ConnectionState.FINISHED:
                return "Game over"
            case ConnectionState.ERROR:
                return f"Connection error: {self.error or 'unknown'}"

    def _choosing_text(self) -> str:
        if self.reject_code is not None:
            return f"Could not join lobby ({self.reject_code})"
        return "Choose a lobby"

    def _lobby_text(self) -> str:
        match self.lobby_status:
            case "QUEUED":
                if self.lobby_count is None:
                    return f"Lobby {self.lobby}: queued"
                return f"Lobby {self.lobby}: queued (#{self.lobby_count})"
            case "PROMOTED":
                return f"Lobby {self.lobby}: seat available"
            case "REMATCH_WAIT":
                return "Waiting for opponent's rematch vote"
            case _:
                return f"Lobby {self.lobby}: waiting for opponent"

    def _playing_text(self) -> str:
        if self.pending_move is not None:
            turn = "waiting for confirmation"
        elif self.local_player is not None and (
            self.game.current_player is self.local_player
        ):
            turn = "your move"
        else:
            turn = "opponent's move"

        opponent = f"vs {self.opponent}" if self.opponent else "in game"
        parts = [opponent, turn]
        if self.reject_code is not None:
            parts.append(f"move rejected: {self.reject_code}")
        return " | ".join(parts)

    def _handle(self, message: IncomingMessage) -> None:
        match message:
            case Start():
                self._start(message)
            case Place() | WireMove():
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
        local_player = _parse_colour(message.color)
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
        winner = _parse_colour(message.color)
        if winner is None:
            self._fail(f"invalid over colour: {message.color}")
            return

        result = (
            GameResult.WHITE_WINS if winner is Player.White else GameResult.BLACK_WINS
        )
        self.game.set_result(result)
        self.pending_move = None
        self.snapshot = None
        self.state = ConnectionState.FINISHED

    def _flush_deferred(self) -> None:
        deferred, self.deferred = self.deferred, []
        for move in deferred:
            self.game.apply(move)

    def _sync_input(self) -> None:
        self.controller.enabled = (
            self.state is ConnectionState.PLAYING
            and self.pending_move is None
            and self.local_player is not None
            and self.game.current_player is self.local_player
        )

    def _fail(self, message: str) -> None:
        self.state = ConnectionState.ERROR
        self.error = message
        self.controller.enabled = False

    @staticmethod
    def _valid_lobby(name: str) -> bool:
        return (
            1 <= len(name) <= MAX_LOBBY_LENGTH
            and _NAME_PATTERN.fullmatch(name) is not None
        )


def _parse_colour(color: str) -> Player | None:
    if color == "W":
        return Player.White
    if color == "B":
        return Player.Black
    return None
