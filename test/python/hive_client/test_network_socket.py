"""Real-socket integration tests for the network session."""

from __future__ import annotations

import time
from collections.abc import Callable

from hive_client.app.network import NetworkGame
from hive_client.app.session import ConnectionState
from hive_client.domain import Move, Piece, PieceKind, Player, TilePointer
from hive_client.wire.codec import serialize, to_wire_command
from hive_client.wire.messages import Reconnect
from mock_server import MockHiveServer

ORIGIN = TilePointer(0, 0)


def wait_for(
    network: NetworkGame,
    predicate: Callable[[], bool],
    timeout: float = 2.0,
) -> None:
    """Poll a real-socket session until ``predicate`` holds."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        network.poll(timeout=0.05)
        if predicate():
            return
    raise AssertionError(
        f"condition not met; state={network.session.state!r}, "
        f"error={network.session.error!r}"
    )


def test_real_socket_game_flow() -> None:
    """Login, start, submit a move, and receive its ACK over a real socket."""
    with MockHiveServer() as server:
        network = NetworkGame(server.host, server.port, "alice", "demo")
        network.connect()
        try:
            server.wait_for_command(server.login_frame("alice", "demo"))
            server.send_message("HIVE START W 03bob")
            wait_for(network, lambda: network.session.state is ConnectionState.PLAYING)
            server.wait_for_command("HIVE ACK")

            move = Move.place(ORIGIN, PieceKind.Queen)
            assert network.submit_move(move)
            server.wait_for_command(serialize(to_wire_command(move)))

            server.send_message("HIVE ACK")
            wait_for(network, lambda: network.moves.pending is None)

            assert network.game.top(ORIGIN) == Piece(PieceKind.Queen, Player.White)
            assert not network.controller.accepts_input()
        finally:
            network.close()


def test_real_socket_reconnect_resumes_game() -> None:
    """A dropped socket reconnects and restores the game from RESUME."""
    with MockHiveServer() as server:
        network = NetworkGame(server.host, server.port, "alice", "demo")
        network.connect()
        try:
            server.wait_for_command(server.login_frame("alice", "demo"))
            server.send_message("HIVE START W 03bob")
            wait_for(network, lambda: network.session.state is ConnectionState.PLAYING)
            server.wait_for_command("HIVE ACK")

            server.drop_connection()
            wait_for(
                network,
                lambda: network.session.state is ConnectionState.RECONNECTING,
            )
            server.wait_for_command(serialize(Reconnect(nick="alice", lobby="demo")))

            server.send_message("HIVE RESUME W 03bob B ONGOING 1 0 01 0 0 01 Q W")
            wait_for(network, lambda: network.session.state is ConnectionState.PLAYING)

            assert network.game.top(ORIGIN) == Piece(PieceKind.Queen, Player.White)
            assert not network.controller.accepts_input()
        finally:
            network.close()
