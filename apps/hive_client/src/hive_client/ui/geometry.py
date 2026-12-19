"""Screen-space vectors, rectangles, and hex geometry."""

from __future__ import annotations

import math
from typing import NamedTuple

from pyray import Rectangle, Vector2, check_collision_point_rec

from hive_client.domain.geometry import TilePointer

Scalar = int | float


class Vec2(NamedTuple):
    """A point, offset, or size in screen pixels."""

    x: float
    y: float

    def __add__(self, other: object) -> Vec2:
        """Add ``other`` component-wise."""
        if not isinstance(other, Vec2):
            return NotImplemented
        return Vec2(self.x + other.x, self.y + other.y)

    def __sub__(self, other: Vec2) -> Vec2:
        """Subtract ``other`` component-wise."""
        return Vec2(self.x - other.x, self.y - other.y)

    def __mul__(self, other: object) -> Vec2:
        """Scale by a scalar, or multiply component-wise by a vector."""
        if isinstance(other, Vec2):
            return Vec2(self.x * other.x, self.y * other.y)
        if isinstance(other, Scalar):
            return Vec2(self.x * other, self.y * other)
        return NotImplemented

    def __truediv__(self, other: Vec2 | Scalar) -> Vec2:
        """Divide by a scalar, or divide component-wise by a vector."""
        if isinstance(other, Vec2):
            return Vec2(self.x / other.x, self.y / other.y)
        return Vec2(self.x / other, self.y / other)

    def to_raylib(self) -> Vector2:
        """Convert to a raylib Vector2."""
        return Vector2(self.x, self.y)


class Rect(NamedTuple):
    """Axis-aligned rectangle given by its top-left corner and size."""

    pos: Vec2
    size: Vec2

    @property
    def center(self) -> Vec2:
        """Return the centre point."""
        return self.pos + self.size / 2

    @property
    def right(self) -> float:
        """Return the x coordinate of the right edge."""
        return self.pos.x + self.size.x

    @property
    def bottom(self) -> float:
        """Return the y coordinate of the bottom edge."""
        return self.pos.y + self.size.y

    def to_raylib(self) -> Rectangle:
        """Convert to a raylib Rectangle."""
        return Rectangle(*self.pos, *self.size)


HEX_FACTOR = Vec2(1.5, math.sqrt(3.0))
PIXEL_ORIGIN = Vec2(0.0, 0.0)


def contains(rect: Rect, point: Vec2) -> bool:
    """Return whether ``point`` is inside ``rect`` (right/bottom edges excluded)."""
    return check_collision_point_rec(point.to_raylib(), rect.to_raylib())


def hex_to_pixel(tile: TilePointer, center: Vec2, size: float) -> Vec2:
    """Convert axial ``(p, q)`` coordinates to a screen point."""
    offset = Vec2(HEX_FACTOR.x * tile.p, HEX_FACTOR.y * (tile.q + tile.p / 2.0))
    return center + offset * size


def pixel_to_tile(point: Vec2, center: Vec2, size: float) -> TilePointer:
    """Return the hex tile containing a screen point."""
    diff = (point - center) / size / HEX_FACTOR

    p = diff.x
    q = diff.y - p / 2.0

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
