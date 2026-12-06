"""Modal prompt offering a rematch or a return to the lobby selector."""

from __future__ import annotations

from enum import Enum, auto

from pyray import (
    GuiControl,
    GuiDefaultProperty,
    gui_button,
    gui_set_style,
    is_key_pressed,
)

from hive_client.app.session import ConnectionState, SessionStatus
from hive_client.ui.draw import fill_rect, stroke_rect
from hive_client.ui.geometry import Rect, Vec2
from hive_client.ui.layout import (
    END_BUTTON_GAP,
    END_BUTTON_HEIGHT,
    END_BUTTON_WIDTH,
    END_HINT_HEIGHT,
    END_PADDING,
    END_PANEL_WIDTH,
    END_TEXT_HEIGHT,
    END_TITLE_HEIGHT,
    LOBBY_FIELD_GAP,
)
from hive_client.ui.status import status_line
from hive_client.ui.text import TOP_CENTER, draw_text_at
from hive_client.ui.theme import (
    KEY_GAME_LOBBY,
    KEY_GAME_REMATCH,
    LOBBY_BORDER_COLOR,
    LOBBY_BORDER_THICKNESS,
    LOBBY_DIM_COLOR,
    LOBBY_ERROR_COLOR,
    LOBBY_MUTED_TEXT_COLOR,
    LOBBY_PANEL_COLOR,
    LOBBY_ROW_FONT_SIZE,
    LOBBY_SMALL_FONT_SIZE,
    LOBBY_TEXT_COLOR,
    LOBBY_TITLE_FONT_SIZE,
)

__all__ = ["EndAction", "draw_end_prompt"]

REMATCH_LABEL = "Rematch"
LOBBY_LABEL = "Lobby"
REMATCH_HINT = "R rematch    Esc lobby"
LOBBY_HINT = "Esc lobby"


class EndAction(Enum):
    """An action chosen in the end-of-game prompt."""

    REMATCH = auto()
    LOBBY = auto()


def draw_end_prompt(status: SessionStatus, screen: Vec2) -> EndAction | None:
    """Draw the end prompt and return the chosen action, if any."""
    _configure_style()
    can_rematch = status.state is ConnectionState.FINISHED and not status.rematch_voted
    panel = _panel_rect(screen)
    fill_rect(Rect(Vec2(0.0, 0.0), screen), LOBBY_DIM_COLOR)
    fill_rect(panel, LOBBY_PANEL_COLOR)
    stroke_rect(panel, LOBBY_BORDER_COLOR, LOBBY_BORDER_THICKNESS)

    _draw_text(status, panel)
    clicked = _draw_buttons(panel, can_rematch=can_rematch)
    if clicked is not None:
        return clicked

    if is_key_pressed(KEY_GAME_LOBBY):
        return EndAction.LOBBY
    if can_rematch and is_key_pressed(KEY_GAME_REMATCH):
        return EndAction.REMATCH
    return None


def _draw_text(status: SessionStatus, panel: Rect) -> None:
    title = "Connection lost" if status.state is ConnectionState.ERROR else "Game over"
    draw_text_at(
        title,
        Vec2(panel.center.x, panel.pos.y + END_PADDING),
        LOBBY_TITLE_FONT_SIZE,
        LOBBY_TEXT_COLOR,
        anchor=TOP_CENTER,
    )

    color = (
        LOBBY_ERROR_COLOR if status.state is ConnectionState.ERROR else LOBBY_TEXT_COLOR
    )
    draw_text_at(
        _detail(status),
        Vec2(panel.center.x, panel.pos.y + END_PADDING + END_TITLE_HEIGHT),
        LOBBY_ROW_FONT_SIZE,
        color,
        anchor=TOP_CENTER,
    )


def _detail(status: SessionStatus) -> str:
    if status.state is ConnectionState.ERROR:
        return status.error or "unknown error"
    if status.reject_code is not None:
        return f"Rematch rejected ({status.reject_code})"
    return status_line(status)


def _draw_buttons(panel: Rect, *, can_rematch: bool) -> EndAction | None:
    top = (
        panel.pos.y + END_PADDING + END_TITLE_HEIGHT + END_TEXT_HEIGHT + LOBBY_FIELD_GAP
    )
    if can_rematch:
        left = _button_rect(
            Vec2(panel.center.x - END_BUTTON_WIDTH / 2.0 - END_BUTTON_GAP / 2.0, top),
            END_BUTTON_WIDTH,
        )
        right = _button_rect(
            Vec2(panel.center.x + END_BUTTON_WIDTH / 2.0 + END_BUTTON_GAP / 2.0, top),
            END_BUTTON_WIDTH,
        )
        if gui_button(left.to_raylib(), REMATCH_LABEL):
            return EndAction.REMATCH
        if gui_button(right.to_raylib(), LOBBY_LABEL):
            return EndAction.LOBBY
        hint = REMATCH_HINT
    else:
        button = _button_rect(
            Vec2(panel.center.x, top), 2.0 * END_BUTTON_WIDTH + END_BUTTON_GAP
        )
        if gui_button(button.to_raylib(), LOBBY_LABEL):
            return EndAction.LOBBY
        hint = LOBBY_HINT

    draw_text_at(
        hint,
        Vec2(panel.center.x, top + END_BUTTON_HEIGHT + LOBBY_FIELD_GAP),
        LOBBY_SMALL_FONT_SIZE,
        LOBBY_MUTED_TEXT_COLOR,
        anchor=TOP_CENTER,
    )
    return None


def _button_rect(anchor: Vec2, width: float) -> Rect:
    return Rect(
        Vec2(anchor.x - width / 2.0, anchor.y),
        Vec2(width, END_BUTTON_HEIGHT),
    )


def _panel_rect(screen: Vec2) -> Rect:
    size = Vec2(
        min(END_PANEL_WIDTH, screen.x - 2.0 * END_PADDING),
        2.0 * END_PADDING
        + END_TITLE_HEIGHT
        + END_TEXT_HEIGHT
        + END_BUTTON_HEIGHT
        + END_HINT_HEIGHT
        + 2.0 * LOBBY_FIELD_GAP,
    )
    return Rect((screen - size) / 2.0, size)


def _configure_style() -> None:
    gui_set_style(GuiControl.DEFAULT, GuiDefaultProperty.TEXT_SIZE, LOBBY_ROW_FONT_SIZE)
