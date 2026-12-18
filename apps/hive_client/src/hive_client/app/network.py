"""Networked game session built on the wire protocol and the native engine."""

from __future__ import annotations

import contextlib
import logging
import time
from collections.abc import Callable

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
    Start,
)
from hive_client.wire.transport import DEFAULT_CONNECT_TIMEOUT, HiveClient

__all__ = [
    "RECONNECT_CONNECT_TIMEOUT",
    "RECONNECT_INTERVAL",
    "RECONNECT_WINDOW",
    "NetworkGame",
]

#: Kernel keepalive detects a dead link in about 11 seconds. The window adds
#: room for a replug at 30 s, keeping the whole budget near 33 s while staying
#: well inside the server's grace period (which starts at detection).
RECONNECT_WINDOW = 22.0
RECONNECT_INTERVAL = 1.0
RECONNECT_MAX_INTERVAL = 2.0
RECONNECT_CONNECT_TIMEOUT = 1.0

_log = logging.getLogger(__name__)

_WINNER_RESULT = {
    Player.White: GameResult.WHITE_WINS,
    Player.Black: GameResult.BLACK_WINS,
}

_RESUMABLE_STATES = frozenset(
    {
        ConnectionState.CONNECTING,
        ConnectionState.LOBBY,
        ConnectionState.PLAYING,
        ConnectionState.FINISHED,
    }
)

# Server messages that are only meaningful in particular client states. Messages
# not listed here (ACK, PING, REJECT) are valid in every state.
_ALLOWED_STATES: dict[type, frozenset[ConnectionState]] = {
    Start: frozenset(
        {ConnectionState.CONNECTING, ConnectionState.LOBBY, ConnectionState.FINISHED}
    ),
    Resume: frozenset({ConnectionState.RECONNECTING}),
    Over: frozenset({ConnectionState.PLAYING}),
    LobbyStatus: frozenset(
        {
            ConnectionState.CONNECTING,
            ConnectionState.LOBBY,
            ConnectionState.PLAYING,
            ConnectionState.FINISHED,
            ConnectionState.RECONNECTING,
        }
    ),
    OpponentStatus: frozenset({ConnectionState.PLAYING}),
    Lobbies: frozenset(
        {
            ConnectionState.CONNECTING,
            ConnectionState.CHOOSING,
            ConnectionState.LOBBY,
            ConnectionState.PLAYING,
            ConnectionState.FINISHED,
            ConnectionState.RECONNECTING,
        }
    ),
    PlaceCommand: frozenset({ConnectionState.PLAYING}),
    MoveCommand: frozenset({ConnectionState.PLAYING}),
}

_ACK_REQUIRED = (Start, Resume, PlaceCommand, MoveCommand, Over, Ping)


class NetworkGame:
    """
    A Hive game played against a server.

    Local moves are applied optimistically and rolled back when the server
    rejects them.  Remote moves are applied through the native engine, which
    remains the single source of truth for the board and turn state.
    """

    def __init__(  # noqa: PLR0913
        self,
        host: str,
        port: int,
        nick: str,
        lobby: str | None,
        *,
        client: HiveClient | None = None,
        clock: Callable[[], float] = time.monotonic,
    ) -> None:
        """Create a session for ``nick``, optionally in ``lobby``."""
        self.nick = nick
        self._host = host
        self._port = port
        self.client = client or HiveClient(host, port)
        initial = (
            ConnectionState.CHOOSING if lobby is None else ConnectionState.CONNECTING
        )
        self.session = Session(lobby=lobby, state=initial)
        self.moves = MoveSync()
        self.controller = GameController(
            hive_native.Game(),
            self.submit_move,
            can_act=self._input_open,
        )
        self._closed = False
        self._clock = clock
        self._reconnect_started: float | None = None
        self._next_attempt_at = 0.0
        self._awaiting_reconnect = False

    @property
    def game(self) -> hive_native.Game:
        """Return the native game owned by the controller."""
        return self.controller.game

    @property
    def address(self) -> tuple[str, int]:
        """Return the server ``(host, port)`` currently targeted."""
        return self._host, self._port

    @property
    def connected(self) -> bool:
        """Return whether the transport has an open connection."""
        return self.client.connected

    def connect_to(
        self,
        host: str,
        port: int,
        timeout: float = DEFAULT_CONNECT_TIMEOUT,
    ) -> bool:
        """Connect the picker to ``host``:``port`` and request the lobby list."""
        self.client.close()
        self._host = host
        self._port = port
        self.client.set_address(host, port)
        _log.info("connecting to %s:%d", host, port)
        try:
            self.client.connect(timeout)
            self.client.send(ListRequest())
        except (OSError, RuntimeError) as exc:
            _log.error("connection failed: %s", exc)
            self.client.close()
            self.session.state = ConnectionState.CHOOSING
            self.session.lobby = None
            self.session.error = f"connection failed: {exc}"
            self.session.reject_code = None
            self.session.awaiting_join = False
            return False
        _log.info("connected, requesting lobby list")
        self.session.state = ConnectionState.CHOOSING
        self.session.lobby = None
        self.session.error = None
        self.session.reject_code = None
        self.session.awaiting_join = False
        return True

    def connect(self, timeout: float = DEFAULT_CONNECT_TIMEOUT) -> None:
        """Open the transport and join the lobby, or request the lobby list."""
        try:
            self.client.connect(timeout)
            if self.session.lobby is None:
                self.client.send(ListRequest())
                self.session.state = ConnectionState.CHOOSING
                _log.info("connected, requesting lobby list")
            else:
                self.client.send(Login(nick=self.nick, lobby=self.session.lobby))
                self.session.state = ConnectionState.LOBBY
                _log.info(
                    "connected, joining lobby %r as %r",
                    self.session.lobby,
                    self.nick,
                )
        except (OSError, RuntimeError) as exc:
            _log.error("connection failed: %s", exc)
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
            _log.warning("rejected invalid lobby %r or nick %r", name, nickname)
            self.session.reject_code = "BAD_SYNTAX"
            return False
        if not self._send(Login(nick=nickname, lobby=name)):
            return False

        _log.info("joining lobby %r as %r", name, nickname)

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
        if self.session.state is ConnectionState.CHOOSING and not self.client.connected:
            return
        if self.session.state is ConnectionState.RECONNECTING:
            self._service_reconnect(timeout)
            return

        try:
            messages = self.client.poll(timeout)
        except ValueError as exc:
            self._invalid(f"protocol error: {exc}")
            return
        except (ConnectionError, OSError, RuntimeError) as exc:
            self._transport_failed(str(exc))
            return

        for message in messages:
            self._handle(message)

    def submit_move(self, move: Move) -> bool:
        """Submit a local move, applying it optimistically."""
        if not self.controller.accepts_input():
            _log.debug("local move ignored: input closed (%s)", move)
            return False
        if not self.moves.submit(self.game, move):
            _log.debug("local move rejected locally: %s", move)
            return False

        _log.debug("submitting local move: %s", move)
        self.session.reject_code = None
        if not self._send(to_wire_command(move)):
            # A failed send usually starts a reconnect. Keep the optimistic
            # move so it can be re-issued after RESUME; otherwise roll back.
            if self.session.state is not ConnectionState.RECONNECTING:
                self.controller.replace_game(self.moves.rollback(self.game))
            return False
        return True

    def vote_rematch(self) -> bool:
        """Vote to play another game after the current one ended."""
        if (
            self.session.state is not ConnectionState.FINISHED
            or self.session.rematch_voted
        ):
            return False
        if not self._send(Rematch()):
            return False

        self.session.rematch_voted = True
        self.session.reject_code = None
        return True

    def forfeit(self) -> bool:
        """Voluntarily forfeit the active game."""
        if self.session.state is not ConnectionState.PLAYING:
            return False
        if not self._send(Forfeit()):
            return False

        self.session.reject_code = None
        return True

    def return_to_lobby_selector(self) -> bool:
        """Leave the finished or failed session and reopen the lobby picker."""
        if self.session.state not in (
            ConnectionState.FINISHED,
            ConnectionState.ERROR,
        ):
            return False

        if self.session.state is ConnectionState.ERROR:
            if self.client.connected:
                with contextlib.suppress(OSError, RuntimeError):
                    self.client.send(Leave())
            self.client.close()
            self._enter_choosing()
            return True
        if not self._send(Leave()):
            return False

        self._enter_choosing()
        return self._send(ListRequest())

    def close(self) -> None:
        """Leave any lobby or game, then close the connection."""
        self._closed = True
        if self.session.state in JOINED_STATES:
            with contextlib.suppress(OSError, RuntimeError):
                self.client.send(Leave())
        _log.info("closing client")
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

    def _enter_choosing(self) -> None:
        self._finish_reconnect()
        self.moves.reset()
        self.controller.set_local_player(None)
        self.controller.replace_game(hive_native.Game())
        self.session.state = ConnectionState.CHOOSING
        self.session.lobby = None
        self.session.error = None
        self.session.reject_code = None
        self.session.lobby_status = None
        self.session.lobby_count = None
        self.session.awaiting_join = False
        self.session.opponent = None
        self.session.opponent_away = False
        self.session.end_reason = None
        self.session.rematch_voted = False

    def _send(self, command: Command) -> bool:
        _log.debug("sending %s", command)
        try:
            self.client.send(command)
        except (OSError, RuntimeError) as exc:
            _log.error("send failed: %s", exc)
            self._transport_failed(f"send failed: {exc}")
            return False
        return True

    def _resend_unconfirmed(self) -> None:
        """Retry the local move that was still pending during a reconnect."""
        pending = self.moves.pending
        if pending is None or self.session.state is not ConnectionState.PLAYING:
            return
        self._send(to_wire_command(pending.move))

    def _handle(self, message: IncomingMessage) -> None:
        _log.debug("received %s", message)
        allowed = _ALLOWED_STATES.get(type(message))
        if allowed is not None and self.session.state not in allowed:
            self._invalid(
                f"unexpected {type(message).__name__} in {self.session.state.name}"
            )
            return

        try:
            self._dispatch(message)
        except (TypeError, ValueError, RuntimeError) as exc:
            self._invalid(f"invalid server message: {exc}")
            return

        if (
            isinstance(message, _ACK_REQUIRED)
            and self.session.state is not ConnectionState.ERROR
        ):
            self._send(Ack())

        if isinstance(message, Resume):
            self._resend_unconfirmed()

    def _dispatch(self, message: IncomingMessage) -> None:
        match message:
            case Start():
                self._start(message)
            case Resume():
                self._resume(message)
            case PlaceCommand() | MoveCommand():
                move = to_domain_move(message)
                _log.debug("applying remote move: %s", move)
                self.moves.receive(self.game, move)
            case Ack():
                _log.debug("acknowledgement received")
                self.moves.confirm(self.game)
                self.session.reject_code = None
            case Ping():
                _log.debug("ping received")
            case Reject():
                self._reject(message.code)
            case Over():
                self._finish(message)
            case LobbyStatus() | OpponentStatus():
                self._server_status(message)
            case Lobbies():
                self.session.lobbies = list(message.entries)

    def _invalid(self, message: str) -> None:
        """Abandon the connection after an invalid or out-of-state message."""
        _log.error("%s", message)
        if self.session.state in JOINED_STATES:
            with contextlib.suppress(OSError, RuntimeError):
                self.client.send(Leave())
        self.client.close()
        self.session.fail(message)

    def _server_status(self, message: LobbyStatus | OpponentStatus) -> None:
        match message:
            case LobbyStatus():
                self._lobby_status(message)
            case OpponentStatus():
                self.session.opponent_away = message.state == "AWAY"
                _log.info(
                    "opponent %s is %s",
                    self.session.opponent or "unknown",
                    "away" if self.session.opponent_away else "back",
                )

    def _start(self, message: Start) -> None:
        local_player = player_from_colour(message.color)
        if local_player is None:
            self._invalid(f"invalid start colour: {message.color}")
            return

        _log.info("game started vs %s as %s", message.nick, message.color)
        self.controller.set_local_player(local_player)
        self.session.opponent = message.nick
        self.session.awaiting_join = False
        self.session.opponent_away = False
        self.session.end_reason = None
        self.session.reject_code = None
        self.session.rematch_voted = False
        self.session.state = ConnectionState.PLAYING
        self.game.reset()
        self.moves.reset()

    def _resume(self, message: Resume) -> None:
        _log.info(
            "resumed game vs %s as %s (%s)",
            message.opponent,
            message.color,
            message.result.name.lower(),
        )
        self.controller.set_local_player(message.color)
        self.session.opponent = message.opponent
        self.session.awaiting_join = False
        self.session.opponent_away = False
        self.session.reject_code = None
        self.session.error = None
        self.session.rematch_voted = False
        pending = self.moves.pending
        self.moves.reset()

        stacks = [(stack.pos, list(stack.pieces)) for stack in message.stacks]
        self.controller.replace_game(
            hive_native.Game.from_snapshot(
                stacks,
                message.current,
                message.result,
                message.white_turns,
                message.black_turns,
            )
        )
        self.session.state = (
            ConnectionState.PLAYING
            if message.result is GameResult.ONGOING
            else ConnectionState.FINISHED
        )
        self._finish_reconnect()

        if (
            pending is not None
            and self.session.state is ConnectionState.PLAYING
            and self.controller.accepts_input()
            and self.moves.submit(self.game, pending.move)
        ):
            _log.info("re-issuing unconfirmed move after reconnect")

    def _reject(self, code: str) -> None:
        _log.warning("server rejected action: %s", code)
        if self.session.state is ConnectionState.RECONNECTING:
            self._reconnect_failed(code)
            return

        self.session.reject_code = code
        if self.session.rematch_voted:
            self.session.rematch_voted = False
            return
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
            self._invalid(f"invalid over colour: {message.color}")
            return

        _log.info(
            "game over: %s wins (%s)",
            "white" if winner is Player.White else "black",
            message.reason,
        )
        self.game.set_result(_WINNER_RESULT[winner])
        self.session.end_reason = message.reason
        self.session.opponent_away = False
        self.session.reject_code = None
        self.moves.reset()
        self.session.rematch_voted = False
        self.session.state = ConnectionState.FINISHED

    def _lobby_status(self, message: LobbyStatus) -> None:
        if message.state != self.session.lobby_status:
            _log.info(
                "lobby status: %s%s",
                message.state,
                "" if message.count is None else f" ({message.count})",
            )
        self.session.lobby_status = message.state
        self.session.lobby_count = message.count
        self.session.awaiting_join = False
        if (
            message.state == "REMATCH_WAIT"
            and self.session.state is ConnectionState.FINISHED
        ):
            self.session.rematch_voted = True
        elif (
            message.state in ("WAITING", "QUEUED", "PROMOTED")
            and self.session.state is ConnectionState.FINISHED
        ):
            # The survivor returned to the lobby after a forced forfeit or a
            # finished-game leave; show the waiting lobby again.
            self.session.state = ConnectionState.LOBBY
            self.session.end_reason = None
            self.session.rematch_voted = False
            self.session.opponent = None
            self.moves.reset()
        if self.session.state in (
            ConnectionState.CONNECTING,
            ConnectionState.RECONNECTING,
        ):
            self.session.state = ConnectionState.LOBBY
            self.moves.reset()
            self._finish_reconnect()

    def _transport_failed(self, message: str) -> None:
        if self._closed:
            return
        if self.session.state is ConnectionState.RECONNECTING:
            # A send or poll inside the reconnect loop can fail again; keep the
            # window running instead of dropping straight to ERROR.
            self.client.close()
            self._awaiting_reconnect = False
            self._schedule_attempt(message)
            return
        if self.session.lobby is not None and self.session.state in _RESUMABLE_STATES:
            _log.warning("connection lost: %s", message)
            self._begin_reconnect()
            return
        _log.error("connection failed: %s", message)
        self.session.fail(message)

    def _begin_reconnect(self) -> None:
        if self._closed or self.session.lobby is None:
            return
        if self.session.state is ConnectionState.RECONNECTING:
            return

        self.client.close()
        # Remote moves will be superseded by the server's resumed snapshot, but
        # an unconfirmed local move may never have reached the server and is
        # retried after RESUME.
        self.moves.deferred.clear()
        _log.info("reconnecting to lobby %r", self.session.lobby)
        self.session.state = ConnectionState.RECONNECTING
        self.session.error = None
        self.session.reject_code = None
        self._reconnect_started = self._clock()
        self._next_attempt_at = self._reconnect_started
        self._awaiting_reconnect = False
        self._attempt_reconnect()

    def _service_reconnect(self, timeout: float) -> None:
        now = self._clock()
        if self._awaiting_reconnect:
            try:
                messages = self.client.poll(timeout)
            except ValueError as exc:
                self._invalid(f"protocol error during reconnect: {exc}")
                return
            except (ConnectionError, OSError, RuntimeError) as exc:
                self.client.close()
                self._awaiting_reconnect = False
                self._schedule_attempt(str(exc))
                return

            if messages:
                for message in messages:
                    self._handle(message)
                # A buffered RESUME at the window boundary still wins.
                return
            now = self._clock()

        if (
            self._reconnect_started is not None
            and now - self._reconnect_started >= RECONNECT_WINDOW
        ):
            self._reconnect_failed("TIMEOUT")
            return

        if not self._awaiting_reconnect and now >= self._next_attempt_at:
            self._attempt_reconnect()

    def _attempt_reconnect(self) -> None:
        assert self.session.lobby is not None
        try:
            self.client.connect(RECONNECT_CONNECT_TIMEOUT)
            self.client.send(Reconnect(nick=self.nick, lobby=self.session.lobby))
        except (OSError, RuntimeError) as exc:
            self.client.close()
            self._schedule_attempt(str(exc))
            return

        self._awaiting_reconnect = True

    def _schedule_attempt(self, message: str) -> None:
        if self._reconnect_started is None:
            self.session.fail(message)
            return

        elapsed = self._clock() - self._reconnect_started
        if elapsed >= RECONNECT_WINDOW:
            self._reconnect_failed("TIMEOUT")
            return

        delay = min(
            RECONNECT_INTERVAL * (2 ** min(int(elapsed), 8)),
            RECONNECT_MAX_INTERVAL,
        )
        _log.debug("reconnect attempt failed (%s); retrying in %.1fs", message, delay)
        self._next_attempt_at = self._clock() + delay

    def _finish_reconnect(self) -> None:
        if self._awaiting_reconnect:
            _log.info("reconnected")
        self._reconnect_started = None
        self._awaiting_reconnect = False

    def _reconnect_failed(self, reason: str) -> None:
        _log.error("reconnect failed (%s)", reason)
        self._finish_reconnect()
        if self.client.connected:
            with contextlib.suppress(OSError, RuntimeError):
                self.client.send(Leave())
        self.client.close()
        self.moves.reset()
        self.session.lobby = None
        self.session.opponent = None
        self.session.end_reason = None
        self.session.reject_code = None
        self.session.fail("could not reconnect to the server")
