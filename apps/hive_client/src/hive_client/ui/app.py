"""raylib window loop for the Hive client."""

from __future__ import annotations

from dataclasses import dataclass, field

from pyray import (
    ConfigFlags,
    MouseButton,
    close_window,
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
from hive_client.app.session import ConnectionState, SessionStatus
from hive_client.ui.end_prompt import EndAction, draw_end_prompt
from hive_client.ui.geometry import PIXEL_ORIGIN, Rect, Vec2
from hive_client.ui.input import MouseEvent, handle_mouse
from hive_client.ui.layout import WINDOW_SIZE
from hive_client.ui.lobby_picker import LobbyPicker, draw_lobby_picker
from hive_client.ui.renderer import RenderContext, draw_frame
from hive_client.ui.status import status_line
from hive_client.ui.theme import KEY_TUTORIAL_TOGGLE

__all__ = ["run"]

WINDOW_TITLE = "Hive Game"
MIN_WINDOW_WIDTH = 480
MIN_WINDOW_HEIGHT = 360
TARGET_FPS = 60


@dataclass
class _Overlay:
    """Draws the modal picker or end prompt and remembers the chosen action."""

    picker: LobbyPicker
    status: SessionStatus
    choosing: bool
    ended: bool
    chosen: str | None = field(default=None)
    end_action: EndAction | None = field(default=None)

    def draw(self, screen: Vec2) -> None:
        if self.choosing:
            self.chosen = draw_lobby_picker(self.picker, screen)
        elif self.ended:
            self.end_action = draw_end_prompt(self.status, screen)


def run(network: NetworkGame, size: Vec2 = WINDOW_SIZE) -> None:
    """Open the client window and run the render loop for ``network``."""
    _open_window(size)
    picker = LobbyPicker(network.nick)
    tutorial_visible = True

    while not window_should_close():
        network.poll()

        screen = Vec2(float(get_screen_width()), float(get_screen_height()))
        board_center = Rect(PIXEL_ORIGIN, screen).center
        mouse = _mouse_position()
        choosing = _choosing(network)
        ended = _ended(network)
        tutorial_visible = _handle_input(
            network,
            picker,
            tutorial_visible=tutorial_visible,
            choosing=choosing,
            ended=ended,
            mouse=mouse,
            board_center=board_center,
        )

        session_status = network.session_status()
        overlay = _Overlay(
            picker=picker,
            status=session_status,
            choosing=choosing,
            ended=ended,
        )

        draw_frame(
            RenderContext(
                view=network.controller.view(),
                size=screen,
                board_center=board_center,
                mouse=mouse,
                tutorial_visible=tutorial_visible,
                status=status_line(session_status),
                overlay=overlay.draw if choosing or ended else None,
            ),
        )

        _apply_overlay(network, picker, overlay)

    close_window()


def _handle_input(  # noqa: PLR0913
    network: NetworkGame,
    picker: LobbyPicker,
    *,
    tutorial_visible: bool,
    choosing: bool,
    ended: bool,
    mouse: Vec2,
    board_center: Vec2,
) -> bool:
    if choosing:
        picker.update(network.lobbies)
        picker.notice = network.session.reject_code
        return tutorial_visible

    if ended:
        return tutorial_visible

    if is_key_pressed(KEY_TUTORIAL_TOGGLE):
        tutorial_visible = not tutorial_visible
    handle_mouse(network.controller, _mouse_event(mouse), board_center)
    return tutorial_visible


def _apply_overlay(
    network: NetworkGame,
    picker: LobbyPicker,
    overlay: _Overlay,
) -> None:
    if overlay.choosing:
        if picker.consume_refresh():
            network.refresh_lobbies()
        if overlay.chosen is not None:
            network.select_lobby(overlay.chosen, nick=picker.nick)
    elif overlay.end_action is EndAction.REMATCH:
        network.vote_rematch()
    elif overlay.end_action is EndAction.LOBBY:
        network.return_to_lobby_selector()


def _open_window(size: Vec2) -> None:
    set_config_flags(ConfigFlags.FLAG_MSAA_4X_HINT | ConfigFlags.FLAG_WINDOW_RESIZABLE)
    init_window(int(size.x), int(size.y), WINDOW_TITLE)
    set_window_min_size(MIN_WINDOW_WIDTH, MIN_WINDOW_HEIGHT)
    set_target_fps(TARGET_FPS)


def _choosing(network: NetworkGame) -> bool:
    return network.session.state is ConnectionState.CHOOSING


def _ended(network: NetworkGame) -> bool:
    return network.session.state in (
        ConnectionState.FINISHED,
        ConnectionState.ERROR,
    )


def _mouse_position() -> Vec2:
    position = get_mouse_position()
    return Vec2(position.x, position.y)


def _mouse_event(mouse: Vec2) -> MouseEvent:
    return MouseEvent(
        pressed=is_mouse_button_pressed(MouseButton.MOUSE_BUTTON_LEFT),
        released=is_mouse_button_released(MouseButton.MOUSE_BUTTON_LEFT),
        position=mouse,
    )
