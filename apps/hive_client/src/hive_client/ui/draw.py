"""Shape and piece drawing primitives for the raylib UI."""

from __future__ import annotations

from pyray import (
    Color,
    GuiControl,
    GuiDefaultProperty,
    GuiListViewProperty,
    draw_line_ex,
    draw_poly,
    draw_poly_lines_ex,
    draw_rectangle,
    draw_rectangle_lines_ex,
    gui_set_style,
)

from hive_client.domain.geometry import TilePointer
from hive_client.domain.pieces import Piece
from hive_client.ui.geometry import Rect, Vec2, hex_to_pixel
from hive_client.ui.layout import BOARD_HEX_SIZE, LOBBY_ROW_HEIGHT
from hive_client.ui.text import CENTER, draw_text_at
from hive_client.ui.theme import (
    LOBBY_BORDER_COLOR,
    LOBBY_BORDER_THICKNESS,
    LOBBY_DIM_COLOR,
    LOBBY_PANEL_COLOR,
    LOBBY_ROW_FONT_SIZE,
    OUTLINE_THICKNESS,
    OUTLINE_THICKNESS_SPECIAL,
    TILE_OUTLINE_COLOR,
    glyph_color,
    kind_color,
    piece_letter,
)

__all__ = [
    "configure_gui_style",
    "draw_line",
    "draw_modal_panel",
    "draw_piece_tile",
    "fill_hex",
    "fill_rect",
    "outline_tile",
    "stroke_hex",
    "stroke_rect",
]

HEX_SIDES = 6


def configure_gui_style() -> None:
    """Configure raygui's default text size and compact list rows."""
    gui_set_style(GuiControl.DEFAULT, GuiDefaultProperty.TEXT_SIZE, LOBBY_ROW_FONT_SIZE)
    gui_set_style(
        GuiControl.LISTVIEW,
        GuiListViewProperty.LIST_ITEMS_HEIGHT,
        int(LOBBY_ROW_HEIGHT),
    )
    gui_set_style(GuiControl.LISTVIEW, GuiListViewProperty.LIST_ITEMS_SPACING, 0)


def draw_modal_panel(screen: Vec2, panel: Rect) -> None:
    """Dim the game and draw ``panel`` as a modal overlay."""
    fill_rect(Rect(Vec2(0.0, 0.0), screen), LOBBY_DIM_COLOR)
    fill_rect(panel, LOBBY_PANEL_COLOR)
    stroke_rect(panel, LOBBY_BORDER_COLOR, LOBBY_BORDER_THICKNESS)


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
        rect.to_raylib(),
        thickness,
        color,
    )


def draw_line(start: Vec2, end: Vec2, thickness: float, color: Color) -> None:
    """Draw a straight line segment."""
    draw_line_ex(start.to_raylib(), end.to_raylib(), thickness, color)


def fill_hex(center: Vec2, size: float, color: Color) -> None:
    """Fill a hexagon of circumradius ``size``."""
    draw_poly(center.to_raylib(), HEX_SIDES, size, 0.0, color)


def stroke_hex(center: Vec2, size: float, color: Color, thickness: float) -> None:
    """Outline a hexagon of circumradius ``size``."""
    draw_poly_lines_ex(
        center.to_raylib(),
        HEX_SIDES,
        size,
        0.0,
        thickness,
        color,
    )


def outline_tile(tile: TilePointer, board_center: Vec2, color: Color) -> None:
    """Outline a board tile with the special highlight thickness."""
    stroke_hex(
        hex_to_pixel(tile, board_center, BOARD_HEX_SIZE),
        BOARD_HEX_SIZE,
        color,
        OUTLINE_THICKNESS_SPECIAL,
    )


def draw_piece_tile(center: Vec2, piece: Piece, size: float, font_size: int) -> None:
    """
    Draw one hexagonal piece tile: fill, centred letter, and outline.

    Shared by the board stacks, the palette, and the drag preview so all three
    render pieces identically.
    """
    fill_hex(center, size, kind_color(piece))
    draw_text_at(
        piece_letter(piece),
        center,
        font_size,
        glyph_color(piece.owner),
        anchor=CENTER,
    )
    stroke_hex(center, size, TILE_OUTLINE_COLOR, OUTLINE_THICKNESS)
