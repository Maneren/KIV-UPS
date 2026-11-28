"""Modal lobby picker drawn over the board while no lobby is selected."""

from __future__ import annotations

from typing import NamedTuple

from hive_client.ui.draw import fill_rect, stroke_rect
from hive_client.ui.geometry import PIXEL_ORIGIN, Rect, Vec2, contains
from hive_client.ui.layout import (
    LOBBY_EMPTY_HINT_Y,
    LOBBY_FIELD_GAP,
    LOBBY_FIELD_HEIGHT,
    LOBBY_HELP_GAP,
    LOBBY_HELP_HEIGHT,
    LOBBY_MAX_VISIBLE_ROWS,
    LOBBY_NOTICE_OFFSET_Y,
    LOBBY_PADDING,
    LOBBY_PANEL_MAX_WIDTH,
    LOBBY_ROW_HEIGHT,
    LOBBY_TEXT_INSET,
    LOBBY_TITLE_HEIGHT,
)
from hive_client.ui.text import (
    CENTER_LEFT,
    CENTER_RIGHT,
    TOP_RIGHT,
    draw_text_at,
    text_width,
)
from hive_client.ui.theme import (
    LOBBY_BORDER_COLOR,
    LOBBY_BORDER_THICKNESS,
    LOBBY_DIM_COLOR,
    LOBBY_ERROR_COLOR,
    LOBBY_FIELD_BORDER_THICKNESS,
    LOBBY_FIELD_COLOR,
    LOBBY_MUTED_TEXT_COLOR,
    LOBBY_PANEL_COLOR,
    LOBBY_ROW_FONT_SIZE,
    LOBBY_SELECTED_COLOR,
    LOBBY_SELECTED_TEXT_COLOR,
    LOBBY_SMALL_FONT_SIZE,
    LOBBY_TEXT_COLOR,
    LOBBY_TITLE_FONT_SIZE,
)

__all__ = ["LobbyPicker"]

MAX_LOBBY_LENGTH = 32
ALLOWED_NAME_CHARS = frozenset(
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-",
)
MAX_OCCUPANTS = 2

TITLE = "Choose a lobby"
EMPTY_HINT = "No open lobbies - type a name to create one."
NEW_LOBBY_LABEL = "New lobby: "
HELP_TEXT = "Up/Down select, Enter join, R refresh"

type Entry = tuple[str, int]


class _Frame(NamedTuple):
    """Geometry and visible slice of the picker for one frame."""

    panel: Rect
    start: int
    visible: tuple[Entry, ...]

    @property
    def list_top(self) -> float:
        """Return the y coordinate of the first visible row."""
        return self.panel.pos.y + LOBBY_PADDING + LOBBY_TITLE_HEIGHT


def _window_start(total: int, selected: int) -> int:
    if total <= LOBBY_MAX_VISIBLE_ROWS:
        return 0
    half = LOBBY_MAX_VISIBLE_ROWS // 2
    return min(max(0, selected - half), total - LOBBY_MAX_VISIBLE_ROWS)


def _panel_height(visible_rows: int) -> float:
    return (
        2 * LOBBY_PADDING
        + LOBBY_TITLE_HEIGHT
        + max(visible_rows, 1) * LOBBY_ROW_HEIGHT
        + LOBBY_FIELD_GAP
        + LOBBY_FIELD_HEIGHT
        + LOBBY_HELP_GAP
        + LOBBY_HELP_HEIGHT
    )


def _panel_rect(screen: Vec2, visible_rows: int) -> Rect:
    width = min(LOBBY_PANEL_MAX_WIDTH, screen.x - 2 * LOBBY_PADDING)
    height = _panel_height(visible_rows)
    return Rect(
        Vec2((screen.x - width) / 2, (screen.y - height) / 2),
        Vec2(width, height),
    )


def _frame(entries: list[Entry], selected: int, screen: Vec2) -> _Frame:
    start = _window_start(len(entries), selected)
    visible = tuple(entries[start : start + LOBBY_MAX_VISIBLE_ROWS])
    return _Frame(_panel_rect(screen, len(visible)), start, visible)


def _row_rect(frame: _Frame, offset: int) -> Rect:
    return Rect(
        Vec2(
            frame.panel.pos.x + LOBBY_PADDING,
            frame.list_top + offset * LOBBY_ROW_HEIGHT,
        ),
        Vec2(frame.panel.size.x - 2 * LOBBY_PADDING, LOBBY_ROW_HEIGHT),
    )


def _field_rect(frame: _Frame) -> Rect:
    top = frame.list_top + max(len(frame.visible), 1) * LOBBY_ROW_HEIGHT
    return Rect(
        Vec2(frame.panel.pos.x + LOBBY_PADDING, top + LOBBY_FIELD_GAP),
        Vec2(frame.panel.size.x - 2 * LOBBY_PADDING, LOBBY_FIELD_HEIGHT),
    )


class LobbyPicker:
    """State and rendering for the lobby selection overlay."""

    def __init__(self) -> None:
        """Start with no entries and an empty new-lobby name."""
        self.entries: list[Entry] = []
        self.selected = 0
        self.typed = ""
        self.notice: str | None = None

    def update(self, entries: list[Entry]) -> None:
        """Replace the visible entries, keeping the selection in range."""
        self.entries = list(entries)
        self.selected = min(self.selected, max(0, len(self.entries) - 1))

    def move(self, delta: int) -> None:
        """Move the selection by ``delta``, wrapping around."""
        if not self.entries:
            return
        self.selected = (self.selected + delta) % len(self.entries)

    def type_char(self, char: str) -> None:
        """Append ``char`` to the new-lobby name when it is valid."""
        if len(self.typed) >= MAX_LOBBY_LENGTH:
            return
        if char in ALLOWED_NAME_CHARS:
            self.typed += char

    def backspace(self) -> None:
        """Remove the last character of the new-lobby name."""
        self.typed = self.typed[:-1]

    def chosen(self) -> str | None:
        """Return the typed name, or the selected lobby when none is typed."""
        if self.typed:
            return self.typed
        if self.entries:
            return self.entries[self.selected][0]
        return None

    def click(self, position: Vec2, screen: Vec2) -> str | None:
        """Select and return the lobby under ``position`` when a row is clicked."""
        frame = _frame(self.entries, self.selected, screen)
        for offset, (name, _) in enumerate(frame.visible):
            if contains(_row_rect(frame, offset), position):
                self.selected = frame.start + offset
                return name
        return None

    def draw(self, screen: Vec2) -> None:
        """Draw the dimmed background, panel, entries, and text field."""
        frame = _frame(self.entries, self.selected, screen)
        fill_rect(Rect(PIXEL_ORIGIN, screen), LOBBY_DIM_COLOR)
        fill_rect(frame.panel, LOBBY_PANEL_COLOR)
        stroke_rect(frame.panel, LOBBY_BORDER_COLOR, LOBBY_BORDER_THICKNESS)

        _draw_heading(frame.panel, self.notice)

        content_x = frame.panel.pos.x + LOBBY_PADDING
        if not frame.visible:
            draw_text_at(
                EMPTY_HINT,
                Vec2(content_x, frame.list_top + LOBBY_EMPTY_HINT_Y),
                LOBBY_SMALL_FONT_SIZE,
                LOBBY_MUTED_TEXT_COLOR,
            )

        for offset, (name, occupants) in enumerate(frame.visible):
            _draw_row(
                _row_rect(frame, offset),
                name,
                occupants,
                selected=frame.start + offset == self.selected,
            )

        field = _field_rect(frame)
        _draw_field(field, self.typed)
        draw_text_at(
            HELP_TEXT,
            Vec2(content_x, field.bottom + LOBBY_HELP_GAP),
            LOBBY_SMALL_FONT_SIZE,
            LOBBY_MUTED_TEXT_COLOR,
        )


def _draw_heading(panel: Rect, notice: str | None) -> None:
    heading_y = panel.pos.y + LOBBY_PADDING
    draw_text_at(
        TITLE,
        Vec2(panel.pos.x + LOBBY_PADDING, heading_y),
        LOBBY_TITLE_FONT_SIZE,
        LOBBY_TEXT_COLOR,
    )
    if notice:
        draw_text_at(
            notice,
            Vec2(panel.right - LOBBY_PADDING, heading_y + LOBBY_NOTICE_OFFSET_Y),
            LOBBY_SMALL_FONT_SIZE,
            LOBBY_ERROR_COLOR,
            anchor=TOP_RIGHT,
        )


def _draw_row(row: Rect, name: str, occupants: int, *, selected: bool) -> None:
    if selected:
        fill_rect(row, LOBBY_SELECTED_COLOR)

    color = LOBBY_SELECTED_TEXT_COLOR if selected else LOBBY_TEXT_COLOR
    draw_text_at(
        name,
        Vec2(row.pos.x + LOBBY_TEXT_INSET, row.center.y),
        LOBBY_ROW_FONT_SIZE,
        color,
        anchor=CENTER_LEFT,
    )
    draw_text_at(
        f"{occupants}/{MAX_OCCUPANTS}",
        Vec2(row.right - LOBBY_TEXT_INSET, row.center.y),
        LOBBY_SMALL_FONT_SIZE,
        color,
        anchor=CENTER_RIGHT,
    )


def _draw_field(field: Rect, typed: str) -> None:
    fill_rect(field, LOBBY_FIELD_COLOR)
    stroke_rect(field, LOBBY_BORDER_COLOR, LOBBY_FIELD_BORDER_THICKNESS)

    label_pos = Vec2(field.pos.x + LOBBY_TEXT_INSET, field.center.y)
    draw_text_at(
        NEW_LOBBY_LABEL,
        label_pos,
        LOBBY_ROW_FONT_SIZE,
        LOBBY_MUTED_TEXT_COLOR,
        anchor=CENTER_LEFT,
    )
    typed_x = label_pos.x + text_width(NEW_LOBBY_LABEL, LOBBY_ROW_FONT_SIZE)
    draw_text_at(
        typed + "_",
        Vec2(typed_x, label_pos.y),
        LOBBY_ROW_FONT_SIZE,
        LOBBY_TEXT_COLOR,
        anchor=CENTER_LEFT,
    )
