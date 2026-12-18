"""Tests for Hive value objects."""

from hive_client.domain import TilePointer
from hive_client.domain.moves import Move
from hive_client.domain.pieces import PieceKind
from hypothesis import given, settings
from hypothesis import strategies as st


def test_tile_pointer_str() -> None:
    ptr = TilePointer(3, -1)
    assert str(ptr) == "(3, -1)"


@st.composite
def tile_pointer(draw: st.DrawFn) -> TilePointer:
    return TilePointer(draw(st.integers(-5, 5)), draw(st.integers(-5, 5)))


def test_move_str_is_readable() -> None:
    placement = Move.place(TilePointer(0, 0), PieceKind.Queen)
    movement = Move.move(TilePointer(0, 0), TilePointer(1, -1), PieceKind.Ant)

    assert str(placement) == "place Queen at (0, 0)"
    assert str(movement) == "move Ant (0, 0) -> (1, -1)"


def test_piece_kind_repr_uses_name() -> None:
    assert repr(PieceKind.Queen) == "PieceKind.Queen"


@given(tile_pointer())
@settings(max_examples=200)
def test_prop_tile_pointer_hash_consistent(ptr: TilePointer) -> None:
    """Equal TilePointers have equal hashes."""
    other = TilePointer(ptr.p, ptr.q)
    assert hash(ptr) == hash(other)
    assert ptr == other
