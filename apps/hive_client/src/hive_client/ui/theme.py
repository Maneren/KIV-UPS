"""Colours, font sizes, stroke widths, key bindings, and piece looks."""

from __future__ import annotations

from pathlib import Path

from pyray import (
    BLACK,
    BLUE,
    DARKGRAY,
    DARKGREEN,
    GOLD,
    GREEN,
    PURPLE,
    RAYWHITE,
    RED,
    SKYBLUE,
    WHITE,
    Color,
    KeyboardKey,
    color_brightness,
    color_lerp,
)

from hive_client.domain.pieces import PIECE_LETTERS, Piece, PieceKind, Player

# Canvas and panels
CANVAS_BACKGROUND = RAYWHITE
PANEL_BACKGROUND = Color(220, 220, 220, 255)
DIVIDER_COLOR = DARKGRAY

# Board highlights
MOVE_TARGET_COLOR = GREEN
DRAG_ORIGIN_COLOR = BLUE
HOVER_HINT_COLOR = RED
PALETTE_DRAG_COLOR = GREEN
MOVABLE_HIGHLIGHT_COLOR = SKYBLUE
TILE_OUTLINE_COLOR = DARKGRAY

WHITE_PIECES: dict[PieceKind, Color] = {
    PieceKind.Queen: color_brightness(GOLD, 0.1),
    PieceKind.Spider: color_brightness(RED, 0.1),
    PieceKind.Ant: color_brightness(BLUE, 0.1),
    PieceKind.Beetle: color_brightness(PURPLE, 0.1),
    PieceKind.Grasshopper: color_brightness(DARKGREEN, 0.1),
}

BLACK_PIECES: dict[PieceKind, Color] = {
    PieceKind.Queen: color_lerp(color_brightness(GOLD, -0.1), BLUE, 0.1),
    PieceKind.Spider: color_lerp(color_brightness(RED, -0.1), BLUE, 0.1),
    PieceKind.Ant: color_lerp(color_brightness(BLUE, -0.1), RED, 0.1),
    PieceKind.Beetle: color_lerp(color_brightness(PURPLE, -0.1), BLUE, 0.1),
    PieceKind.Grasshopper: color_lerp(color_brightness(DARKGREEN, -0.1), BLUE, 0.1),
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
KEY_LOBBY_NEXT_FIELD = KeyboardKey.KEY_TAB
KEY_GAME_REMATCH = KeyboardKey.KEY_R
KEY_GAME_LOBBY = KeyboardKey.KEY_ESCAPE

_TUTORIAL_TEXT_PATH = Path(__file__).parent / "assets" / "tutorial.txt"

with _TUTORIAL_TEXT_PATH.open() as f:
    TUTORIAL_LINES: list[str] = f.readlines()


def kind_color(piece: Piece) -> Color:
    """Return the fill colour of this piece."""
    match piece.owner:
        case Player.White:
            return WHITE_PIECES[piece.kind]
        case Player.Black:
            return BLACK_PIECES[piece.kind]


def piece_letter(piece: Piece) -> str:
    """Return the display letter: uppercase for White, lowercase for Black."""
    letter = PIECE_LETTERS[piece.kind]
    if piece.owner is Player.Black:
        return letter.lower()
    return letter


def glyph_color(owner: Player) -> Color:
    """Return the letter colour that contrasts with a piece owner's fill."""
    if owner is Player.White:
        return WHITE_PIECE_TEXT_COLOR
    return BLACK_PIECE_TEXT_COLOR
