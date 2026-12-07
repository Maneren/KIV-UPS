"""In-game forfeit button and its confirmation step."""

from __future__ import annotations

from enum import Enum, auto

from pyray import GuiControl, GuiDefaultProperty, gui_button, gui_set_style

from hive_client.ui.draw import fill_rect, stroke_rect
from hive_client.ui.geometry import Rect, Vec2
from hive_client.ui.layout import (
    END_BUTTON_GAP,
    END_BUTTON_HEIGHT,
    END_BUTTON_WIDTH,
    END_PADDING,
    FORFEIT_BUTTON_HEIGHT,
    FORFEIT_BUTTON_MARGIN,
    FORFEIT_BUTTON_WIDTH,
    FORFEIT_PANEL_WIDTH,
    LOBBY_FIELD_GAP,
)
from hive_client.ui.text import TOP_CENTER, draw_text_at
from hive_client.ui.theme import (
    LOBBY_BORDER_COLOR,
    LOBBY_BORDER_THICKNESS,
    LOBBY_DIM_COLOR,
    LOBBY_PANEL_COLOR,
    LOBBY_ROW_FONT_SIZE,
    LOBBY_TEXT_COLOR,
    LOBBY_TITLE_FONT_SIZE,
)

__all__ = ["ForfeitAction", "draw_forfeit_control"]

FORFEIT_LABEL = "Forfeit"
CANCEL_LABEL = "Cancel"
CONFIRM_LABEL = "Forfeit"
CONFIRM_TITLE = "Forfeit this game?"
CONFIRM_DETAIL = "Your opponent wins and the game ends."


class ForfeitAction(Enum):
    """An action chosen through the in-game forfeit control."""

    OPEN = auto()
    CONFIRM = auto()
    CANCEL = auto()


def draw_forfeit_control(
    *,
    confirming: bool,
    screen: Vec2,
) -> ForfeitAction | None:
    """Draw the forfeit control and return the chosen action, if any."""
    _configure_style()
    if not confirming:
        rect = Rect(
            Vec2(
                screen.x - FORFEIT_BUTTON_MARGIN - FORFEIT_BUTTON_WIDTH,
                screen.y - FORFEIT_BUTTON_MARGIN - FORFEIT_BUTTON_HEIGHT,
            ),
            Vec2(FORFEIT_BUTTON_WIDTH, FORFEIT_BUTTON_HEIGHT),
        )
        if gui_button(rect.to_raylib(), FORFEIT_LABEL):
            return ForfeitAction.OPEN
        return None

    return _draw_confirmation(screen)


def _draw_confirmation(screen: Vec2) -> ForfeitAction | None:
    panel = _panel_rect(screen)
    fill_rect(Rect(Vec2(0.0, 0.0), screen), LOBBY_DIM_COLOR)
    fill_rect(panel, LOBBY_PANEL_COLOR)
    stroke_rect(panel, LOBBY_BORDER_COLOR, LOBBY_BORDER_THICKNESS)

    draw_text_at(
        CONFIRM_TITLE,
        Vec2(panel.center.x, panel.pos.y + END_PADDING),
        LOBBY_TITLE_FONT_SIZE,
        LOBBY_TEXT_COLOR,
        anchor=TOP_CENTER,
    )
    draw_text_at(
        CONFIRM_DETAIL,
        Vec2(panel.center.x, panel.pos.y + END_PADDING + LOBBY_TITLE_FONT_SIZE),
        LOBBY_ROW_FONT_SIZE,
        LOBBY_TEXT_COLOR,
        anchor=TOP_CENTER,
    )

    top = panel.pos.y + 2.0 * END_PADDING + LOBBY_TITLE_FONT_SIZE + LOBBY_FIELD_GAP
    cancel = _button_rect(
        Vec2(panel.center.x - END_BUTTON_WIDTH / 2.0 - END_BUTTON_GAP / 2.0, top),
        END_BUTTON_WIDTH,
    )
    confirm = _button_rect(
        Vec2(panel.center.x + END_BUTTON_WIDTH / 2.0 + END_BUTTON_GAP / 2.0, top),
        END_BUTTON_WIDTH,
    )
    if gui_button(cancel.to_raylib(), CANCEL_LABEL):
        return ForfeitAction.CANCEL
    if gui_button(confirm.to_raylib(), CONFIRM_LABEL):
        return ForfeitAction.CONFIRM
    return None


def _button_rect(anchor: Vec2, width: float) -> Rect:
    return Rect(Vec2(anchor.x - width / 2.0, anchor.y), Vec2(width, END_BUTTON_HEIGHT))


def _panel_rect(screen: Vec2) -> Rect:
    size = Vec2(
        min(FORFEIT_PANEL_WIDTH, screen.x - 2.0 * END_PADDING),
        2.0 * END_PADDING
        + LOBBY_TITLE_FONT_SIZE
        + LOBBY_ROW_FONT_SIZE
        + END_BUTTON_HEIGHT
        + 2.0 * LOBBY_FIELD_GAP,
    )
    return Rect((screen - size) / 2.0, size)


def _configure_style() -> None:
    gui_set_style(GuiControl.DEFAULT, GuiDefaultProperty.TEXT_SIZE, LOBBY_ROW_FONT_SIZE)
