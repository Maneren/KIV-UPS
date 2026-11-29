"""raylib window loop for the Hive client."""

from __future__ import annotations

from pyray import (
    ConfigFlags,
    MouseButton,
    close_window,
    get_char_pressed,
    get_mouse_position,
    get_screen_height,
    get_screen_width,
    init_window,
    is_key_pressed,
    is_mouse_button_pressed,
    is_mouse_button_released,
    set_config_flags,
    set_target_fps,
    set_window_min_size,
    window_should_close,
)

from hive_client.app.controller import GameController
from hive_client.app.network import ConnectionState, NetworkGame
from hive_client.ui.geometry import PIXEL_ORIGIN, Rect, Vec2
from hive_client.ui.input import MouseEvent, handle_mouse
from hive_client.ui.layout import WINDOW_SIZE
from hive_client.ui.lobby_picker import LobbyPicker
from hive_client.ui.renderer import RenderContext, draw_frame
from hive_client.ui.status import status_line
from hive_client.ui.theme import (
    KEY_LOBBY_BACKSPACE,
    KEY_LOBBY_CONFIRM,
    KEY_LOBBY_CONFIRM_KEYPAD,
    KEY_LOBBY_DOWN,
    KEY_LOBBY_REFRESH,
    KEY_LOBBY_UP,
    KEY_TUTORIAL_TOGGLE,
)

__all__ = ["HiveGUI", "run"]

WINDOW_TITLE = "Hive Game"
MIN_WINDOW_WIDTH = 480
MIN_WINDOW_HEIGHT = 360
TARGET_FPS = 60
MAX_TYPED_CHARS_PER_FRAME = 16


class HiveGUI:
    """Owns a controller and drives the raylib render loop."""

    def __init__(
        self,
        size: Vec2 = WINDOW_SIZE,
        network: NetworkGame | None = None,
    ) -> None:
        """Create the window configuration and wire up the MVC pieces."""
        self.size = size
        self.network = network
        self.controller = (
            network.controller if network is not None else GameController()
        )
        self.lobby_picker = LobbyPicker()
        self.tutorial_visible = True

    def run(self) -> None:
        """Open the client window and run the render loop."""
        set_config_flags(
            ConfigFlags.FLAG_MSAA_4X_HINT | ConfigFlags.FLAG_WINDOW_RESIZABLE,
        )
        init_window(int(self.size.x), int(self.size.y), WINDOW_TITLE)
        set_window_min_size(MIN_WINDOW_WIDTH, MIN_WINDOW_HEIGHT)
        set_target_fps(TARGET_FPS)

        while not window_should_close():
            if self.network is not None:
                self.network.poll()
            else:
                self.controller.advance()

            size = Vec2(float(get_screen_width()), float(get_screen_height()))
            board_center = Rect(PIXEL_ORIGIN, size).center
            mouse = _mouse_position()

            if self._choosing_lobby():
                self._handle_lobby_picker(size, mouse)
            else:
                if is_key_pressed(KEY_TUTORIAL_TOGGLE):
                    self.tutorial_visible = not self.tutorial_visible

                handle_mouse(
                    self.controller,
                    MouseEvent(
                        pressed=is_mouse_button_pressed(MouseButton.MOUSE_BUTTON_LEFT),
                        released=is_mouse_button_released(
                            MouseButton.MOUSE_BUTTON_LEFT,
                        ),
                        position=mouse,
                    ),
                    board_center,
                )

            choosing = self._choosing_lobby()
            if choosing and self.network is not None:
                self.lobby_picker.notice = self.network.reject_code

            draw_frame(
                RenderContext(
                    view=self.controller.view(),
                    size=size,
                    board_center=board_center,
                    mouse=mouse,
                    tutorial_visible=self.tutorial_visible,
                    status=(
                        status_line(self.network.session_status())
                        if self.network is not None
                        else None
                    ),
                    overlay=self.lobby_picker.draw if choosing else None,
                ),
            )

        close_window()

    def _choosing_lobby(self) -> bool:
        return (
            self.network is not None and self.network.state is ConnectionState.CHOOSING
        )

    def _handle_lobby_picker(self, size: Vec2, mouse: Vec2) -> None:
        network = self.network
        if network is None:
            return

        self.lobby_picker.update(network.lobbies)

        for _ in range(MAX_TYPED_CHARS_PER_FRAME):
            char = get_char_pressed()
            if char == 0:
                break
            self.lobby_picker.type_char(chr(char))

        if is_key_pressed(KEY_LOBBY_BACKSPACE):
            self.lobby_picker.backspace()
        if is_key_pressed(KEY_LOBBY_UP):
            self.lobby_picker.move(-1)
        if is_key_pressed(KEY_LOBBY_DOWN):
            self.lobby_picker.move(1)
        if is_key_pressed(KEY_LOBBY_REFRESH):
            network.refresh_lobbies()

        chosen = self.lobby_picker.click(mouse, size)
        if chosen is None and (
            is_key_pressed(KEY_LOBBY_CONFIRM)
            or is_key_pressed(KEY_LOBBY_CONFIRM_KEYPAD)
        ):
            chosen = self.lobby_picker.chosen()
        if chosen is not None:
            network.select_lobby(chosen)


def _mouse_position() -> Vec2:
    position = get_mouse_position()
    return Vec2(position.x, position.y)


def run(
    network: NetworkGame | None = None,
    size: Vec2 = WINDOW_SIZE,
) -> None:
    """
    Open the client window and run the render loop.

    Without ``network`` the GUI runs in local hot-seat mode.
    """
    HiveGUI(size, network=network).run()
