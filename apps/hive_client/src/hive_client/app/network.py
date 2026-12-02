"""Networked game session built on the wire protocol and the native engine."""

from __future__ import annotations

import contextlib

import hive_native

from hive_client.app.controller import GameController
from hive_client.app.interaction import is_local_turn
from hive_client.app.optimistic import MoveSync
from hive_client.app.session import (
    JOINED_STATES,
    ConnectionState,
    Session,
    SessionStatus,
    status,
)
from hive_client.domain.game import GameResult
from hive_client.domain.moves import Move
from hive_client.domain.names import LOBBY_MAX_LENGTH, NICK_MAX_LENGTH, is_valid_name
from hive_client.domain.pieces import Player
from hive_client.wire.codec import player_from_colour, to_domain_move, to_wire_command
from hive_client.wire.messages import (
    Ack,
    Command,
    IncomingMessage,
    Leave,
    ListRequest,
    Lobbies,
    LobbyStatus,
    Login,
    MoveCommand,
    Over,
    Ping,
    PlaceCommand,
    Reject,
    Start,
)
from hive_client.wire.transport import DEFAULT_CONNECT_TIMEOUT, HiveClient

__all__ = ["NetworkGame"]

_WINNER_RESULT = {
    Player.White: GameResult.WHITE_WINS,
    Player.Black: GameResult.BLACK_WINS,
}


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
        self.nick = nick
        self.client = client or HiveClient(host, port)
        self.session = Session(lobby=lobby)
        self.moves = MoveSync()
        self.controller = GameController(
            hive_native.Game(),
            self.submit_move,
            can_act=self._input_open,
        )
        self._closed = False

    @property
    def game(self) -> hive_native.Game:
        """Return the native game owned by the controller."""
        return self.controller.game

    def connect(self, timeout: float = DEFAULT_CONNECT_TIMEOUT) -> None:
        """Open the transport and join the lobby, or request the lobby list."""
        try:
            self.client.connect(timeout)
            if self.session.lobby is None:
                self.client.send(ListRequest())
                self.session.state = ConnectionState.CHOOSING
            else:
                self.client.send(Login(nick=self.nick, lobby=self.session.lobby))
                self.session.state = ConnectionState.LOBBY
        except (OSError, RuntimeError) as exc:
            self.session.fail(f"connection failed: {exc}")

    def select_lobby(self, lobby: str, *, nick: str | None = None) -> bool:
        """Join ``lobby`` after the picker chose it, optionally changing the nick."""
        if self.session.state is not ConnectionState.CHOOSING:
            return False

        name = lobby.strip()
        nickname = self.nick if nick is None else nick.strip()
        if not is_valid_name(name, LOBBY_MAX_LENGTH) or not is_valid_name(
            nickname,
            NICK_MAX_LENGTH,
        ):
            self.session.reject_code = "BAD_NAME"
            return False
        if not self._send(Login(nick=nickname, lobby=name)):
            return False

        self.nick = nickname
        self.session.lobby = name
        self.session.reject_code = None
        self.session.awaiting_join = True
        self.session.state = ConnectionState.CONNECTING
        return True

    def refresh_lobbies(self) -> None:
        """Ask the server for a fresh lobby list while the picker is open."""
        if self.session.state is ConnectionState.CHOOSING:
            self._send(ListRequest())

    @property
    def lobbies(self) -> list[tuple[str, int]]:
        """Return the lobby listing last received from the server."""
        return self.session.lobbies

    def poll(self, timeout: float = 0.0) -> None:
        """Drain available server messages without blocking the render loop."""
        if self.session.state is ConnectionState.ERROR:
            return

        try:
            messages = self.client.poll(timeout)
        except (ConnectionError, OSError, ValueError) as exc:
            self.session.fail(str(exc))
            return

        for message in messages:
            self._handle(message)

    def submit_move(self, move: Move) -> bool:
        """Submit a local move, applying it optimistically."""
        if not self.controller.accepts_input():
            return False
        if not self.moves.submit(self.game, move):
            return False

        self.session.reject_code = None
        if not self._send(to_wire_command(move)):
            self.controller.replace_game(self.moves.rollback(self.game))
            return False
        return True

    def close(self) -> None:
        """Leave any lobby or game, then close the connection."""
        self._closed = True
        if self.session.state in JOINED_STATES:
            with contextlib.suppress(OSError, RuntimeError):
                self.client.send(Leave())
        self.client.close()

    def session_status(self) -> SessionStatus:
        """Return a snapshot of the session for presentation."""
        return status(
            self.session,
            game=self.game,
            your_turn=is_local_turn(self.game, self.controller.local_player),
            awaiting_confirmation=self.moves.awaiting_confirmation,
        )

    def _input_open(self) -> bool:
        return (
            not self._closed
            and self.session.state is ConnectionState.PLAYING
            and not self.moves.awaiting_confirmation
        )

    def _send(self, command: Command) -> bool:
        try:
            self.client.send(command)
        except (OSError, RuntimeError) as exc:
            self.session.fail(f"send failed: {exc}")
            return False
        return True

    def _handle(self, message: IncomingMessage) -> None:
        match message:
            case Start():
                self._start(message)
                self._send(Ack())
            case PlaceCommand() | MoveCommand():
                self.moves.receive(self.game, to_domain_move(message))
                self._send(Ack())
            case Ack():
                self.moves.confirm(self.game)
                self.session.reject_code = None
            case Ping():
                self._send(Ack())
            case Reject():
                self._reject(message.code)
            case Over():
                self._finish(message)
                self._send(Ack())
            case LobbyStatus():
                self._lobby_status(message)
            case Lobbies():
                self.session.lobbies = list(message.entries)

    def _start(self, message: Start) -> None:
        local_player = player_from_colour(message.color)
        if local_player is None:
            self.session.fail(f"invalid start colour: {message.color}")
            return

        self.controller.set_local_player(local_player)
        self.session.opponent = message.nick
        self.session.awaiting_join = False
        self.session.end_reason = None
        self.session.reject_code = None
        self.session.state = ConnectionState.PLAYING
        self.game.reset()
        self.moves.reset()

    def _reject(self, code: str) -> None:
        self.session.reject_code = code
        if self.session.awaiting_join:
            self.session.awaiting_join = False
            self.session.lobby = None
            self.session.state = ConnectionState.CHOOSING
            self.refresh_lobbies()
            return
        self.controller.replace_game(self.moves.reject(self.game))

    def _finish(self, message: Over) -> None:
        winner = player_from_colour(message.color)
        if winner is None:
            self.session.fail(f"invalid over colour: {message.color}")
            return

        self.game.set_result(_WINNER_RESULT[winner])
        self.session.end_reason = message.reason
        self.moves.reset()
        self.session.state = ConnectionState.FINISHED

    def _lobby_status(self, message: LobbyStatus) -> None:
        self.session.lobby_status = message.state
        self.session.lobby_count = message.count
        self.session.awaiting_join = False
        if self.session.state is ConnectionState.CONNECTING:
            self.session.state = ConnectionState.LOBBY
