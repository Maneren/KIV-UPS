"""Tests for the pure pixel/hex conversion helpers (no raylib required)."""

import pytest
from hive_client.domain.geometry import TilePointer
from hive_client.ui.geometry import (
    Rect,
    Vec2,
    contains,
    hex_to_pixel,
    pixel_to_tile,
    snap_to_pixel,
)
from hive_client.ui.layout import BOARD_HEX_SIZE

CENTER = Vec2(400.0, 300.0)


def test_pixel_roundtrip_for_hex_centres() -> None:
    """Converting a tile to pixels and back returns the same tile."""
    for tile in (
        TilePointer(0, 0),
        TilePointer(1, 0),
        TilePointer(-2, 3),
        TilePointer(4, -2),
    ):
        pixel = hex_to_pixel(tile, CENTER, BOARD_HEX_SIZE)
        assert pixel_to_tile(pixel, CENTER, BOARD_HEX_SIZE) == tile


def test_snap_to_pixel_is_idempotent_at_centres() -> None:
    """Snapping an exact centre does not move it."""
    pixel = hex_to_pixel(TilePointer(3, -1), CENTER, BOARD_HEX_SIZE)

    snapped = snap_to_pixel(pixel, CENTER, BOARD_HEX_SIZE)

    assert snapped == pixel


def test_snap_chooses_nearest_hex() -> None:
    """A point close to a centre still belongs to that hex."""
    tile = TilePointer(2, 1)
    exact = hex_to_pixel(tile, CENTER, BOARD_HEX_SIZE)

    slightly_off = Vec2(exact.x + 2.0, exact.y - 2.0)

    assert pixel_to_tile(slightly_off, CENTER, BOARD_HEX_SIZE) == tile


def test_rect_contains_excludes_right_and_bottom_edges() -> None:
    """Points on the left/top edges are inside; right/bottom edges are not."""
    rect = Rect(Vec2(10.0, 20.0), Vec2(30.0, 40.0))

    assert contains(rect, Vec2(10.0, 20.0))
    assert not contains(rect, Vec2(40.0, 30.0))
    assert not contains(rect, Vec2(20.0, 60.0))


def test_vec2_add_and_sub_accept_vectors_and_pairs() -> None:
    """``+`` and ``-`` work with a Vec2 or a 2-tuple, on either side."""
    v = Vec2(1.0, 2.0)

    assert v + Vec2(3.0, 4.0) == Vec2(4.0, 6.0)
    assert v + (3.0, 4.0) == Vec2(4.0, 6.0)
    assert (3.0, 4.0) + v == Vec2(4.0, 6.0)
    assert v - (1.0, 1.0) == Vec2(0.0, 1.0)
    assert (5.0, 5.0) - v == Vec2(4.0, 3.0)


def test_vec2_scalar_and_componentwise_products() -> None:
    """``*`` scales by a number or multiplies component-wise by a pair."""
    v = Vec2(1.0, 2.0)

    assert v * 2 == Vec2(2.0, 4.0)
    assert 2 * v == Vec2(2.0, 4.0)
    assert v * (3.0, 4.0) == Vec2(3.0, 8.0)
    assert (3.0, 4.0) * v == Vec2(3.0, 8.0)


def test_vec2_division_and_unary_operators() -> None:
    """``/`` divides by a number or a pair; unary ``-`` and ``+`` apply to both parts."""
    v = Vec2(1.0, 2.0)

    assert v / 2 == Vec2(0.5, 1.0)
    assert v / (2.0, 4.0) == Vec2(0.5, 0.5)
    assert -v == Vec2(-1.0, -2.0)
    assert +v == v


NON_PAIRS: list[object] = ["ab", [1.0, 2.0], (1.0,), (1.0, 2.0, 3.0), (1.0, "a")]


@pytest.mark.parametrize("other", [1, 1.5, *NON_PAIRS])
def test_vec2_add_and_sub_reject_scalars_and_non_pairs(other: object) -> None:
    """``+`` and ``-`` only accept a Vec2 or a 2-number tuple."""
    v = Vec2(1.0, 2.0)

    with pytest.raises(TypeError):
        _ = v + other  # type: ignore[operator]
    with pytest.raises(TypeError):
        _ = v - other  # type: ignore[operator]


@pytest.mark.parametrize("other", NON_PAIRS)
def test_vec2_mul_and_div_reject_non_pairs(other: object) -> None:
    """``*`` and ``/`` accept a scalar or a pair, and nothing else."""
    v = Vec2(1.0, 2.0)

    with pytest.raises(TypeError):
        _ = v * other  # type: ignore[operator]
    with pytest.raises(TypeError):
        _ = v / other  # type: ignore[operator]


def test_vec2_division_by_zero_raises() -> None:
    """Division by zero is not silently turned into infinity."""
    with pytest.raises(ZeroDivisionError):
        _ = Vec2(1.0, 2.0) / 0
