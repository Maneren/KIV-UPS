"""Shared fixtures and builders for the Hive client tests."""

from __future__ import annotations

from collections.abc import Callable, Iterator

import hive_native
import pytest
from fakes import FakeServer
from hive_client.app.controller import GameController
from hive_client.app.network import NetworkGame
from hive_client.domain.game import ORIGIN
from hive_client.domain.geometry import TilePointer
from hive_client.domain.moves import Move
from hive_client.domain.pieces import Piece, PieceKind, Player


def seated(
    game: hive_native.Game | None = None,
    *,
    local_player: Player = Player.White,
    submit: Callable[[Move], bool] | None = None,
    can_act: Callable[[], bool] = lambda: True,
) -> GameController:
    """Build a controller without raylib, optionally around an existing game."""
    native = hive_native.Game() if game is None else game
    return GameController(
        native,
        submit or native.submit,
        can_act=can_act,
        local_player=local_player,
    )


def top(game: hive_native.Game, tile: TilePointer) -> Piece:
    """Return the top piece on ``tile`` and fail if the tile is empty."""
    piece = game.top(tile)
    assert piece is not None
    return piece


def white_queen_and_black_ant() -> hive_native.Game:
    """A game state with White's queen at the origin and a Black ant adjacent."""
    game = hive_native.Game()
    # ``apply`` is the low-level transition used for setting up fixtures.
    game.apply(Move.place(ORIGIN, PieceKind.Queen))
    game.apply(Move.place(TilePointer(1, 0), PieceKind.Ant))
    return game


@pytest.fixture
def server() -> Iterator[FakeServer]:
    with FakeServer() as server:
        yield server


@pytest.fixture
def network(server: FakeServer) -> Iterator[NetworkGame]:
    game = NetworkGame(
        server.host,
        server.port,
        "alice",
        "demo",
        client=server.client,
    )
    game.connect()
    server.wait_for_command(server.login_frame("alice", "demo"))
    yield game
    game.close()
