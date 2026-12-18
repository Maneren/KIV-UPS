"""Modal lobby picker drawn over the board while no lobby is selected."""

from __future__ import annotations

from enum import Enum, auto
from typing import NamedTuple

from pyray import (
    GuiControl,
    GuiDefaultProperty,
    GuiListViewProperty,
    ffi,
    gui_button,
    gui_list_view_ex,
    gui_set_style,
    gui_text_box,
    is_key_pressed,
)

from hive_client.app.session import LobbyEntry
from hive_client.domain.endpoint import (
    ENDPOINT_CHARS,
    MAX_ENDPOINT_LENGTH,
    parse_endpoint,
)
from hive_client.domain.names import (
    LOBBY_MAX_LENGTH,
    NAME_CHARS,
    NICK_MAX_LENGTH,
)
from hive_client.ui.draw import fill_rect, stroke_rect
from hive_client.ui.geometry import PIXEL_ORIGIN, Rect, Vec2
from hive_client.ui.layout import (
    LOBBY_BUTTON_GAP,
    LOBBY_BUTTON_WIDTH,
    LOBBY_EMPTY_HINT_Y,
    LOBBY_FIELD_GAP,
    LOBBY_FIELD_HEIGHT,
    LOBBY_HELP_HEIGHT,
    LOBBY_LABEL_WIDTH,
    LOBBY_MAX_VISIBLE_ROWS,
    LOBBY_NOTICE_OFFSET_Y,
    LOBBY_PADDING,
    LOBBY_PANEL_MAX_WIDTH,
    LOBBY_ROW_HEIGHT,
    LOBBY_TEXT_INSET,
    LOBBY_TITLE_HEIGHT,
)
from hive_client.ui.text import CENTER_LEFT, TOP_RIGHT, draw_text_at
from hive_client.ui.theme import (
    KEY_LOBBY_CONFIRM,
    KEY_LOBBY_CONFIRM_KEYPAD,
    KEY_LOBBY_DOWN,
    KEY_LOBBY_NEXT_FIELD,
    KEY_LOBBY_UP,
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

__all__ = ["LobbyPicker", "draw_lobby_picker"]

MAX_OCCUPANTS = 2

TITLE = "Choose a lobby"
EMPTY_HINT = "No open lobbies - type a name to create one."
SERVER_LABEL = "Server"
NICK_LABEL = "Nickname"
LOBBY_LABEL = "Lobby"
HELP_TEXT = "Tab switch field, Enter join"
CONNECT_LABEL = "Connect"
REFRESH_LABEL = "Refresh"
JOIN_LABEL = "Join"


class _Field(Enum):
    """Which text field currently receives keyboard input."""

    SERVER = auto()
    NICK = auto()
    LOBBY = auto()


_FIELD_ORDER = (_Field.SERVER, _Field.NICK, _Field.LOBBY)


class _EditBuffer:
    """Mutable character buffer backing a raygui text box."""

    def __init__(self, text: str, max_length: int) -> None:
        self._capacity = max_length + 1
        self._buffer = ffi.new("char[]", self._capacity)
        self.value = text

    @property
    def value(self) -> str:
        """Return the current buffer contents."""
        return ffi.string(self._buffer).decode()

    @value.setter
    def value(self, text: str) -> None:
        data = text[: self._capacity - 1].encode()
        ffi.memmove(self._buffer, data + b"\0", len(data) + 1)

    def draw(self, bounds: Rect, *, edit_mode: bool) -> bool:
        """Draw the text box; return whether it was clicked or finished editing."""
        return bool(
            gui_text_box(bounds.to_raylib(), self._buffer, self._capacity, edit_mode),
        )

    def sanitize(self, allowed: frozenset[str] = NAME_CHARS) -> None:
        """Drop characters outside the ``allowed`` alphabet."""
        text = self.value
        clean = "".join(char for char in text if char in allowed)
        if clean != text:
            self.value = clean


class _Frame(NamedTuple):
    """Geometry of the picker for one frame."""

    panel: Rect
    rows: int

    @property
    def list_top(self) -> float:
        """Return the y coordinate of the first list row."""
        return self.panel.pos.y + LOBBY_PADDING + LOBBY_TITLE_HEIGHT

    @property
    def content_x(self) -> float:
        """Return the x coordinate of the text column inside the panel."""
        return self.panel.pos.x + LOBBY_PADDING

    @property
    def list_rect(self) -> Rect:
        """Return the bounds of the raygui lobby list."""
        return self._strip(self.list_top, self.rows * LOBBY_ROW_HEIGHT)

    def field(self, index: int) -> Rect:
        """Return the bounds of the ``index``-th text field."""
        top = (
            self.list_top
            + self.rows * LOBBY_ROW_HEIGHT
            + LOBBY_FIELD_GAP
            + index * (LOBBY_FIELD_HEIGHT + LOBBY_FIELD_GAP)
        )
        return self._strip(top, LOBBY_FIELD_HEIGHT)

    @property
    def actions(self) -> Rect:
        """Return the bounds of the help text and buttons row."""
        top = (
            self.list_top
            + self.rows * LOBBY_ROW_HEIGHT
            + LOBBY_FIELD_GAP
            + len(_FIELD_ORDER) * (LOBBY_FIELD_HEIGHT + LOBBY_FIELD_GAP)
        )
        return self._strip(top, LOBBY_HELP_HEIGHT)

    def _strip(self, top: float, height: float) -> Rect:
        inset = Vec2(LOBBY_PADDING, 0.0)
        return Rect(
            Vec2(self.panel.pos.x, top) + inset,
            Vec2(self.panel.size.x, height) - 2 * inset,
        )


class LobbyPicker:
    """Selection, server, nick, and typed-name state of the lobby overlay."""

    def __init__(
        self,
        nick: str,
        *,
        address: str = "",
        lobby: str = "",
    ) -> None:
        """Create a picker with prefilled server, nick, and optional lobby."""
        self.entries: list[LobbyEntry] = []
        self.selected = 0
        self.scroll = 0
        self.notice: str | None = None
        self.refresh_requested = False
        self.connect_requested = False
        self.connected = False
        self.action_error: str | None = None
        self._editing: _Field | None = _Field.LOBBY
        self._address = _EditBuffer(address, MAX_ENDPOINT_LENGTH)
        self._nick = _EditBuffer(nick, NICK_MAX_LENGTH)
        self._lobby = _EditBuffer(lobby, LOBBY_MAX_LENGTH)

    @property
    def nick(self) -> str:
        """Return the nick currently entered in the picker."""
        return self._nick.value

    @property
    def address(self) -> str:
        """Return the server address currently entered in the picker."""
        return self._address.value

    @property
    def endpoint(self) -> tuple[str, int] | None:
        """Return the parsed ``(host, port)``, or None when invalid."""
        return parse_endpoint(self._address.value)

    def update(self, entries: list[LobbyEntry]) -> None:
        """Replace the visible entries, keeping the selection in range."""
        self.entries = list(entries)
        self.selected = min(self.selected, max(0, len(self.entries) - 1))
        self.scroll = min(
            self.scroll, max(0, len(self.entries) - LOBBY_MAX_VISIBLE_ROWS)
        )

    def move(self, delta: int) -> None:
        """Move the selection by ``delta``, wrapping around."""
        if not self.entries:
            return
        self.selected = (self.selected + delta) % len(self.entries)
        self._reveal_selected()

    def consume_refresh(self) -> bool:
        """Return whether refresh was requested since the last call."""
        requested = self.refresh_requested
        self.refresh_requested = False
        return requested

    def consume_connect(self) -> bool:
        """Return whether connecting to the typed server was requested."""
        requested = self.connect_requested
        self.connect_requested = False
        return requested

    def chosen(self) -> str | None:
        """Return the typed lobby name, or the selected lobby when none is typed."""
        typed = self._lobby.value
        if typed:
            return typed
        if 0 <= self.selected < len(self.entries):
            return self.entries[self.selected][0]
        return None

    def frame(self, screen: Vec2) -> str | None:
        """Draw the picker, handle its input, and return a lobby to join."""
        _configure_style()
        frame = _frame(self, screen)
        fill_rect(Rect(PIXEL_ORIGIN, screen), LOBBY_DIM_COLOR)
        fill_rect(frame.panel, LOBBY_PANEL_COLOR)
        stroke_rect(frame.panel, LOBBY_BORDER_COLOR, LOBBY_BORDER_THICKNESS)

        _draw_heading(frame.panel, self.notice)
        _handle_list_keys(self)
        clicked = self._draw_list(frame)
        self._draw_fields(frame)
        return clicked or self._draw_actions(frame)

    def _draw_list(self, frame: _Frame) -> str | None:
        if not self.entries:
            draw_text_at(
                EMPTY_HINT,
                Vec2(frame.content_x, frame.list_top + LOBBY_EMPTY_HINT_Y),
                LOBBY_SMALL_FONT_SIZE,
                LOBBY_MUTED_TEXT_COLOR,
            )

        active = ffi.new("int *", self.selected if self.entries else -1)
        scroll = ffi.new("int *", self.scroll)
        changed = gui_list_view_ex(
            frame.list_rect.to_raylib(),
            _row_labels(self.entries),
            len(self.entries),
            scroll,
            active,
            None,
        )
        self.scroll = scroll[0]
        if not self.entries or active[0] < 0:
            return None

        self.selected = active[0]
        return self.entries[self.selected][0] if changed else None

    def _draw_fields(self, frame: _Frame) -> None:
        fields = (
            (SERVER_LABEL, self._address, _Field.SERVER),
            (NICK_LABEL, self._nick, _Field.NICK),
            (LOBBY_LABEL, self._lobby, _Field.LOBBY),
        )
        for index, (label, field, kind) in enumerate(fields):
            bounds = frame.field(index)
            draw_text_at(
                label,
                Vec2(bounds.pos.x + LOBBY_TEXT_INSET, bounds.center.y),
                LOBBY_ROW_FONT_SIZE,
                LOBBY_MUTED_TEXT_COLOR,
                anchor=CENTER_LEFT,
            )
            edit_mode = self._editing is kind
            text_bounds = Rect(
                Vec2(bounds.pos.x + LOBBY_LABEL_WIDTH, bounds.pos.y),
                Vec2(bounds.size.x - LOBBY_LABEL_WIDTH, bounds.size.y),
            )
            if field.draw(text_bounds, edit_mode=edit_mode):
                self._editing = None if edit_mode else kind

        if is_key_pressed(KEY_LOBBY_NEXT_FIELD):
            if self._editing in _FIELD_ORDER:
                index = _FIELD_ORDER.index(self._editing)
                self._editing = _FIELD_ORDER[(index + 1) % len(_FIELD_ORDER)]
            else:
                self._editing = _FIELD_ORDER[0]

        self._address.sanitize(ENDPOINT_CHARS)
        self._nick.sanitize()
        self._lobby.sanitize()

    def _draw_actions(self, frame: _Frame) -> str | None:
        actions = frame.actions
        refresh_pos = Vec2(
            actions.right - 2 * LOBBY_BUTTON_WIDTH - LOBBY_BUTTON_GAP,
            actions.pos.y,
        )
        refresh_rect = Rect(
            refresh_pos,
            Vec2(LOBBY_BUTTON_WIDTH, actions.size.y),
        )
        join_rect = Rect(
            Vec2(actions.right - LOBBY_BUTTON_WIDTH, actions.pos.y),
            Vec2(LOBBY_BUTTON_WIDTH, actions.size.y),
        )

        draw_text_at(
            HELP_TEXT,
            Vec2(actions.pos.x, actions.center.y),
            LOBBY_SMALL_FONT_SIZE,
            LOBBY_MUTED_TEXT_COLOR,
            anchor=CENTER_LEFT,
        )

        label = REFRESH_LABEL if self.connected else CONNECT_LABEL
        if gui_button(refresh_rect.to_raylib(), label):
            if self.connected:
                self.refresh_requested = True
            else:
                self.connect_requested = True

        join = bool(gui_button(join_rect.to_raylib(), JOIN_LABEL))
        confirm = is_key_pressed(KEY_LOBBY_CONFIRM) or is_key_pressed(
            KEY_LOBBY_CONFIRM_KEYPAD,
        )
        return self.chosen() if join or confirm else None

    def _reveal_selected(self) -> None:
        if self.selected < self.scroll:
            self.scroll = self.selected
        elif self.selected >= self.scroll + LOBBY_MAX_VISIBLE_ROWS:
            self.scroll = self.selected - LOBBY_MAX_VISIBLE_ROWS + 1
        self.scroll = max(
            0,
            min(self.scroll, len(self.entries) - LOBBY_MAX_VISIBLE_ROWS),
        )


def draw_lobby_picker(picker: LobbyPicker, screen: Vec2) -> str | None:
    """Draw the lobby overlay and return a lobby to join, if requested."""
    return picker.frame(screen)


def _configure_style() -> None:
    gui_set_style(GuiControl.DEFAULT, GuiDefaultProperty.TEXT_SIZE, LOBBY_ROW_FONT_SIZE)
    gui_set_style(
        GuiControl.LISTVIEW,
        GuiListViewProperty.LIST_ITEMS_HEIGHT,
        int(LOBBY_ROW_HEIGHT),
    )
    gui_set_style(GuiControl.LISTVIEW, GuiListViewProperty.LIST_ITEMS_SPACING, 0)


def _handle_list_keys(picker: LobbyPicker) -> None:
    if is_key_pressed(KEY_LOBBY_UP):
        picker.move(-1)
    if is_key_pressed(KEY_LOBBY_DOWN):
        picker.move(1)


def _row_labels(entries: list[LobbyEntry]) -> list[str]:
    return [f"{name}  {occupants}/{MAX_OCCUPANTS}" for name, occupants in entries]


def _panel_height(rows: int) -> float:
    fields = len(_FIELD_ORDER)
    return (
        2 * LOBBY_PADDING
        + LOBBY_TITLE_HEIGHT
        + rows * LOBBY_ROW_HEIGHT
        + (fields + 1) * LOBBY_FIELD_GAP
        + fields * LOBBY_FIELD_HEIGHT
        + LOBBY_HELP_HEIGHT
    )


def _panel_rect(screen: Vec2, rows: int) -> Rect:
    size = Vec2(
        min(LOBBY_PANEL_MAX_WIDTH, screen.x - 2 * LOBBY_PADDING),
        _panel_height(rows),
    )
    return Rect((screen - size) / 2, size)


def _frame(picker: LobbyPicker, screen: Vec2) -> _Frame:
    rows = max(1, min(len(picker.entries), LOBBY_MAX_VISIBLE_ROWS))
    return _Frame(_panel_rect(screen, rows), rows)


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
