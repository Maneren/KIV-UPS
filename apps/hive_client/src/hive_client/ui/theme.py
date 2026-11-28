"""Colours, font sizes, stroke widths, key bindings, and piece looks."""

from __future__ import annotations

from pathlib import Path

from pyray import (
    BLACK,
    BLUE,
    DARKGRAY,
    DARKGREEN,
    GOLD,
    GRAY,
    GREEN,
    PURPLE,
    RAYWHITE,
    RED,
    WHITE,
    Color,
    KeyboardKey,
    color_tint,
)

from hive_client.domain.pieces import Piece, PieceKind, Player

# Canvas and panels
CANVAS_BACKGROUND = RAYWHITE
PANEL_BACKGROUND = Color(240, 240, 240, 255)
DIVIDER_COLOR = DARKGRAY

# Board highlights
MOVE_TARGET_COLOR = GREEN
DRAG_ORIGIN_COLOR = BLUE
HOVER_HINT_COLOR = RED
PALETTE_DRAG_COLOR = GREEN
TILE_OUTLINE_COLOR = DARKGRAY

# Piece kind colours; Black pieces are tinted towards BLACK_PIECE_TINT
PIECE_COLORS: dict[PieceKind, Color] = {
    PieceKind.Queen: GOLD,
    PieceKind.Spider: RED,
    PieceKind.Ant: BLUE,
    PieceKind.Beetle: PURPLE,
    PieceKind.Grasshopper: DARKGREEN,
}
BLACK_PIECE_TINT = GRAY

PIECE_LETTERS: dict[PieceKind, str] = {
    PieceKind.Queen: "Q",
    PieceKind.Spider: "S",
    PieceKind.Ant: "A",
    PieceKind.Beetle: "B",
    PieceKind.Grasshopper: "G",
}

# Text colours
LABEL_TEXT_COLOR = DARKGRAY
WHITE_PIECE_TEXT_COLOR = WHITE
BLACK_PIECE_TEXT_COLOR = BLACK

# Lobby picker overlay
LOBBY_DIM_COLOR = Color(20, 20, 28, 190)
LOBBY_PANEL_COLOR = Color(245, 245, 245, 255)
LOBBY_FIELD_COLOR = Color(255, 255, 255, 255)
LOBBY_TEXT_COLOR = Color(30, 30, 35, 255)
LOBBY_MUTED_TEXT_COLOR = Color(105, 105, 115, 255)
LOBBY_SELECTED_COLOR = Color(70, 120, 200, 255)
LOBBY_SELECTED_TEXT_COLOR = Color(255, 255, 255, 255)
LOBBY_BORDER_COLOR = Color(160, 160, 170, 255)
LOBBY_ERROR_COLOR = Color(190, 60, 60, 255)

# Font sizes
TEXT_FONT_SIZE = 24
TUTORIAL_FONT_SIZE = 20
BOARD_GLYPH_FONT_SIZE = TEXT_FONT_SIZE
PALETTE_GLYPH_FONT_SIZE = 24
DRAG_GLYPH_FONT_SIZE = int(TEXT_FONT_SIZE * 0.9)
LOBBY_TITLE_FONT_SIZE = 28
LOBBY_ROW_FONT_SIZE = 20
LOBBY_SMALL_FONT_SIZE = 16

# Stroke widths
OUTLINE_THICKNESS = 2.0
OUTLINE_THICKNESS_SPECIAL = 3.0
DIVIDER_THICKNESS = 2.0
LOBBY_BORDER_THICKNESS = 2.0
LOBBY_FIELD_BORDER_THICKNESS = 1.5

# Key bindings
KEY_TUTORIAL_TOGGLE = KeyboardKey.KEY_H
KEY_LOBBY_UP = KeyboardKey.KEY_UP
KEY_LOBBY_DOWN = KeyboardKey.KEY_DOWN
KEY_LOBBY_CONFIRM = KeyboardKey.KEY_ENTER
KEY_LOBBY_CONFIRM_KEYPAD = KeyboardKey.KEY_KP_ENTER
KEY_LOBBY_BACKSPACE = KeyboardKey.KEY_BACKSPACE
KEY_LOBBY_REFRESH = KeyboardKey.KEY_R

_TUTORIAL_TEXT_PATH = Path(__file__).parent / "assets" / "tutorial.txt"

with _TUTORIAL_TEXT_PATH.open() as f:
    TUTORIAL_LINES: list[str] = f.readlines()


def kind_letter(kind: PieceKind) -> str:
    """Return the uppercase display letter for a piece kind."""
    return PIECE_LETTERS[kind]


def piece_letter(piece: Piece) -> str:
    """Return the display letter, lowercase for Black."""
    letter = kind_letter(piece.kind)
    if piece.owner is Player.Black:
        return letter.lower()
    return letter


def piece_color(piece: Piece) -> Color:
    """Return the piece fill: kind colour, tinted towards grey for Black."""
    base = PIECE_COLORS[piece.kind]
    if piece.owner is Player.Black:
        return color_tint(base, BLACK_PIECE_TINT)
    return base


def glyph_color(owner: Player) -> Color:
    """Return the letter colour that contrasts with a piece owner's fill."""
    if owner is Player.White:
        return WHITE_PIECE_TEXT_COLOR
    return BLACK_PIECE_TEXT_COLOR
