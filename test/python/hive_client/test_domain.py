"""Tests for Hive value objects."""

from hive_client.domain import TilePointer
from hypothesis import given, settings
from hypothesis import strategies as st


def test_tile_pointer_str() -> None:
    ptr = TilePointer(3, -1)
    assert str(ptr) == "(3, -1)"


def test_tile_pointer_hash() -> None:
    assert hash(TilePointer(1, 2)) == hash(TilePointer(1, 2))


@st.composite
def tile_pointer(draw: st.DrawFn) -> TilePointer:
    return TilePointer(draw(st.integers(-5, 5)), draw(st.integers(-5, 5)))


@given(tile_pointer())
@settings(max_examples=200)
def test_prop_tile_pointer_hash_consistent(ptr: TilePointer) -> None:
    """Equal TilePointers have equal hashes."""
    other = TilePointer(ptr.p, ptr.q)
    assert hash(ptr) == hash(other)
    assert ptr == other
