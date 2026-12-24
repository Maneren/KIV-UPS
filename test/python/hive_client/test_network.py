"""Network-session tests driven by a reconnecting mock server."""

from __future__ import annotations

import logging
from collections.abc import Callable

import pytest
from fakes import FakeServer
from helpers import exhausted_white_game, scripted_moves
from hive_client.app.network import RECONNECT_WINDOW, NetworkGame
from hive_client.app.session import ConnectionState
from hive_client.domain import (
    GameResult,
    Move,
    Piece,
    PieceKind,
    Player,
    TilePointer,
)
from hive_client.ui.status import status_line
from hive_client.wire.codec import serialize, to_wire_command
from hive_client.wire.messages import Leave, ListRequest, Reconnect, Rematch

ORIGIN = TilePointer(0, 0)

SCRIPTED_GAME = scripted_moves()


def poll_until(
    network: NetworkGame,
    predicate: Callable[[], bool],
) -> None:
    """Process all queued messages and require ``predicate`` to hold."""
    network.poll()
    if not predicate():
        raise AssertionError(
            f"condition not met; state={network.session.state!r}, "
            f"error={network.session.error!r}"
        )


def start_game(
    server: FakeServer,
    network: NetworkGame,
    colour: str = "W",
    nick: str = "bob",
) -> None:
    """Send START, wait for the session to play, and consume the START ACK."""
    server.send_message(f"HIVE START {colour} {len(nick):02d}{nick}")
    poll_until(network, lambda: network.session.state is ConnectionState.PLAYING)
    server.wait_for_command("HIVE ACK")


def test_connect_sends_login(server: FakeServer, network: NetworkGame) -> None:
    assert network.session.state is ConnectionState.LOBBY
    assert server.frames == [server.login_frame("alice", "demo")]
    assert status_line(network.view().status) == "Lobby demo: waiting for opponent"


@pytest.mark.parametrize(
    ("colour", "expected"),
    [("W", Player.White), ("B", Player.Black)],
)
def test_start_maps_colour_and_gates_input(
    server: FakeServer,
    network: NetworkGame,
    colour: str,
    expected: Player,
) -> None:
    start_game(server, network, colour)

    assert network.controller.local_player is expected
    assert network.session.opponent == "bob"
    assert network.controller.accepts_input() is (expected is Player.White)
    assert network.controller.view().palette_player is expected


def test_remote_place_is_applied_to_native_game(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "B")

    server.send_message("HIVE PLACE 0 0 Q")
    poll_until(network, lambda: bool(network.game.stacks()))

    assert network.game.top(ORIGIN) == Piece(PieceKind.Queen, Player.White)
    assert network.controller.accepts_input()


def test_remote_move_is_applied_to_native_game(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "B")
    server.send_message("HIVE PLACE 0 0 Q")
    poll_until(network, lambda: bool(network.game.stacks()))

    server.send_message("HIVE MOVE 0 0 0 1 Q")
    poll_until(network, lambda: network.game.top(ORIGIN) is None)

    assert network.game.top(TilePointer(0, 1)) == Piece(PieceKind.Queen, Player.White)


def test_local_move_is_applied_optimistically(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    move = Move.place(ORIGIN, PieceKind.Queen)

    assert network.submit_move(move)

    assert network.moves.pending is not None
    assert network.moves.pending.move == move
    assert network.game.top(ORIGIN) == Piece(PieceKind.Queen, Player.White)
    assert not network.controller.accepts_input()
    server.wait_for_command("HIVE PLACE 0 0 Q")


def test_echo_clears_pending_without_applying_twice(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    move = Move.place(ORIGIN, PieceKind.Queen)
    assert network.submit_move(move)

    server.send_message(serialize(to_wire_command(move)))
    poll_until(network, lambda: network.moves.pending is None)

    stacks = network.game.stacks()
    assert len(stacks) == 1
    assert stacks[0][0] == ORIGIN
    assert len(stacks[0][1]) == 1
    assert network.game.current_player is Player.Black


def test_ack_clears_pending(server: FakeServer, network: NetworkGame) -> None:
    start_game(server, network, "W")
    assert network.submit_move(Move.place(ORIGIN, PieceKind.Queen))

    server.send_message("HIVE ACK")
    poll_until(network, lambda: network.moves.pending is None)

    assert len(network.game.stacks()) == 1
    assert network.moves.pending is None


def test_ping_is_acked(server: FakeServer, network: NetworkGame) -> None:
    server.send_message("HIVE PING")

    poll_until(network, lambda: "HIVE ACK" in server.frames)


def test_start_is_acked(server: FakeServer, network: NetworkGame) -> None:
    server.send_message("HIVE START B 03bob")
    poll_until(network, lambda: network.session.state is ConnectionState.PLAYING)

    server.wait_for_command("HIVE ACK")


def acks(server: FakeServer) -> int:
    return server.frames.count("HIVE ACK")


def test_remote_move_is_acked(server: FakeServer, network: NetworkGame) -> None:
    start_game(server, network, "B")
    before = acks(server)

    server.send_message("HIVE PLACE 0 0 Q")

    poll_until(network, lambda: acks(server) > before)


def test_over_is_acked(server: FakeServer, network: NetworkGame) -> None:
    start_game(server, network, "W")
    before = acks(server)

    server.send_message("HIVE OVER B FORFEIT")

    poll_until(network, lambda: acks(server) > before)


def test_reject_restores_snapshot(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    assert network.submit_move(Move.place(ORIGIN, PieceKind.Queen))

    server.send_message("HIVE REJECT ILLEGAL_MOVE")
    poll_until(network, lambda: network.moves.pending is None)

    assert network.game.stacks() == []
    assert network.session.reject_code == "ILLEGAL_MOVE"
    assert "ILLEGAL_MOVE" in status_line(network.view().status)
    assert network.controller.accepts_input()
    assert network.controller.game is network.game


def test_remote_move_while_pending_is_deferred(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    assert network.submit_move(Move.place(ORIGIN, PieceKind.Queen))

    remote = Move.place(TilePointer(1, 0), PieceKind.Queen)
    server.send_message(serialize(to_wire_command(remote)))
    poll_until(network, lambda: bool(network.moves.deferred))
    assert network.game.top(TilePointer(1, 0)) is None

    server.send_message("HIVE ACK")
    poll_until(network, lambda: network.moves.pending is None)

    assert not network.moves.deferred
    assert network.game.top(TilePointer(1, 0)) == Piece(PieceKind.Queen, Player.Black)


def test_over_sets_result_and_finishes(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")

    server.send_message("HIVE OVER W SURROUND")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)

    assert network.game.result is GameResult.WHITE_WINS
    assert not network.controller.accepts_input()
    assert status_line(network.view().status) == "White wins: queen surrounded"


def test_forfeit_names_winner_and_reason(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")

    server.send_message("HIVE OVER B FORFEIT")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)

    assert status_line(network.view().status) == "Black wins: forfeit"


def test_disconnect_names_winner_and_reason(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")

    server.send_message("HIVE OVER B DISCONNECT")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)

    assert status_line(network.view().status) == "Black wins: opponent left"


def test_forfeit_sends_command(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")

    assert network.forfeit()
    server.wait_for_command("HIVE FORFEIT")


def test_forfeit_is_rejected_outside_a_game(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    assert not network.forfeit()


def test_waiting_status_after_finish_returns_to_lobby(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.send_message("HIVE OVER B DISCONNECT")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)

    server.send_message("HIVE LOBBY WAITING 0")
    poll_until(network, lambda: network.session.state is ConnectionState.LOBBY)

    assert network.session.end_reason is None
    assert network.session.rematch_voted is False
    assert network.session.opponent is None


def test_rematch_vote_waits_for_opponent(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.send_message("HIVE OVER W SURROUND")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)
    server.wait_for_command("HIVE ACK")

    assert network.vote_rematch()
    server.wait_for_command(serialize(Rematch()))

    assert network.session.rematch_voted
    assert status_line(network.view().status) == ("Waiting for opponent's rematch vote")

    server.send_message("HIVE LOBBY REMATCH_WAIT 0")
    poll_until(network, lambda: network.session.lobby_status == "REMATCH_WAIT")
    assert network.session.state is ConnectionState.FINISHED
    assert network.session.rematch_voted


def test_rematch_rejection_clears_vote(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.send_message("HIVE OVER W SURROUND")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)
    assert network.vote_rematch()

    server.send_message("HIVE REJECT BAD_STATE")
    poll_until(network, lambda: not network.session.rematch_voted)

    assert network.session.reject_code == "BAD_STATE"
    assert network.session.state is ConnectionState.FINISHED


def test_rematch_start_resets_the_game(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.send_message("HIVE OVER W SURROUND")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)
    assert network.vote_rematch()

    server.send_message("HIVE START W 03bob")
    poll_until(network, lambda: network.session.state is ConnectionState.PLAYING)

    assert not network.session.rematch_voted
    assert network.session.end_reason is None
    assert network.game.stacks() == []


def test_return_to_lobby_selector_after_finished_game(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.send_message("HIVE OVER W SURROUND")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)
    server.wait_for_command("HIVE ACK")

    assert network.return_to_lobby_selector()
    server.wait_for_command(serialize(Leave()))
    server.wait_for_command(serialize(ListRequest()))

    assert network.session.state is ConnectionState.CHOOSING
    assert network.session.lobby is None
    assert network.game.stacks() == []


def test_return_to_lobby_selector_after_error_returns_offline(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.send_message("BOGUS ACK")
    poll_until(network, lambda: network.session.state is ConnectionState.ERROR)

    assert network.return_to_lobby_selector()
    server.wait_for_command(serialize(Leave()))

    assert network.session.state is ConnectionState.CHOOSING
    assert network.session.error is None
    assert not network.connected

    assert network.connect_to("other.example", 9000)
    server.wait_for_command(serialize(ListRequest()))
    assert network.address == ("other.example", 9000)


def test_close_during_game_sends_leave(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")

    network.close()

    server.wait_for_command("HIVE LEAVE")


def test_disconnect_reconnects_and_resumes_game(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")

    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)
    assert status_line(network.view().status) == ("Connection lost: reconnecting...")

    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))
    server.send_message("HIVE RESUME W 03bob B ONGOING 1 0 01 0 0 01 Q W")
    poll_until(network, lambda: network.session.state is ConnectionState.PLAYING)

    assert network.controller.local_player is Player.White
    assert network.session.opponent == "bob"
    assert network.game.top(ORIGIN) == Piece(PieceKind.Queen, Player.White)
    assert not network.controller.accepts_input()

    server.send_message("HIVE PLACE 1 0 Q")
    poll_until(network, network.controller.accepts_input)
    server.wait_for_command("HIVE ACK")


def test_disconnect_in_lobby_reconnects_to_lobby(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)

    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))
    server.send_message("HIVE LOBBY WAITING 0")
    poll_until(network, lambda: network.session.state is ConnectionState.LOBBY)

    assert status_line(network.view().status) == ("Lobby demo: waiting for opponent")


def test_reconnect_rejection_shows_error_until_returning_to_picker(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)

    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))
    server.send_message("HIVE REJECT BAD_STATE")
    poll_until(network, lambda: network.session.state is ConnectionState.ERROR)

    assert "could not reconnect" in status_line(network.view().status)
    assert server.frames.count(server.login_frame("alice", "demo")) == 1

    assert network.return_to_lobby_selector()
    server.wait_for_command(serialize(Leave()))
    assert network.session.state is ConnectionState.CHOOSING
    assert not network.connected


def test_reconnect_resubmits_unconfirmed_move(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    move = Move.place(ORIGIN, PieceKind.Queen)
    assert network.submit_move(move)
    server.wait_for_command(serialize(to_wire_command(move)))

    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)
    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))
    # The server never saw the move, so the resumed state is pre-move.
    server.send_message("HIVE RESUME W 03bob W ONGOING 0 0 0")
    poll_until(network, lambda: network.session.state is ConnectionState.PLAYING)

    assert network.moves.pending is not None
    assert network.game.top(ORIGIN) == Piece(PieceKind.Queen, Player.White)
    server.wait_for_command("HIVE ACK")
    server.wait_for_command(serialize(to_wire_command(move)))
    assert server.frames.count(serialize(to_wire_command(move))) == 2


def test_move_can_be_made_while_reconnecting(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)
    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))

    move = Move.place(ORIGIN, PieceKind.Queen)
    assert network.submit_move(move)
    assert network.moves.pending is not None
    assert network.game.top(ORIGIN) == Piece(PieceKind.Queen, Player.White)
    assert not network.controller.accepts_input()
    assert serialize(to_wire_command(move)) not in server.frames

    server.send_message("HIVE RESUME W 03bob W ONGOING 0 0 0")
    poll_until(network, lambda: network.session.state is ConnectionState.PLAYING)

    server.wait_for_command("HIVE ACK")
    server.wait_for_command(serialize(to_wire_command(move)))


def test_reconnect_connect_attempt_stays_nonblocking(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.client.delay_connect = True
    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)
    reconnect = serialize(Reconnect(nick="alice", lobby="demo"))
    assert reconnect not in server.frames

    move = Move.place(ORIGIN, PieceKind.Queen)
    assert network.submit_move(move)

    server.client.delay_connect = False
    poll_until(network, lambda: reconnect in server.frames)
    server.wait_for_command(reconnect)
    server.send_message("HIVE RESUME W 03bob W ONGOING 0 0 0")
    poll_until(network, lambda: network.session.state is ConnectionState.PLAYING)

    server.wait_for_command("HIVE ACK")
    server.wait_for_command(serialize(to_wire_command(move)))


def test_move_made_while_reconnecting_is_dropped_if_server_applied_it(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)
    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))

    move = Move.place(ORIGIN, PieceKind.Queen)
    assert network.submit_move(move)

    server.send_message("HIVE RESUME W 03bob B ONGOING 0 0 1 0 0 1 Q W")
    poll_until(network, lambda: network.session.state is ConnectionState.PLAYING)

    assert network.moves.pending is None
    assert network.game.top(ORIGIN) == Piece(PieceKind.Queen, Player.White)
    server.wait_for_command("HIVE ACK")
    assert serialize(to_wire_command(move)) not in server.frames


def test_move_while_disconnected_is_retried_after_reconnect(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    move = Move.place(ORIGIN, PieceKind.Queen)

    server.drop_connection()
    assert network.submit_move(move)
    assert network.session.state is ConnectionState.RECONNECTING
    assert network.moves.pending is not None

    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))
    server.send_message("HIVE RESUME W 03bob W ONGOING 0 0 0")
    poll_until(network, lambda: network.session.state is ConnectionState.PLAYING)

    server.wait_for_command("HIVE ACK")
    server.wait_for_command(serialize(to_wire_command(move)))


def test_reconnect_discards_move_already_applied_by_server(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    move = Move.place(ORIGIN, PieceKind.Queen)
    assert network.submit_move(move)
    server.wait_for_command(serialize(to_wire_command(move)))

    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)
    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))
    # The move reached the server before the disconnect; it is now Black's turn.
    server.send_message("HIVE RESUME W 03bob B ONGOING 0 0 1 0 0 1 Q W")
    poll_until(network, lambda: network.session.state is ConnectionState.PLAYING)

    assert network.moves.pending is None
    assert network.game.top(ORIGIN) == Piece(PieceKind.Queen, Player.White)
    server.wait_for_command("HIVE ACK")
    assert server.frames.count(serialize(to_wire_command(move))) == 1


def test_reconnect_times_out_without_server() -> None:
    now = [0.0]
    with FakeServer() as server:
        network = NetworkGame(
            server.host,
            server.port,
            "alice",
            "demo",
            client=server.client,
            clock=lambda: now[0],
        )
        network.connect()
        server.client.fail_connect = True
        server.drop_connection()

        network.poll()
        assert network.session.state is ConnectionState.RECONNECTING

        now[0] = RECONNECT_WINDOW + 1
        network.poll()

    assert network.session.state is ConnectionState.ERROR
    assert network.session.error is not None


def test_buffered_resume_is_honoured_at_window_boundary() -> None:
    now = [0.0]
    with FakeServer() as server:
        network = NetworkGame(
            server.host,
            server.port,
            "alice",
            "demo",
            client=server.client,
            clock=lambda: now[0],
        )
        network.connect()
        server.wait_for_command(server.login_frame("alice", "demo"))
        server.drop_connection()
        network.poll()
        assert network.session.state is ConnectionState.RECONNECTING
        server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))

        server.send_message("HIVE RESUME W 03bob W ONGOING 0 0 0")
        now[0] = RECONNECT_WINDOW + 1
        network.poll()

        assert network.session.state is ConnectionState.PLAYING


def test_send_failure_during_reconnect_keeps_retrying() -> None:
    now = [0.0]
    with FakeServer() as server:
        network = NetworkGame(
            server.host,
            server.port,
            "alice",
            "demo",
            client=server.client,
            clock=lambda: now[0],
        )
        network.connect()
        server.wait_for_command(server.login_frame("alice", "demo"))
        server.drop_connection()
        network.poll()
        server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))

        server.client.fail_send = True
        server.send_message("HIVE PING")
        network.poll()
        assert network.session.state is ConnectionState.RECONNECTING

        server.client.fail_send = False
        now[0] = 2.0
        network.poll()
        assert network.session.state is ConnectionState.RECONNECTING
        server.send_message("HIVE RESUME W 03bob W ONGOING 0 0 0")
        network.poll()
        assert network.session.state is ConnectionState.PLAYING


def test_resume_after_finished_game_preserves_end_reason(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.send_message("HIVE OVER B DISCONNECT")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)
    assert network.session.end_reason == "DISCONNECT"
    server.wait_for_command("HIVE ACK")

    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)
    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))
    server.send_message("HIVE RESUME W 03bob W BLACK 1 0 0")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)

    assert network.session.end_reason == "DISCONNECT"


def test_no_move_while_reconnecting_a_finished_game(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    server.send_message("HIVE OVER B DISCONNECT")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)
    server.wait_for_command("HIVE ACK")

    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)
    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))

    assert not network.controller.accepts_input()
    assert not network.submit_move(Move.place(ORIGIN, PieceKind.Queen))


def test_reconnect_to_lobby_discards_pending_move(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")
    move = Move.place(ORIGIN, PieceKind.Queen)
    assert network.submit_move(move)
    server.wait_for_command(serialize(to_wire_command(move)))

    server.drop_connection()
    poll_until(network, lambda: network.session.state is ConnectionState.RECONNECTING)
    server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))
    server.send_message("HIVE LOBBY WAITING 0")
    poll_until(network, lambda: network.session.state is ConnectionState.LOBBY)

    assert network.moves.pending is None


def test_malformed_frame_sets_error(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    server.send_message("BOGUS ACK")

    poll_until(network, lambda: network.session.state is ConnectionState.ERROR)

    assert network.session.error is not None


def test_malformed_frame_disconnects(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    server.send_message("BOGUS ACK")

    poll_until(network, lambda: network.session.state is ConnectionState.ERROR)

    assert not server.client.connected


def test_move_outside_playing_state_is_rejected(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    server.send_message("HIVE PLACE 0 0 Q")

    poll_until(network, lambda: network.session.state is ConnectionState.ERROR)

    assert network.game.stacks() == []


def test_opponent_outage_is_shown_in_status(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    start_game(server, network, "W")

    server.send_message("HIVE OPPONENT AWAY")
    poll_until(
        network,
        lambda: "unavailable" in status_line(network.view().status).lower(),
    )
    assert network.session.state is ConnectionState.PLAYING

    server.send_message("HIVE OPPONENT BACK")
    poll_until(
        network,
        lambda: "unavailable" not in status_line(network.view().status).lower(),
    )


def test_moves_and_pings_are_logged_at_debug(
    server: FakeServer,
    network: NetworkGame,
    caplog: pytest.LogCaptureFixture,
) -> None:
    with caplog.at_level(logging.DEBUG, logger="hive_client"):
        start_game(server, network, "W")
        move = Move.place(ORIGIN, PieceKind.Queen)
        assert network.submit_move(move)
        server.wait_for_command(serialize(to_wire_command(move)))
        before = acks(server)
        server.send_message("HIVE PING")
        poll_until(network, lambda: acks(server) > before)

    messages = [
        record.getMessage().lower()
        for record in caplog.records
        if record.name.startswith("hive_client")
    ]
    assert any("local move" in message for message in messages)
    assert any("ping" in message for message in messages)


def test_session_events_are_logged(
    server: FakeServer,
    network: NetworkGame,
    caplog: pytest.LogCaptureFixture,
) -> None:
    with caplog.at_level(logging.INFO, logger="hive_client"):
        start_game(server, network, "W")
        server.send_message("HIVE OVER W SURROUND")
        poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)

    records = [r for r in caplog.records if r.name.startswith("hive_client")]
    messages = [r.getMessage().lower() for r in records]
    assert any("bob" in message or "start" in message for message in messages)
    assert any("surround" in message or "win" in message for message in messages)


def test_errors_are_logged(
    server: FakeServer,
    network: NetworkGame,
    caplog: pytest.LogCaptureFixture,
) -> None:
    with caplog.at_level(logging.ERROR, logger="hive_client"):
        server.send_message("BOGUS ACK")
        poll_until(network, lambda: network.session.state is ConnectionState.ERROR)

    records = [r for r in caplog.records if r.name.startswith("hive_client")]
    messages = [r.getMessage().lower() for r in records]
    assert any("bogus" in message or "magic" in message for message in messages)


@pytest.mark.parametrize("colour", ["W", "B"])
def test_game_over_message_finishes_session(
    server: FakeServer,
    network: NetworkGame,
    colour: str,
) -> None:
    start_game(server, network, colour)
    local_is_white = colour == "W"

    for index, move in enumerate(SCRIPTED_GAME):
        if (index % 2 == 0) is local_is_white:
            assert network.submit_move(move)
            wire = serialize(to_wire_command(move))
            server.wait_for_command(wire)
            server.send_message(wire)
            poll_until(network, lambda: network.moves.pending is None)
        else:
            server.send_message(serialize(to_wire_command(move)))
            poll_until(
                network,
                lambda: network.game.current_player is network.controller.local_player,
            )
        server.wait_for_command("HIVE ACK")

    assert network.game.result is GameResult.ONGOING
    assert len(network.game.stacks()) == len(SCRIPTED_GAME)

    server.send_message("HIVE OVER W SURROUND")
    poll_until(network, lambda: network.session.state is ConnectionState.FINISHED)
    assert network.game.result is GameResult.WHITE_WINS


def test_local_move_passes_a_stuck_opponent(
    server: FakeServer,
    network: NetworkGame,
) -> None:
    """After Black's move, White has no legal action and the turn returns to Black."""
    start_game(server, network, "B")
    network.controller.game = exhausted_white_game()
    move = Move.place(TilePointer(-1, 0), PieceKind.Ant)

    assert network.submit_move(move)
    wire = serialize(to_wire_command(move))
    server.wait_for_command(wire)
    server.send_message(wire)
    poll_until(network, lambda: network.moves.pending is None)

    assert network.game.current_player is Player.Black
    assert network.controller.accepts_input()


def test_connect_without_lobby_requests_listing(server: FakeServer) -> None:
    network = NetworkGame(server.host, server.port, "alice", None, client=server.client)
    network.connect()
    try:
        server.wait_for_command(serialize(ListRequest()))
        assert network.session.state is ConnectionState.CHOOSING
        assert status_line(network.view().status) == "Choose a lobby"

        server.send_message("HIVE LOBBIES 02 05alpha 01 04beta 01")
        poll_until(network, lambda: bool(network.lobbies))

        assert network.lobbies == [("alpha", 1), ("beta", 1)]
    finally:
        network.close()


def test_offline_picker_poll_is_noop(server: FakeServer) -> None:
    network = NetworkGame(server.host, server.port, "alice", None, client=server.client)

    assert network.session.state is ConnectionState.CHOOSING
    network.poll()

    assert network.session.state is ConnectionState.CHOOSING
    assert network.session.error is None
    assert not network.connected


def test_connect_to_changes_address_and_requests_list(server: FakeServer) -> None:
    network = NetworkGame(server.host, server.port, "alice", None, client=server.client)

    assert network.connect_to("other.example", 9000)

    assert network.address == ("other.example", 9000)
    assert server.client.address == ("other.example", 9000)
    assert network.session.state is ConnectionState.CHOOSING
    server.wait_for_command(serialize(ListRequest()))


def test_connect_to_failure_returns_to_picker(server: FakeServer) -> None:
    network = NetworkGame(server.host, server.port, "alice", None, client=server.client)
    server.client.fail_connect = True

    assert not network.connect_to("other.example", 9000)

    assert network.session.state is ConnectionState.CHOOSING
    assert network.session.error is not None
    assert "connection failed" in network.session.error
    assert not network.connected

    server.client.fail_connect = False
    assert network.connect_to("other.example", 9000)
    assert network.session.error is None
    server.wait_for_command(serialize(ListRequest()))


def test_select_lobby_joins_and_enters_lobby(server: FakeServer) -> None:
    network = NetworkGame(server.host, server.port, "alice", None, client=server.client)
    network.connect()
    try:
        server.wait_for_command(serialize(ListRequest()))

        assert network.select_lobby("alpha")
        assert network.session.state is ConnectionState.CONNECTING
        server.wait_for_command(server.login_frame("alice", "alpha"))

        server.send_message("HIVE LOBBY WAITING 0")
        poll_until(network, lambda: network.session.state is ConnectionState.LOBBY)

        assert status_line(network.view().status) == "Lobby alpha: waiting for opponent"
    finally:
        network.close()


def test_rejected_join_returns_to_picker_and_refreshes(
    server: FakeServer,
) -> None:
    network = NetworkGame(server.host, server.port, "alice", None, client=server.client)
    network.connect()
    try:
        server.wait_for_command(serialize(ListRequest()))
        assert network.select_lobby("alpha")
        server.wait_for_command(server.login_frame("alice", "alpha"))

        server.send_message("HIVE REJECT BAD_STATE")
        poll_until(network, lambda: network.session.state is ConnectionState.CHOOSING)

        assert network.session.lobby is None
        assert network.session.reject_code == "BAD_STATE"
        assert "BAD_STATE" in status_line(network.view().status)
        server.wait_for_command(serialize(ListRequest()))
    finally:
        network.close()


def test_select_lobby_rejects_invalid_name(server: FakeServer) -> None:
    network = NetworkGame(server.host, server.port, "alice", None, client=server.client)
    network.connect()
    try:
        server.wait_for_command(serialize(ListRequest()))

        assert not network.select_lobby("ab")
        assert network.session.state is ConnectionState.CHOOSING
        assert network.session.reject_code == "BAD_SYNTAX"
    finally:
        network.close()


def test_select_lobby_can_change_nick(server: FakeServer) -> None:
    network = NetworkGame(server.host, server.port, "alice", None, client=server.client)
    network.connect()
    try:
        server.wait_for_command(serialize(ListRequest()))

        assert network.select_lobby("alpha", nick="bob")
        server.wait_for_command(server.login_frame("bob", "alpha"))
        assert network.nick == "bob"
    finally:
        network.close()


def test_select_lobby_rejects_invalid_nick(server: FakeServer) -> None:
    network = NetworkGame(server.host, server.port, "alice", None, client=server.client)
    network.connect()
    try:
        server.wait_for_command(serialize(ListRequest()))

        assert not network.select_lobby("alpha", nick="ab")
        assert network.nick == "alice"
        assert network.session.state is ConnectionState.CHOOSING
        assert network.session.reject_code == "BAD_SYNTAX"
    finally:
        network.close()
