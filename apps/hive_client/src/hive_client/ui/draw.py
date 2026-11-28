"""Shape and piece drawing primitives for the raylib UI."""

from __future__ import annotations

from typing import NamedTuple

from pyray import (
    Color,
    Rectangle,
    Vector2,
    draw_line_ex,
    draw_poly,
    draw_poly_lines_ex,
    draw_rectangle,
    draw_rectangle_lines_ex,
)

from hive_client.domain.geometry import TilePointer
from hive_client.domain.pieces import Piece
from hive_client.ui.geometry import Rect, Vec2, hex_to_pixel
from hive_client.ui.layout import BOARD_HEX_SIZE
from hive_client.ui.text import CENTER, draw_text_at
from hive_client.ui.theme import (
    OUTLINE_THICKNESS,
    OUTLINE_THICKNESS_SPECIAL,
    TILE_OUTLINE_COLOR,
    piece_color,
)

__all__ = [
    "Glyph",
    "draw_line",
    "draw_piece_tile",
    "fill_hex",
    "fill_rect",
    "outline_tile",
    "stroke_hex",
    "stroke_rect",
    "to_raylib",
]

HEX_SIDES = 6


class Glyph(NamedTuple):
    """Letter drawn centred on a piece tile."""

    text: str
    font_size: int
    color: Color


def to_raylib(point: Vec2) -> Vector2:
    """Convert a :class:`Vec2` to a raylib vector."""
    return Vector2(point.x, point.y)


def fill_rect(rect: Rect, color: Color) -> None:
    """Fill ``rect``, truncating to whole pixels."""
    draw_rectangle(
        int(rect.pos.x),
        int(rect.pos.y),
        int(rect.size.x),
        int(rect.size.y),
        color,
    )


def stroke_rect(rect: Rect, color: Color, thickness: float) -> None:
    """Outline ``rect`` with a stroke of ``thickness``."""
    draw_rectangle_lines_ex(
        Rectangle(rect.pos.x, rect.pos.y, rect.size.x, rect.size.y),
        thickness,
        color,
    )


def draw_line(start: Vec2, end: Vec2, thickness: float, color: Color) -> None:
    """Draw a straight line segment."""
    draw_line_ex(to_raylib(start), to_raylib(end), thickness, color)


def fill_hex(center: Vec2, size: float, color: Color) -> None:
    """Fill a hexagon of circumradius ``size``."""
    draw_poly(to_raylib(center), HEX_SIDES, size, 0.0, color)


def stroke_hex(center: Vec2, size: float, color: Color, thickness: float) -> None:
    """Outline a hexagon of circumradius ``size``."""
    draw_poly_lines_ex(to_raylib(center), HEX_SIDES, size, 0.0, thickness, color)


def outline_tile(tile: TilePointer, board_center: Vec2, color: Color) -> None:
    """Outline a board tile with the special highlight thickness."""
    stroke_hex(
        hex_to_pixel(tile, board_center, BOARD_HEX_SIZE),
        BOARD_HEX_SIZE,
        color,
        OUTLINE_THICKNESS_SPECIAL,
    )


def draw_piece_tile(center: Vec2, piece: Piece, size: float, glyph: Glyph) -> None:
    """
    Draw one hexagonal piece tile: fill, centred letter, and outline.

    Shared by the board stacks, the palette, and the drag preview so all three
    render pieces identically.
    """
    fill_hex(center, size, piece_color(piece))
    draw_text_at(
        glyph.text,
        center,
        glyph.font_size,
        glyph.color,
        anchor=CENTER,
    )
    stroke_hex(center, size, TILE_OUTLINE_COLOR, OUTLINE_THICKNESS)
