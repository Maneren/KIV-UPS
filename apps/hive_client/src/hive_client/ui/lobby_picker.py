"""Modal lobby picker drawn over the board while no lobby is selected."""

from __future__ import annotations

from pyray import (
    Color,
    Rectangle,
    Vector2,
    check_collision_point_rec,
    draw_rectangle,
    draw_rectangle_lines_ex,
    draw_text,
    measure_text,
)

__all__ = ["LobbyPicker"]

MAX_LOBBY_LENGTH = 32
ALLOWED_NAME_CHARS = frozenset(
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"
)

PANEL_WIDTH = 520.0
PADDING = 24.0
TITLE_HEIGHT = 44.0
ROW_HEIGHT = 34.0
FIELD_HEIGHT = 38.0
HELP_HEIGHT = 24.0
MAX_VISIBLE_ROWS = 8

TITLE_FONT_SIZE = 28
ROW_FONT_SIZE = 20
SMALL_FONT_SIZE = 16

PANEL_COLOR = Color(245, 245, 245, 255)
DIM_COLOR = Color(20, 20, 28, 190)
TEXT_COLOR = Color(30, 30, 35, 255)
MUTED_COLOR = Color(105, 105, 115, 255)
SELECTED_COLOR = Color(70, 120, 200, 255)
SELECTED_TEXT_COLOR = Color(255, 255, 255, 255)
BORDER_COLOR = Color(160, 160, 170, 255)
ERROR_COLOR = Color(190, 60, 60, 255)


class LobbyPicker:
    """State and rendering for the lobby selection overlay."""

    def __init__(self) -> None:
        """Start with no entries and an empty new-lobby name."""
        self.entries: list[tuple[str, int]] = []
        self.selected = 0
        self.typed = ""
        self.notice: str | None = None

    def update(self, entries: list[tuple[str, int]]) -> None:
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

    def click(
        self, position: tuple[float, float], width: float, height: float
    ) -> str | None:
        """Join the lobby under ``position`` when a row is clicked."""
        top, visible = self._list_window(height)
        x, y = position
        for offset, (name, _) in enumerate(visible):
            row = Rectangle(
                self._panel_x(width) + PADDING,
                top + offset * ROW_HEIGHT,
                self._panel_width(width) - 2 * PADDING,
                ROW_HEIGHT,
            )
            if check_collision_point_rec(Vector2(x, y), row):
                self.selected = self._window_start() + offset
                return name
        return None

    def draw(self, width: float, height: float) -> None:
        """Draw the dimmed background, panel, entries, and text field."""
        draw_rectangle(0, 0, int(width), int(height), DIM_COLOR)

        panel_x = self._panel_x(width)
        panel_width = self._panel_width(width)
        top, visible = self._list_window(height)
        panel_height = self._panel_height(len(visible))

        draw_rectangle(
            int(panel_x),
            int((height - panel_height) / 2),
            int(panel_width),
            int(panel_height),
            PANEL_COLOR,
        )
        draw_rectangle_lines_ex(
            Rectangle(
                panel_x,
                (height - panel_height) / 2,
                panel_width,
                panel_height,
            ),
            2.0,
            BORDER_COLOR,
        )

        text_x = int(panel_x + PADDING)
        title = "Choose a lobby"
        draw_text(title, text_x, int(top - TITLE_HEIGHT), TITLE_FONT_SIZE, TEXT_COLOR)

        if self.notice:
            notice_width = measure_text(self.notice, SMALL_FONT_SIZE)
            draw_text(
                self.notice,
                int(panel_x + panel_width - PADDING - notice_width),
                int(top - TITLE_HEIGHT + 8),
                SMALL_FONT_SIZE,
                ERROR_COLOR,
            )

        if not visible:
            draw_text(
                "No open lobbies - type a name to create one.",
                text_x,
                int(top + ROW_HEIGHT / 3),
                SMALL_FONT_SIZE,
                MUTED_COLOR,
            )

        for offset, (name, occupants) in enumerate(visible):
            index = self._window_start() + offset
            row_y = top + offset * ROW_HEIGHT
            row = Rectangle(
                panel_x + PADDING,
                row_y,
                panel_width - 2 * PADDING,
                ROW_HEIGHT,
            )
            if index == self.selected:
                draw_rectangle(
                    int(row.x),
                    int(row.y),
                    int(row.width),
                    int(row.height),
                    SELECTED_COLOR,
                )

            colour = SELECTED_TEXT_COLOR if index == self.selected else TEXT_COLOR
            draw_text(
                name,
                int(row.x + 10),
                int(row.y + (ROW_HEIGHT - ROW_FONT_SIZE) / 2),
                ROW_FONT_SIZE,
                colour,
            )
            count = f"{occupants}/2"
            count_width = measure_text(count, SMALL_FONT_SIZE)
            draw_text(
                count,
                int(row.x + row.width - 10 - count_width),
                int(row.y + (ROW_HEIGHT - SMALL_FONT_SIZE) / 2),
                SMALL_FONT_SIZE,
                colour,
            )

        field_y = top + max(len(visible), 1) * ROW_HEIGHT + 12
        field = Rectangle(
            panel_x + PADDING, field_y, panel_width - 2 * PADDING, FIELD_HEIGHT
        )
        draw_rectangle(
            int(field.x),
            int(field.y),
            int(field.width),
            int(field.height),
            Color(255, 255, 255, 255),
        )
        draw_rectangle_lines_ex(field, 1.5, BORDER_COLOR)

        label = "New lobby: "
        label_width = measure_text(label, ROW_FONT_SIZE)
        text_y = int(field.y + (FIELD_HEIGHT - ROW_FONT_SIZE) / 2)
        draw_text(label, int(field.x + 10), text_y, ROW_FONT_SIZE, MUTED_COLOR)
        draw_text(
            self.typed + "_",
            int(field.x + 10 + label_width),
            text_y,
            ROW_FONT_SIZE,
            TEXT_COLOR,
        )

        help_text = "Up/Down select, Enter join, R refresh"
        draw_text(
            help_text,
            text_x,
            int(field.y + FIELD_HEIGHT + 8),
            SMALL_FONT_SIZE,
            MUTED_COLOR,
        )

    def _panel_width(self, width: float) -> float:
        return min(PANEL_WIDTH, width - 2 * PADDING)

    def _panel_x(self, width: float) -> float:
        return (width - self._panel_width(width)) / 2

    def _window_start(self) -> int:
        if len(self.entries) <= MAX_VISIBLE_ROWS:
            return 0
        half = MAX_VISIBLE_ROWS // 2
        return min(max(0, self.selected - half), len(self.entries) - MAX_VISIBLE_ROWS)

    def _visible_entries(self) -> list[tuple[str, int]]:
        start = self._window_start()
        return self.entries[start : start + MAX_VISIBLE_ROWS]

    def _list_window(self, height: float) -> tuple[float, list[tuple[str, int]]]:
        visible = self._visible_entries()
        panel_height = self._panel_height(len(visible))
        panel_y = (height - panel_height) / 2
        top = panel_y + PADDING + TITLE_HEIGHT
        return top, visible

    def _panel_height(self, visible_rows: int) -> float:
        return (
            2 * PADDING
            + TITLE_HEIGHT
            + max(visible_rows, 1) * ROW_HEIGHT
            + 12
            + FIELD_HEIGHT
            + 8
            + HELP_HEIGHT
        )
