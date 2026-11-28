"""raylib rendering for :class:`~hive_client.app.view.GameView`."""

from __future__ import annotations

import math
from collections.abc import Callable
from dataclasses import dataclass

from pyray import begin_drawing, clear_background, end_drawing

from hive_client.app.view import GameView
from hive_client.domain.pieces import Piece, PieceKind
from hive_client.ui.draw import (
    Glyph,
    draw_line,
    draw_piece_tile,
    fill_rect,
    outline_tile,
    stroke_hex,
)
from hive_client.ui.geometry import Rect, Vec2, hex_to_pixel, snap_to_pixel
from hive_client.ui.layout import (
    BOARD_HEX_SIZE,
    BOARD_STACK_SHRINK,
    DRAG_HEX_SCALE,
    HEADER_HINT_Y,
    HEADER_STATUS_Y,
    HEADER_TURN_Y,
    PALETTE_COUNT_GAP,
    PALETTE_HEX_SIZE,
    PALETTE_PIECES,
    TUTORIAL_LINE_SPACING,
    TUTORIAL_TEXT_OFFSET,
    tutorial_panel_rect,
)
from hive_client.ui.text import CENTER_LEFT, TOP_CENTER, draw_text_at, wrap_text
from hive_client.ui.theme import (
    BOARD_GLYPH_FONT_SIZE,
    CANVAS_BACKGROUND,
    DIVIDER_COLOR,
    DIVIDER_THICKNESS,
    DRAG_GLYPH_FONT_SIZE,
    DRAG_ORIGIN_COLOR,
    HOVER_HINT_COLOR,
    LABEL_TEXT_COLOR,
    MOVE_TARGET_COLOR,
    OUTLINE_THICKNESS_SPECIAL,
    PALETTE_DRAG_COLOR,
    PALETTE_GLYPH_FONT_SIZE,
    PANEL_BACKGROUND,
    TEXT_FONT_SIZE,
    TUTORIAL_FONT_SIZE,
    TUTORIAL_LINES,
    WHITE_PIECE_TEXT_COLOR,
    glyph_color,
    kind_letter,
    piece_letter,
)

__all__ = ["RenderContext", "draw_frame"]


@dataclass(frozen=True)
class RenderContext:
    """Everything a frame needs; keeps the renderer free of global state."""

    view: GameView
    size: Vec2
    board_center: Vec2
    mouse: Vec2
    tutorial_visible: bool
    status: str | None = None
    overlay: Callable[[Vec2], None] | None = None


def draw_frame(context: RenderContext) -> None:
    """Draw one complete frame."""
    view = context.view
    begin_drawing()
    clear_background(CANVAS_BACKGROUND)

    if context.tutorial_visible:
        _draw_tutorial(tutorial_panel_rect(context.size))
    _draw_header(view, context.status, context.board_center.x)
    _draw_tiles(view, context.board_center)
    _draw_palette(view)
    _draw_drag(view, context.board_center, context.mouse)

    if context.overlay is not None:
        context.overlay(context.size)

    end_drawing()


def _draw_tutorial(panel: Rect) -> None:
    fill_rect(panel, PANEL_BACKGROUND)
    draw_line(
        panel.pos,
        Vec2(panel.pos.x, panel.bottom),
        DIVIDER_THICKNESS,
        DIVIDER_COLOR,
    )

    wrap_width = panel.size.x - 2 * TUTORIAL_TEXT_OFFSET.x
    line_height = TUTORIAL_FONT_SIZE + TUTORIAL_LINE_SPACING
    text_x = panel.pos.x + TUTORIAL_TEXT_OFFSET.x

    y = panel.pos.y + TUTORIAL_TEXT_OFFSET.y
    for line in TUTORIAL_LINES:
        for wrapped in wrap_text(line, wrap_width, TUTORIAL_FONT_SIZE):
            if wrapped:
                draw_text_at(
                    wrapped,
                    Vec2(text_x, y),
                    TUTORIAL_FONT_SIZE,
                    LABEL_TEXT_COLOR,
                )
            y += line_height


def _draw_header(view: GameView, status: str | None, center_x: float) -> None:
    _draw_header_line(
        f"{view.current_player.name}'s turn",
        Vec2(center_x, HEADER_TURN_Y),
    )
    if view.hint is not None:
        _draw_header_line(view.hint, Vec2(center_x, HEADER_HINT_Y))
    if status is not None:
        _draw_header_line(status, Vec2(center_x, HEADER_STATUS_Y))


def _draw_header_line(text: str, pos: Vec2) -> None:
    draw_text_at(text, pos, TEXT_FONT_SIZE, LABEL_TEXT_COLOR, anchor=TOP_CENTER)


def _draw_tiles(view: GameView, board_center: Vec2) -> None:
    drag_from = view.drag.from_tile if view.drag is not None else None

    for stack in view.stacks:
        pos = hex_to_pixel(stack.tile, board_center, BOARD_HEX_SIZE)
        # Skip the top piece at the drag origin (it follows the mouse).
        pieces = stack.pieces if stack.tile != drag_from else stack.pieces[:-1]
        for index, piece in enumerate(pieces):
            draw_piece_tile(
                pos,
                piece,
                BOARD_HEX_SIZE * math.pow(BOARD_STACK_SHRINK, index),
                Glyph(
                    piece_letter(piece),
                    BOARD_GLYPH_FONT_SIZE,
                    glyph_color(piece.owner),
                ),
            )

    for ptr in view.hover_targets:
        outline_tile(ptr, board_center, MOVE_TARGET_COLOR)

    if drag_from is not None:
        outline_tile(drag_from, board_center, DRAG_ORIGIN_COLOR)

    if view.hint is not None and view.hovered_tile is not None:
        outline_tile(view.hovered_tile, board_center, HOVER_HINT_COLOR)


def _draw_palette(view: GameView) -> None:
    remaining = view.remaining_map
    for kind, rect in PALETTE_PIECES:
        center = rect.center
        draw_piece_tile(
            center,
            Piece(kind=kind, owner=view.palette_player),
            PALETTE_HEX_SIZE,
            Glyph(
                kind_letter(kind),
                PALETTE_GLYPH_FONT_SIZE,
                glyph_color(view.palette_player),
            ),
        )
        draw_text_at(
            f": {remaining.get(kind, 0)}",
            Vec2(rect.right + PALETTE_COUNT_GAP, center.y),
            TEXT_FONT_SIZE,
            LABEL_TEXT_COLOR,
            anchor=CENTER_LEFT,
        )

        if _is_dragging_from_palette(view, kind):
            stroke_hex(
                center,
                PALETTE_HEX_SIZE,
                PALETTE_DRAG_COLOR,
                OUTLINE_THICKNESS_SPECIAL,
            )


def _is_dragging_from_palette(view: GameView, kind: PieceKind) -> bool:
    return (
        view.drag is not None and view.drag.from_tile is None and view.drag.kind is kind
    )


def _draw_drag(view: GameView, board_center: Vec2, mouse: Vec2) -> None:
    if view.drag is None:
        return

    for ptr in view.drag.targets:
        outline_tile(ptr, board_center, MOVE_TARGET_COLOR)

    draw_piece_tile(
        snap_to_pixel(mouse, board_center, BOARD_HEX_SIZE),
        Piece(kind=view.drag.kind, owner=view.drag.owner),
        BOARD_HEX_SIZE * DRAG_HEX_SCALE,
        Glyph(
            kind_letter(view.drag.kind),
            DRAG_GLYPH_FONT_SIZE,
            WHITE_PIECE_TEXT_COLOR,
        ),
    )
