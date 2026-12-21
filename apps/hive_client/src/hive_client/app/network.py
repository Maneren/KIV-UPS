"""Networked game session built on the wire protocol and the native engine."""

from __future__ import annotations

import contextlib
import logging
import time
from collections.abc import Callable
from dataclasses import dataclass

import hive_native

from hive_client.app.controller import GameController
from hive_client.app.interaction import is_local_turn
from hive_client.app.optimistic import MoveSync
from hive_client.app.session import (
    JOINED_STATES,
    ConnectionState,
    Session,
)
from hive_client.app.view import ClientView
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

#: Keepalive detects a dead link in ~11 s. This window lets a cable replugged
#: at ~30 s reconnect while staying inside the server's grace period.
RECONNECT_WINDOW = 22.0
RECONNECT_INTERVAL = 0.25
RECONNECT_MAX_INTERVAL = 0.5

_log = logging.getLogger(__name__)

_WINNER_RESULT = {
    Player.White: GameResult.WHITE_WINS,
    Player.Black: GameResult.BLACK_WINS,
}

# Server messages that are only meaningful in particular client states. Messages
# not listed here (ACK, PING, REJECT) are valid in every state.
_ALLOWED_STATES: dict[type, frozenset[ConnectionState]] = {
    Start: JOINED_STATES - {ConnectionState.PLAYING},
    Resume: frozenset({ConnectionState.RECONNECTING}),
    Over: frozenset({ConnectionState.PLAYING}),
    LobbyStatus: JOINED_STATES | {ConnectionState.RECONNECTING},
    OpponentStatus: frozenset({ConnectionState.PLAYING}),
    Lobbies: JOINED_STATES | {ConnectionState.CHOOSING, ConnectionState.RECONNECTING},
    PlaceCommand: frozenset({ConnectionState.PLAYING}),
    MoveCommand: frozenset({ConnectionState.PLAYING}),
}

_ACK_REQUIRED = (Start, Resume, PlaceCommand, MoveCommand, Over, Ping)


@dataclass
class _ReconnectState:
    """Timing and in-flight state of the current reconnect window."""

    started_at: float | None = None
    next_attempt_at: float = 0.0
    connecting: bool = False
    awaiting_reply: bool = False


class NetworkGame:
    """A Hive game played against a server."""

    # Local moves are optimistic and rolled back on rejection; remote moves go
    # through the native engine, the source of truth for board and turn state.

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
        self.client = client or HiveClient(host, port)
        self.client.set_address(host, port)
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
        self._reconnect = _ReconnectState()

    @property
    def game(self) -> hive_native.Game:
        """Return the native game owned by the controller."""
        return self.controller.game

    @property
    def address(self) -> tuple[str, int]:
        """Return the server ``(host, port)`` currently targeted."""
        return self.client.address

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
        self.client.set_address(host, port)
        _log.info("connecting to %s:%d", host, port)
        if (error := self._open_and_send(ListRequest(), timeout)) is not None:
            self.session.enter_picker(
                error=f"connection failed: {error}",
                clear_lobbies=True,
            )
            return False
        _log.info("connected, requesting lobby list")
        self.session.enter_picker(clear_lobbies=True)
        return True

    def connect(self, timeout: float = DEFAULT_CONNECT_TIMEOUT) -> None:
        """Open the transport and join the lobby, or request the lobby list."""
        lobby = self.session.lobby
        command: Command = (
            ListRequest() if lobby is None else Login(nick=self.nick, lobby=lobby)
        )
        if (error := self._open_and_send(command, timeout)) is not None:
            self.session.fail(f"connection failed: {error}")
            return
        if lobby is None:
            self.session.enter_picker(clear_lobbies=True)
            _log.info("connected, requesting lobby list")
        else:
            self.session.enter_lobby()
            _log.info("connected, joining lobby %r as %r", lobby, self.nick)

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
            self.session.set_reject("BAD_SYNTAX")
            return False
        if not self._send(Login(nick=nickname, lobby=name)):
            return False

        _log.info("joining lobby %r as %r", name, nickname)

        self.nick = nickname
        self.session.begin_join(name)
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
        """Drain available server messages."""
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
        self.session.clear_reject()
        sent = self.session.state is not ConnectionState.RECONNECTING and self._send(
            to_wire_command(move)
        )
        if not sent:
            # A failed send or an ongoing reconnect holds the optimistic move;
            # RESUME re-issues it. Roll back only when no reconnect can follow.
            if self.session.state is not ConnectionState.RECONNECTING:
                self.controller.replace_game(self.moves.rollback(self.game))
                return False
            _log.debug("holding local move until reconnect: %s", move)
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

        self.session.mark_rematch_voted()
        return True

    def forfeit(self) -> bool:
        """Voluntarily forfeit the active game."""
        if self.session.state is not ConnectionState.PLAYING:
            return False
        if not self._send(Forfeit()):
            return False

        self.session.clear_reject()
        return True

    def return_to_lobby_selector(self) -> bool:
        """Leave the finished or failed session and reopen the lobby picker."""
        if self.session.state not in (
            ConnectionState.FINISHED,
            ConnectionState.ERROR,
        ):
            return False

        if self.session.state is ConnectionState.ERROR:
            self._leave_and_close(force=True)
            self._enter_choosing()
            return True
        if not self._send(Leave()):
            return False

        self._enter_choosing()
        return self._send(ListRequest())

    def close(self) -> None:
        """Leave any lobby or game, then close the connection."""
        self._closed = True
        self._leave_and_close()
        _log.info("closing client")

    def view(self) -> ClientView:
        """Return the immutable presentation snapshot for one frame."""
        return ClientView(
            status=self.session.status(
                game_result=self.game.result,
                your_turn=is_local_turn(self.game, self.controller.local_player),
                awaiting_confirmation=self.moves.awaiting_confirmation,
            ),
            game=self.controller.view(),
        )

    def _input_open(self) -> bool:
        return (
            not self._closed
            and self.session.state
            in (ConnectionState.PLAYING, ConnectionState.RECONNECTING)
            and self.game.result is GameResult.ONGOING
            and not self.moves.awaiting_confirmation
        )

    def _enter_choosing(self) -> None:
        self._finish_reconnect()
        self.moves.reset()
        self.controller.set_local_player(None)
        self.controller.replace_game(hive_native.Game())
        self.session.enter_picker()

    def _open_and_send(self, command: Command, timeout: float) -> str | None:
        try:
            self.client.connect(timeout)
            self.client.send(command)
        except (OSError, RuntimeError) as exc:
            _log.error("connection failed: %s", exc)
            self.client.close()
            return str(exc)
        return None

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
                self.session.clear_reject()
            case Ping():
                _log.debug("ping received")
            case Reject():
                self._reject(message.code)
            case Over():
                self._finish(message)
            case LobbyStatus() | OpponentStatus():
                self._server_status(message)
            case Lobbies():
                self.session.set_lobbies(message.entries)

    def _leave_and_close(self, *, force: bool = False) -> None:
        """Send LEAVE when joined (or ``force``d), then close the transport."""
        if self.client.connected and (force or self.session.state in JOINED_STATES):
            with contextlib.suppress(OSError, RuntimeError):
                self.client.send(Leave())
        self.client.close()

    def _invalid(self, message: str) -> None:
        """Abandon the connection after an invalid or out-of-state message."""
        _log.error("%s", message)
        self._leave_and_close()
        self.session.fail(message)

    def _server_status(self, message: LobbyStatus | OpponentStatus) -> None:
        match message:
            case LobbyStatus():
                self._lobby_status(message)
            case OpponentStatus():
                self.session.set_opponent_away(away=message.state == "AWAY")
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
        self.session.start_game(message.nick)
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
        self.session.resume_game(
            message.opponent,
            ConnectionState.PLAYING
            if message.result is GameResult.ONGOING
            else ConnectionState.FINISHED,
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

        if self.session.rematch_voted:
            self.session.reject_rematch(code)
            return
        if self.session.awaiting_join:
            self.session.enter_picker(reject_code=code)
            self.refresh_lobbies()
            return
        self.session.set_reject(code)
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
        self.session.finish_game(message.reason)
        self.moves.reset()

    def _lobby_status(self, message: LobbyStatus) -> None:
        if message.state != self.session.lobby_status:
            _log.info(
                "lobby status: %s%s",
                message.state,
                "" if message.count is None else f" ({message.count})",
            )
        previous = self.session.state
        self.session.apply_lobby_status(message.state, message.count)
        if (
            previous is ConnectionState.FINISHED
            and self.session.state is ConnectionState.LOBBY
        ):
            self.moves.reset()
        if previous in (
            ConnectionState.CONNECTING,
            ConnectionState.RECONNECTING,
        ):
            self.moves.reset()
            self._finish_reconnect()

    def _transport_failed(self, message: str) -> None:
        if self._closed:
            return
        if self.session.state is ConnectionState.RECONNECTING:
            # A send or poll inside the reconnect loop can fail again; keep the
            # window running instead of dropping straight to ERROR.
            self.client.close()
            self._reconnect.connecting = False
            self._reconnect.awaiting_reply = False
            self._schedule_attempt(message)
            return
        if self.session.lobby is not None and self.session.state in JOINED_STATES:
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
        self.moves.discard_deferred()
        _log.info("reconnecting to lobby %r", self.session.lobby)
        self.session.begin_reconnect()
        started = self._clock()
        self._reconnect = _ReconnectState(
            started_at=started,
            next_attempt_at=started,
        )
        self._attempt_reconnect()

    def _service_reconnect(self, timeout: float) -> None:
        reconnect = self._reconnect
        if reconnect.connecting:
            if not self._finish_connecting(timeout):
                return
            timeout = 0.0
        if reconnect.awaiting_reply:
            messages = self._poll_reconnect(timeout)
            if messages is None:
                return
            if messages:
                for message in messages:
                    self._handle(message)
                # A buffered RESUME at the window boundary still wins.
                return
        if self._reconnect_expired():
            self._reconnect_failed("TIMEOUT")
            return
        if (
            not reconnect.connecting
            and not reconnect.awaiting_reply
            and self._clock() >= reconnect.next_attempt_at
        ):
            self._attempt_reconnect()

    def _finish_connecting(self, timeout: float) -> bool:
        reconnect = self._reconnect
        try:
            connected = self.client.finish_connect(timeout)
        except (OSError, RuntimeError) as exc:
            self.client.close()
            reconnect.connecting = False
            self._schedule_attempt(str(exc))
            return False
        if not connected:
            if self._reconnect_expired():
                self._reconnect_failed("TIMEOUT")
            return False
        reconnect.connecting = False
        self._send_reconnect()
        return self.session.state is ConnectionState.RECONNECTING

    def _poll_reconnect(self, timeout: float) -> list[IncomingMessage] | None:
        reconnect = self._reconnect
        try:
            return self.client.poll(timeout)
        except ValueError as exc:
            self._invalid(f"protocol error during reconnect: {exc}")
            return None
        except (ConnectionError, OSError, RuntimeError) as exc:
            self.client.close()
            reconnect.awaiting_reply = False
            self._schedule_attempt(str(exc))
            return None

    def _reconnect_expired(self) -> bool:
        reconnect = self._reconnect
        return (
            reconnect.started_at is not None
            and self._clock() - reconnect.started_at >= RECONNECT_WINDOW
        )

    def _attempt_reconnect(self) -> None:
        assert self.session.lobby is not None
        try:
            pending = self.client.begin_connect()
        except (OSError, RuntimeError) as exc:
            self.client.close()
            self._schedule_attempt(str(exc))
            return

        if pending:
            self._reconnect.connecting = True
            try:
                if not self.client.finish_connect(0.0):
                    return
            except (OSError, RuntimeError) as exc:
                self.client.close()
                self._reconnect.connecting = False
                self._schedule_attempt(str(exc))
                return
            self._reconnect.connecting = False
        self._send_reconnect()

    def _send_reconnect(self) -> None:
        assert self.session.lobby is not None
        try:
            self.client.send(Reconnect(nick=self.nick, lobby=self.session.lobby))
        except (OSError, RuntimeError) as exc:
            self.client.close()
            self._schedule_attempt(str(exc))
            return

        self._reconnect.awaiting_reply = True

    def _schedule_attempt(self, message: str) -> None:
        reconnect = self._reconnect
        if reconnect.started_at is None:
            self.session.fail(message)
            return

        elapsed = self._clock() - reconnect.started_at
        if elapsed >= RECONNECT_WINDOW:
            self._reconnect_failed("TIMEOUT")
            return

        delay = min(
            RECONNECT_INTERVAL * (2 ** min(int(elapsed), 8)),
            RECONNECT_MAX_INTERVAL,
        )
        _log.debug("reconnect attempt failed (%s); retrying in %.1fs", message, delay)
        reconnect.next_attempt_at = self._clock() + delay

    def _finish_reconnect(self) -> None:
        if self._reconnect.awaiting_reply:
            _log.info("reconnected")
        self._reconnect = _ReconnectState()

    def _reconnect_failed(self, reason: str) -> None:
        _log.error("reconnect failed (%s)", reason)
        self._finish_reconnect()
        self._leave_and_close(force=True)
        self.moves.reset()
        self.session.fail("could not reconnect to the server")
