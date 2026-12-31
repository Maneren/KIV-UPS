"""Shared builders used by the Hive client tests."""

from __future__ import annotations

from collections.abc import Callable
from pathlib import Path

import hive_native
from hive_client.app.controller import GameController
from hive_client.domain import (
    Move,
    Piece,
    PieceKind,
    Player,
    TilePointer,
)
from hive_client.domain.game import ORIGIN
from hive_client.domain.pieces import PIECE_LETTERS

FIXTURES = Path(__file__).parents[2] / "fixtures"
_LETTER_TO_KIND = {letter: kind for kind, letter in PIECE_LETTERS.items()}


def scripted_moves() -> tuple[Move, ...]:
    """Load the placement corpus shared with the C++ game tests."""
    corpus = FIXTURES / "scripted_moves.txt"
    return tuple(
        Move.place(TilePointer(int(p), int(q)), _LETTER_TO_KIND[kind])
        for _, p, q, kind in (
            line.split()
            for line in corpus.read_text().splitlines()
            if line and not line.startswith("#")
        )
    )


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


# Mirrors ``white_stuck_game`` in test/support/hive_fixtures.hpp.
_PIECE_ORDER = (
    PieceKind.Queen,
    PieceKind.Spider,
    PieceKind.Spider,
    PieceKind.Beetle,
    PieceKind.Beetle,
    PieceKind.Grasshopper,
    PieceKind.Grasshopper,
    PieceKind.Grasshopper,
    PieceKind.Ant,
    PieceKind.Ant,
    PieceKind.Ant,
)


def exhausted_white_game() -> hive_native.Game:
    """Place every White piece, cover each with a Black one; White is stuck."""
    game = hive_native.Game()
    for index, kind in enumerate(_PIECE_ORDER):
        tile = TilePointer(index * 2, 0)
        game.apply(Move.place(tile, kind))
        if index + 1 < len(_PIECE_ORDER):
            game.apply(Move.place(tile, kind))
    return game
