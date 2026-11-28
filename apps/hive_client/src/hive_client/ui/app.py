"""raylib window loop for the Hive client."""

from __future__ import annotations

from pyray import (
    ConfigFlags,
    KeyboardKey,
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
    window_should_close,
)

from hive_client.app.controller import GameController
from hive_client.app.network import ConnectionState, NetworkGame
from hive_client.ui.input import MouseEvent, MouseRouter
from hive_client.ui.lobby_picker import LobbyPicker
from hive_client.ui.renderer import HexRenderer, RenderContext
from hive_client.ui.theme import TUTORIAL_TOGGLE_KEY

__all__ = ["HiveGUI", "run"]


class HiveGUI:
    """Owns a controller and drives the raylib render loop."""

    def __init__(
        self,
        width: int = 800,
        height: int = 600,
        network: NetworkGame | None = None,
    ) -> None:
        """Create the window configuration and wire up the MVC pieces."""
        self.width = width
        self.height = height
        self.network = network
        self.controller = (
            network.controller if network is not None else GameController()
        )
        self.renderer = HexRenderer()
        self.mouse_router = MouseRouter(self.controller)
        self.lobby_picker = LobbyPicker()
        self.tutorial_visible = True

    def run(self) -> None:
        """Open the client window and run the render loop."""
        set_config_flags(
            ConfigFlags.FLAG_MSAA_4X_HINT | ConfigFlags.FLAG_WINDOW_RESIZABLE,
        )
        init_window(self.width, self.height, "Hive Game")
        set_target_fps(60)

        while not window_should_close():
            if self.network is not None:
                self.network.poll()
            else:
                self.controller.advance()

            width = float(get_screen_width())
            height = float(get_screen_height())
            center = (width * 0.5, height * 0.5)

            mouse = get_mouse_position()
            if self._choosing_lobby():
                self._handle_lobby_picker(width, height, (mouse.x, mouse.y))
            else:
                if is_key_pressed(TUTORIAL_TOGGLE_KEY):
                    self.tutorial_visible = not self.tutorial_visible

                event = MouseEvent(
                    pressed=is_mouse_button_pressed(MouseButton.MOUSE_BUTTON_LEFT),
                    released=is_mouse_button_released(MouseButton.MOUSE_BUTTON_LEFT),
                    position=(mouse.x, mouse.y),
                )
                self.mouse_router.handle(event, center)

            choosing = self._choosing_lobby()
            if choosing and self.network is not None:
                self.lobby_picker.notice = self.network.reject_code

            self.renderer.draw(
                RenderContext(
                    view=self.controller.view(),
                    width=width,
                    height=height,
                    center=center,
                    mouse=(mouse.x, mouse.y),
                    tutorial_visible=self.tutorial_visible,
                    status=(
                        self.network.status_text if self.network is not None else None
                    ),
                    overlay=self.lobby_picker.draw if choosing else None,
                ),
            )

        if self.network is not None:
            self.network.close()
        close_window()

    def _choosing_lobby(self) -> bool:
        return (
            self.network is not None and self.network.state is ConnectionState.CHOOSING
        )

    def _handle_lobby_picker(
        self, width: float, height: float, position: tuple[float, float]
    ) -> None:
        network = self.network
        if network is None:
            return

        self.lobby_picker.update(network.lobbies)

        for _ in range(16):
            char = get_char_pressed()
            if char == 0:
                break
            self.lobby_picker.type_char(chr(char))

        if is_key_pressed(KeyboardKey.KEY_BACKSPACE):
            self.lobby_picker.backspace()
        if is_key_pressed(KeyboardKey.KEY_UP):
            self.lobby_picker.move(-1)
        if is_key_pressed(KeyboardKey.KEY_DOWN):
            self.lobby_picker.move(1)
        if is_key_pressed(KeyboardKey.KEY_R):
            network.refresh_lobbies()

        chosen = self.lobby_picker.click(position, width, height)
        if chosen is None and (
            is_key_pressed(KeyboardKey.KEY_ENTER)
            or is_key_pressed(KeyboardKey.KEY_KP_ENTER)
        ):
            chosen = self.lobby_picker.chosen()
        if chosen is not None:
            network.select_lobby(chosen)


def run(
    network: NetworkGame | None = None,
    width: int = 800,
    height: int = 600,
) -> None:
    """
    Open the client window and run the render loop.

    Without ``network`` the GUI runs in local hot-seat mode.
    """
    HiveGUI(width, height, network=network).run()
