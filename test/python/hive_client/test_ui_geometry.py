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


def test_vec2_add_and_sub() -> None:
    """``+`` and ``-`` work component-wise on vectors."""
    v = Vec2(1.0, 2.0)

    assert v + Vec2(3.0, 4.0) == Vec2(4.0, 6.0)
    assert v - Vec2(1.0, 1.0) == Vec2(0.0, 1.0)


def test_vec2_scalar_and_componentwise_products() -> None:
    """``*`` scales by a number or multiplies component-wise by a vector."""
    v = Vec2(1.0, 2.0)

    assert v * 2 == Vec2(2.0, 4.0)
    assert v * Vec2(3.0, 4.0) == Vec2(3.0, 8.0)


def test_vec2_division() -> None:
    """``/`` divides by a number or component-wise by a vector."""
    v = Vec2(1.0, 2.0)

    assert v / 2 == Vec2(0.5, 1.0)
    assert v / Vec2(2.0, 8.0) == Vec2(0.5, 0.25)


def test_vec2_division_by_zero_raises() -> None:
    """Division by zero is not silently turned into infinity."""
    with pytest.raises(ZeroDivisionError):
        _ = Vec2(1.0, 2.0) / 0
