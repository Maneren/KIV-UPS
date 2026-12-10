"""Tests for the native Hive engine binding and Python value objects."""

from __future__ import annotations

from pathlib import Path
from typing import cast

import hive_native
import pytest
from hive_client.domain import (
    GameResult,
    Move,
    Piece,
    PieceKind,
    Player,
    TilePointer,
)
from hive_client.domain.moves import MOVE, PLACE
from hive_client.wire.codec import piece_kind_from_letter

QUEEN = 0
WHITE = 1
BLACK = 0

ORIGIN = TilePointer(0, 0)
WHITE_QUEEN = Piece(PieceKind.Queen, Player.White)


def test_opening_placement() -> None:
    game = hive_native.Game()

    assert game.current_player is Player.White
    assert game.result is GameResult.ONGOING
    assert game.stacks() == []
    assert game.placement_targets() == [ORIGIN]

    assert game.submit(Move.place(ORIGIN, PieceKind.Queen))

    assert game.current_player is Player.Black
    assert game.stacks()
    assert game.stacks() == [(ORIGIN, [WHITE_QUEEN])]
    assert game.top(ORIGIN) == WHITE_QUEEN
    assert game.remaining(Player.White)[PieceKind.Queen] == 0
    assert game.has_placed_queen(Player.White)
    assert not game.has_placed_queen(Player.Black)


def test_scripted_opening_matches_cpp_suite() -> None:
    """The shared placement corpus is accepted by the Python engine."""
    corpus = Path(__file__).parents[2] / "fixtures" / "scripted_moves.txt"
    lines = [
        line
        for line in corpus.read_text().splitlines()
        if line and not line.startswith("#")
    ]
    moves = [
        Move.place(TilePointer(int(p), int(q)), piece_kind_from_letter(kind))
        for _, p, q, kind in (line.split() for line in lines)
    ]

    game = hive_native.Game()
    for move in moves:
        assert game.submit(move)

    assert game.result is GameResult.ONGOING
    assert game.current_player is Player.Black
    assert len(game.stacks()) == len(moves)


def test_submit_reports_legality() -> None:
    """The binding turns illegal moves into ``False`` instead of raising."""
    game = hive_native.Game()
    game.apply(Move.place(ORIGIN, PieceKind.Queen))

    assert game.submit(Move.place(TilePointer(1, 0), PieceKind.Queen))
    assert not game.submit(Move.place(TilePointer(10, 10), PieceKind.Queen))


def test_invalid_records_raise_value_error() -> None:
    game = hive_native.Game()

    with pytest.raises(ValueError):
        game.submit(cast(Move, (PLACE, 0, 0)))
    with pytest.raises(ValueError):
        game.submit(cast(Move, (2, 0, 0, 0, 0, QUEEN)))
    with pytest.raises(ValueError):
        game.remaining(cast(Player, 2))


def test_board_errors_propagate() -> None:
    game = hive_native.Game()

    assert game.top(TilePointer(4, 4)) is None

    with pytest.raises(hive_native.IllegalMoveError):
        game.apply(Move.move(TilePointer(5, 5), ORIGIN, PieceKind.Queen))

    assert issubclass(hive_native.HiveError, RuntimeError)
    assert isinstance(hive_native.IllegalMoveError("x"), hive_native.HiveError)


def test_move_records() -> None:
    placement = Move.place(ORIGIN, PieceKind.Queen)
    assert placement == (PLACE, 0, 0, 0, 0, QUEEN)
    assert placement.is_placement
    assert placement.to_tile == ORIGIN
    assert placement.kind is PieceKind.Queen

    movement = Move.move(ORIGIN, TilePointer(1, 0), PieceKind.Ant)
    assert movement == (MOVE, 0, 0, 1, 0, 4)
    assert not movement.is_placement
    assert movement.from_tile == ORIGIN
    assert movement.to_tile == TilePointer(1, 0)
    assert movement.kind is PieceKind.Ant


def test_board_queries() -> None:
    game = hive_native.Game()
    assert game.submit(Move.place(ORIGIN, PieceKind.Queen))

    assert [tile for tile, _ in game.stacks()] == [ORIGIN]
    assert set(game.clickable_tiles()) == {ORIGIN, *game.placement_targets()}
    assert game.top(ORIGIN) == WHITE_QUEEN
    assert game.top(TilePointer(1, 0)) is None
    assert game.remaining(Player.White) == {
        PieceKind.Queen: 0,
        PieceKind.Spider: 2,
        PieceKind.Beetle: 2,
        PieceKind.Grasshopper: 3,
        PieceKind.Ant: 3,
    }
    assert game.can_place(PieceKind.Ant)
    assert game.can_place(PieceKind.Queen)


def test_clickable_and_movable_tiles() -> None:
    game = hive_native.Game()
    assert game.clickable_tiles() == [ORIGIN]
    assert game.movable_tiles() == []

    assert game.submit(Move.place(ORIGIN, PieceKind.Queen))
    assert TilePointer(1, 0) in game.clickable_tiles()
    assert game.movable_tiles() == []

    assert game.submit(Move.place(TilePointer(1, 0), PieceKind.Queen))
    assert game.movable_tiles() == [ORIGIN]


def test_moves_from_returns_moves() -> None:
    game = hive_native.Game()
    assert game.submit(Move.place(ORIGIN, PieceKind.Queen))
    assert game.submit(Move.place(TilePointer(1, 0), PieceKind.Queen))

    moves = game.moves_from(ORIGIN)
    assert moves
    assert all(isinstance(move, Move) for move in moves)
    assert all(not move.is_placement for move in moves)
    assert game.submit(moves[0])
    assert game.current_player is Player.Black


def test_enum_parity() -> None:
    assert [kind.value for kind in PieceKind] == list(range(5))
    assert Player.Black.value == BLACK
    assert Player.White.value == WHITE
    assert [result.value for result in GameResult] == list(range(3))


def test_clone_is_independent() -> None:
    game = hive_native.Game()
    game.apply(Move.place(ORIGIN, PieceKind.Queen))

    copy = game.clone()
    assert copy.submit(Move.place(TilePointer(1, 0), PieceKind.Ant))

    assert game.current_player is Player.Black
    assert game.top(TilePointer(1, 0)) is None
    assert copy.top(TilePointer(1, 0)) is not None


def test_lifecycle_bindings() -> None:
    """``reset`` returns to the opening state and ``set_result`` overrides it."""
    game = hive_native.Game()
    game.apply(Move.place(ORIGIN, PieceKind.Queen))
    game.set_result(GameResult.BLACK_WINS)

    game.reset()
    assert game.result is GameResult.ONGOING
    assert game.current_player is Player.White
    assert game.stacks() == []
    assert game.placement_targets() == [ORIGIN]

    game.set_result(GameResult.WHITE_WINS)
    assert game.result is GameResult.WHITE_WINS
    with pytest.raises(ValueError):
        game.set_result(cast(GameResult, 7))


def test_from_snapshot_restores_board_and_supply() -> None:
    stacks = [
        (
            ORIGIN,
            [
                Piece(PieceKind.Queen, Player.White),
                Piece(PieceKind.Beetle, Player.Black),
            ],
        )
    ]

    game = hive_native.Game.from_snapshot(
        stacks,
        Player.White,
        GameResult.ONGOING,
        3,
        2,
    )

    assert game.stacks() == stacks
    assert game.current_player is Player.White
    assert game.result is GameResult.ONGOING
    assert game.top(ORIGIN) == Piece(PieceKind.Beetle, Player.Black)
    assert game.remaining(Player.White)[PieceKind.Queen] == 0
    assert not game.can_place(PieceKind.Queen)


def test_from_snapshot_restores_turn_limit_and_result() -> None:
    turn_limited = hive_native.Game.from_snapshot(
        [],
        Player.White,
        GameResult.ONGOING,
        3,
        2,
    )

    assert turn_limited.can_place(PieceKind.Queen)
    assert not turn_limited.can_place(PieceKind.Ant)

    finished = hive_native.Game.from_snapshot(
        [],
        Player.Black,
        GameResult.WHITE_WINS,
        0,
        0,
    )

    assert finished.result is GameResult.WHITE_WINS
    assert finished.current_player is Player.Black
