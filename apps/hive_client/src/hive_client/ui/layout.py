"""Pixel dimensions and positions for the Hive window (no drawing code)."""

from __future__ import annotations

from hive_client.domain.pieces import PIECE_KINDS, PieceKind
from hive_client.ui.geometry import Rect, Vec2

__all__ = [
    "BOARD_HEX_SIZE",
    "BOARD_STACK_SHRINK",
    "DRAG_HEX_SCALE",
    "END_BUTTON_GAP",
    "END_BUTTON_HEIGHT",
    "END_BUTTON_WIDTH",
    "END_HINT_HEIGHT",
    "END_PADDING",
    "END_PANEL_WIDTH",
    "END_TEXT_HEIGHT",
    "END_TITLE_HEIGHT",
    "FORFEIT_BUTTON_HEIGHT",
    "FORFEIT_BUTTON_MARGIN",
    "FORFEIT_BUTTON_WIDTH",
    "FORFEIT_PANEL_WIDTH",
    "HEADER_HINT_Y",
    "HEADER_STATUS_Y",
    "HEADER_TURN_Y",
    "LOBBY_BUTTON_GAP",
    "LOBBY_BUTTON_WIDTH",
    "LOBBY_EMPTY_HINT_Y",
    "LOBBY_FIELD_GAP",
    "LOBBY_FIELD_HEIGHT",
    "LOBBY_HELP_HEIGHT",
    "LOBBY_LABEL_WIDTH",
    "LOBBY_MAX_VISIBLE_ROWS",
    "LOBBY_NOTICE_OFFSET_Y",
    "LOBBY_PADDING",
    "LOBBY_PANEL_MAX_WIDTH",
    "LOBBY_ROW_HEIGHT",
    "LOBBY_TEXT_INSET",
    "LOBBY_TITLE_HEIGHT",
    "PALETTE_BOUNDS",
    "PALETTE_COUNT_GAP",
    "PALETTE_HEX_SIZE",
    "PALETTE_ORIGIN",
    "PALETTE_PIECES",
    "PALETTE_ROW_HEIGHT",
    "PALETTE_TILE",
    "TUTORIAL_LINE_SPACING",
    "TUTORIAL_PANEL_TOP",
    "TUTORIAL_PANEL_WIDTH",
    "TUTORIAL_TEXT_OFFSET",
    "WINDOW_SIZE",
    "button_rect",
    "centered_rect",
    "paired_buttons",
    "tutorial_panel_rect",
]

# Window
WINDOW_SIZE = Vec2(800.0, 600.0)

# Board
BOARD_HEX_SIZE = 40.0
BOARD_STACK_SHRINK = 0.85
DRAG_HEX_SCALE = 0.9

# Header label y positions (top-aligned)
HEADER_TURN_Y = 10.0
HEADER_HINT_Y = 40.0
HEADER_STATUS_Y = 70.0

# Piece palette on the left edge
PALETTE_ORIGIN = Vec2(20.0, 130.0)
PALETTE_TILE = 48.0
PALETTE_HEX_SIZE = PALETTE_TILE / 2
PALETTE_ROW_HEIGHT = 56.0
PALETTE_COUNT_GAP = 6.0

# Tutorial panel on the right edge
TUTORIAL_PANEL_WIDTH = 400.0
TUTORIAL_PANEL_TOP = 0.0
# First tutorial line offset from the panel top-left.
TUTORIAL_TEXT_OFFSET = Vec2(16.0, 100.0)
TUTORIAL_LINE_SPACING = 4

# Lobby picker overlay
LOBBY_PANEL_MAX_WIDTH = 520.0
LOBBY_PADDING = 24.0
LOBBY_TITLE_HEIGHT = 44.0
LOBBY_ROW_HEIGHT = 34.0
LOBBY_FIELD_HEIGHT = 38.0
LOBBY_HELP_HEIGHT = 30.0
LOBBY_MAX_VISIBLE_ROWS = 8
LOBBY_FIELD_GAP = 12.0
LOBBY_NOTICE_OFFSET_Y = 8.0
LOBBY_TEXT_INSET = 10.0
LOBBY_LABEL_WIDTH = 108.0
LOBBY_BUTTON_WIDTH = 92.0
LOBBY_BUTTON_GAP = 8.0
LOBBY_EMPTY_HINT_Y = LOBBY_ROW_HEIGHT / 3

# In-game forfeit control and its confirmation panel
FORFEIT_BUTTON_WIDTH = 120.0
FORFEIT_BUTTON_HEIGHT = 36.0
FORFEIT_BUTTON_MARGIN = 16.0
FORFEIT_PANEL_WIDTH = 380.0

# End-of-game prompt overlay
END_PANEL_WIDTH = 460.0
END_PADDING = 24.0
END_TITLE_HEIGHT = 44.0
END_TEXT_HEIGHT = 32.0
END_BUTTON_HEIGHT = 40.0
END_BUTTON_WIDTH = 140.0
END_BUTTON_GAP = 16.0
END_HINT_HEIGHT = 24.0


def tutorial_panel_rect(screen: Vec2) -> Rect:
    """Return the tutorial panel, docked to the right edge of ``screen``."""
    return Rect(
        Vec2(screen.x - TUTORIAL_PANEL_WIDTH, TUTORIAL_PANEL_TOP),
        Vec2(TUTORIAL_PANEL_WIDTH, screen.y - TUTORIAL_PANEL_TOP),
    )


def centered_rect(screen: Vec2, size: Vec2) -> Rect:
    """Center a rectangle of ``size`` on ``screen``."""
    return Rect((screen - size) / 2.0, size)


def button_rect(center_x: float, top: float, width: float) -> Rect:
    """Return a prompt button of ``width`` anchored at ``center_x`` and ``top``."""
    return Rect(
        Vec2(center_x - width / 2.0, top),
        Vec2(width, END_BUTTON_HEIGHT),
    )


def paired_buttons(center_x: float, top: float) -> tuple[Rect, Rect]:
    """Return two END_BUTTON_WIDTH buttons centered around ``center_x``."""
    offset = END_BUTTON_WIDTH / 2.0 + END_BUTTON_GAP / 2.0
    return (
        button_rect(center_x - offset, top, END_BUTTON_WIDTH),
        button_rect(center_x + offset, top, END_BUTTON_WIDTH),
    )


PALETTE_BOUNDS = Rect(
    PALETTE_ORIGIN,
    Vec2(PALETTE_TILE, PALETTE_ROW_HEIGHT * len(PIECE_KINDS)),
)


def _palette_slot(index: int) -> Rect:
    return Rect(
        PALETTE_ORIGIN + Vec2(0.0, index * PALETTE_ROW_HEIGHT),
        Vec2(PALETTE_TILE, PALETTE_TILE),
    )


PALETTE_PIECES: tuple[tuple[PieceKind, Rect], ...] = tuple(
    (kind, _palette_slot(index)) for index, kind in enumerate(PIECE_KINDS)
)
