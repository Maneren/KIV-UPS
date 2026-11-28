"""
Screen-space vectors, rectangles, and hex geometry.

Pure math only, so this module can be tested on headless machines.  Points,
offsets, and sizes are all :class:`Vec2`; the drawing layer converts them to
raylib types at the boundary.
"""

from __future__ import annotations

import math
from typing import NamedTuple

from hive_client.domain.geometry import TilePointer

__all__ = [
    "HEX_FACTOR",
    "PIXEL_ORIGIN",
    "Rect",
    "Vec2",
    "contains",
    "hex_to_pixel",
    "pixel_to_tile",
    "snap_to_pixel",
]


class Vec2(NamedTuple):
    """A point, offset, or size in screen pixels."""

    x: float
    y: float


class Rect(NamedTuple):
    """Axis-aligned rectangle given by its top-left corner and size."""

    pos: Vec2
    size: Vec2

    @property
    def center(self) -> Vec2:
        """Return the centre point."""
        return Vec2(self.pos.x + self.size.x / 2, self.pos.y + self.size.y / 2)

    @property
    def right(self) -> float:
        """Return the x coordinate of the right edge."""
        return self.pos.x + self.size.x

    @property
    def bottom(self) -> float:
        """Return the y coordinate of the bottom edge."""
        return self.pos.y + self.size.y


HEX_FACTOR = Vec2(1.5, math.sqrt(3.0))
PIXEL_ORIGIN = Vec2(0.0, 0.0)


def contains(rect: Rect, point: Vec2) -> bool:
    """Return whether ``point`` is inside ``rect`` (right/bottom edges excluded)."""
    return rect.pos.x <= point.x < rect.right and rect.pos.y <= point.y < rect.bottom


def hex_to_pixel(tile: TilePointer, center: Vec2, size: float) -> Vec2:
    """Convert axial ``(p, q)`` coordinates to a screen point."""
    x = HEX_FACTOR.x * tile.p
    y = HEX_FACTOR.y * (tile.q + tile.p / 2.0)
    return Vec2(center.x + x * size, center.y + y * size)


def pixel_to_tile(point: Vec2, center: Vec2, size: float) -> TilePointer:
    """
    Return the hex tile containing a screen point.

    Uses cube-coordinate rounding (the standard approach for hex grids) so
    boundaries are consistent and never snap to the wrong tile.
    """
    dx = point.x - center.x
    dy = point.y - center.y

    p = dx / (HEX_FACTOR.x * size)
    q = dy / (HEX_FACTOR.y * size) - p / 2.0

    # Axial (p, q) -> cube (x, y, z) with y = -x - z.
    x, z = p, q
    y = -x - z

    rx = round(x)
    ry = round(y)
    rz = round(z)

    x_diff = abs(rx - x)
    y_diff = abs(ry - y)
    z_diff = abs(rz - z)

    if x_diff > y_diff and x_diff > z_diff:
        rx = -ry - rz
    elif y_diff > z_diff:
        ry = -rx - rz
    else:
        rz = -rx - ry

    return TilePointer(rx, rz)


def snap_to_pixel(point: Vec2, center: Vec2, size: float) -> Vec2:
    """Snap a screen point to the centre of its nearest hex tile."""
    return hex_to_pixel(pixel_to_tile(point, center, size), center, size)
