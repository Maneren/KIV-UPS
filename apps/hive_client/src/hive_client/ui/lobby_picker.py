"""Modal lobby picker drawn over the board while no lobby is selected."""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import NamedTuple

from hive_client.app.session import LobbyEntry
from hive_client.domain.names import LOBBY_MAX_LENGTH, NAME_CHARS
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

__all__ = ["LobbyPicker", "draw_lobby_picker"]

MAX_OCCUPANTS = 2

TITLE = "Choose a lobby"
EMPTY_HINT = "No open lobbies - type a name to create one."
NEW_LOBBY_LABEL = "New lobby: "
HELP_TEXT = "Up/Down select, Enter join, R refresh"


class _Frame(NamedTuple):
    """Geometry and visible slice of the picker for one frame."""

    panel: Rect
    start: int
    visible: tuple[LobbyEntry, ...]

    @property
    def list_top(self) -> float:
        """Return the y coordinate of the first visible row."""
        return self.panel.pos.y + LOBBY_PADDING + LOBBY_TITLE_HEIGHT

    @property
    def content_x(self) -> float:
        """Return the x coordinate of the text column inside the panel."""
        return self.panel.pos.x + LOBBY_PADDING


@dataclass
class LobbyPicker:
    """Selection and typed-name state of the lobby overlay."""

    entries: list[LobbyEntry] = field(default_factory=list)
    selected: int = 0
    typed: str = ""
    notice: str | None = None

    def update(self, entries: list[LobbyEntry]) -> None:
        """Replace the visible entries, keeping the selection in range."""
        self.entries = list(entries)
        self.selected = min(self.selected, max(0, len(self.entries) - 1))

    def move(self, delta: int) -> None:
        """Move the selection by ``delta``, wrapping around."""
        if self.entries:
            self.selected = (self.selected + delta) % len(self.entries)

    def type_char(self, char: str) -> None:
        """Append ``char`` to the new-lobby name when it is valid."""
        if len(self.typed) < LOBBY_MAX_LENGTH and char in NAME_CHARS:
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
        frame = _frame(self, screen)
        for offset, (name, _) in enumerate(frame.visible):
            if contains(_row_rect(frame, offset), position):
                self.selected = frame.start + offset
                return name
        return None


def draw_lobby_picker(picker: LobbyPicker, screen: Vec2) -> None:
    """Draw the dimmed background, panel, entries, and text field."""
    frame = _frame(picker, screen)
    fill_rect(Rect(PIXEL_ORIGIN, screen), LOBBY_DIM_COLOR)
    fill_rect(frame.panel, LOBBY_PANEL_COLOR)
    stroke_rect(frame.panel, LOBBY_BORDER_COLOR, LOBBY_BORDER_THICKNESS)

    _draw_heading(frame.panel, picker.notice)
    if not frame.visible:
        draw_text_at(
            EMPTY_HINT,
            Vec2(frame.content_x, frame.list_top + LOBBY_EMPTY_HINT_Y),
            LOBBY_SMALL_FONT_SIZE,
            LOBBY_MUTED_TEXT_COLOR,
        )

    for offset, (name, occupants) in enumerate(frame.visible):
        _draw_row(
            _row_rect(frame, offset),
            name,
            occupants,
            selected=frame.start + offset == picker.selected,
        )

    field_rect = _field_rect(frame)
    _draw_field(field_rect, picker.typed)
    draw_text_at(
        HELP_TEXT,
        Vec2(frame.content_x, field_rect.bottom + LOBBY_HELP_GAP),
        LOBBY_SMALL_FONT_SIZE,
        LOBBY_MUTED_TEXT_COLOR,
    )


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
    size = Vec2(
        min(LOBBY_PANEL_MAX_WIDTH, screen.x - 2 * LOBBY_PADDING),
        _panel_height(visible_rows),
    )
    return Rect((screen - size) / 2, size)


def _strip(panel: Rect, top: float, height: float) -> Rect:
    """Return a full-width strip of ``panel`` at ``top``, padded at the sides."""
    inset = Vec2(LOBBY_PADDING, 0.0)
    return Rect(Vec2(panel.pos.x, top) + inset, Vec2(panel.size.x, height) - 2 * inset)


def _frame(picker: LobbyPicker, screen: Vec2) -> _Frame:
    start = _window_start(len(picker.entries), picker.selected)
    visible = tuple(picker.entries[start : start + LOBBY_MAX_VISIBLE_ROWS])
    return _Frame(_panel_rect(screen, len(visible)), start, visible)


def _row_rect(frame: _Frame, offset: int) -> Rect:
    return _strip(
        frame.panel,
        frame.list_top + offset * LOBBY_ROW_HEIGHT,
        LOBBY_ROW_HEIGHT,
    )


def _field_rect(frame: _Frame) -> Rect:
    top = frame.list_top + max(len(frame.visible), 1) * LOBBY_ROW_HEIGHT
    return _strip(frame.panel, top + LOBBY_FIELD_GAP, LOBBY_FIELD_HEIGHT)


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


def _draw_field(field_rect: Rect, typed: str) -> None:
    fill_rect(field_rect, LOBBY_FIELD_COLOR)
    stroke_rect(field_rect, LOBBY_BORDER_COLOR, LOBBY_FIELD_BORDER_THICKNESS)

    label_pos = Vec2(field_rect.pos.x + LOBBY_TEXT_INSET, field_rect.center.y)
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
