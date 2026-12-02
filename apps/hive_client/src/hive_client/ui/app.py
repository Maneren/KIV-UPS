"""raylib window loop for the Hive client."""

from __future__ import annotations

from functools import partial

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

from hive_client.app.network import NetworkGame
from hive_client.app.session import ConnectionState
from hive_client.ui.geometry import PIXEL_ORIGIN, Rect, Vec2
from hive_client.ui.input import MouseEvent, handle_mouse
from hive_client.ui.layout import WINDOW_SIZE
from hive_client.ui.lobby_picker import LobbyPicker, draw_lobby_picker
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

__all__ = ["run"]

WINDOW_TITLE = "Hive Game"
MIN_WINDOW_WIDTH = 480
MIN_WINDOW_HEIGHT = 360
TARGET_FPS = 60
MAX_TYPED_CHARS_PER_FRAME = 16


def run(network: NetworkGame, size: Vec2 = WINDOW_SIZE) -> None:
    """Open the client window and run the render loop for ``network``."""
    _open_window(size)
    picker = LobbyPicker()
    tutorial_visible = True

    while not window_should_close():
        network.poll()

        screen = Vec2(float(get_screen_width()), float(get_screen_height()))
        board_center = Rect(PIXEL_ORIGIN, screen).center
        mouse = _mouse_position()

        if _choosing(network):
            _handle_lobby_picker(network, picker, screen, mouse)
        else:
            if is_key_pressed(KEY_TUTORIAL_TOGGLE):
                tutorial_visible = not tutorial_visible
            handle_mouse(network.controller, _mouse_event(mouse), board_center)

        choosing = _choosing(network)
        if choosing:
            picker.notice = network.session.reject_code

        draw_frame(
            RenderContext(
                view=network.controller.view(),
                size=screen,
                board_center=board_center,
                mouse=mouse,
                tutorial_visible=tutorial_visible,
                status=status_line(network.session_status()),
                overlay=partial(draw_lobby_picker, picker) if choosing else None,
            ),
        )

    close_window()


def _open_window(size: Vec2) -> None:
    set_config_flags(ConfigFlags.FLAG_MSAA_4X_HINT | ConfigFlags.FLAG_WINDOW_RESIZABLE)
    init_window(int(size.x), int(size.y), WINDOW_TITLE)
    set_window_min_size(MIN_WINDOW_WIDTH, MIN_WINDOW_HEIGHT)
    set_target_fps(TARGET_FPS)


def _choosing(network: NetworkGame) -> bool:
    return network.session.state is ConnectionState.CHOOSING


def _handle_lobby_picker(
    network: NetworkGame,
    picker: LobbyPicker,
    screen: Vec2,
    mouse: Vec2,
) -> None:
    picker.update(network.lobbies)

    for _ in range(MAX_TYPED_CHARS_PER_FRAME):
        char = get_char_pressed()
        if char == 0:
            break
        picker.type_char(chr(char))

    if is_key_pressed(KEY_LOBBY_BACKSPACE):
        picker.backspace()
    if is_key_pressed(KEY_LOBBY_UP):
        picker.move(-1)
    if is_key_pressed(KEY_LOBBY_DOWN):
        picker.move(1)
    if is_key_pressed(KEY_LOBBY_REFRESH):
        network.refresh_lobbies()

    chosen = None
    if is_mouse_button_pressed(MouseButton.MOUSE_BUTTON_LEFT):
        chosen = picker.click(mouse, screen)
    if chosen is None and (
        is_key_pressed(KEY_LOBBY_CONFIRM) or is_key_pressed(KEY_LOBBY_CONFIRM_KEYPAD)
    ):
        chosen = picker.chosen()
    if chosen is not None:
        network.select_lobby(chosen)


def _mouse_position() -> Vec2:
    position = get_mouse_position()
    return Vec2(position.x, position.y)


def _mouse_event(mouse: Vec2) -> MouseEvent:
    return MouseEvent(
        pressed=is_mouse_button_pressed(MouseButton.MOUSE_BUTTON_LEFT),
        released=is_mouse_button_released(MouseButton.MOUSE_BUTTON_LEFT),
        position=mouse,
    )
