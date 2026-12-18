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
from hive_client.domain.endpoint import format_endpoint
from hive_client.ui.draw import configure_gui_style
from hive_client.ui.end_prompt import EndAction, draw_end_prompt
from hive_client.ui.forfeit_prompt import ForfeitAction, draw_forfeit_control
from hive_client.ui.geometry import PIXEL_ORIGIN, Rect, Vec2
from hive_client.ui.input import MouseEvent, handle_mouse
from hive_client.ui.layout import WINDOW_SIZE
from hive_client.ui.lobby_picker import LobbyPicker, PickerAction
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
    """Draws the active overlay and remembers the chosen action."""

    picker: LobbyPicker
    status: SessionStatus
    state: ConnectionState
    forfeit_confirming: bool
    chosen: str | None = field(default=None)
    end_action: EndAction | None = field(default=None)
    forfeit_action: ForfeitAction | None = field(default=None)

    def draw(self, screen: Vec2) -> None:
        match self.state:
            case ConnectionState.CHOOSING:
                self.chosen = self.picker.frame(screen)
            case ConnectionState.FINISHED | ConnectionState.ERROR:
                self.end_action = draw_end_prompt(self.status, screen)
            case ConnectionState.PLAYING:
                self.forfeit_action = draw_forfeit_control(
                    confirming=self.forfeit_confirming, screen=screen
                )

    @property
    def active(self) -> bool:
        """Return whether any overlay is drawn in the current state."""
        return self.state in (
            ConnectionState.CHOOSING,
            ConnectionState.FINISHED,
            ConnectionState.ERROR,
            ConnectionState.PLAYING,
        )


def run(
    network: NetworkGame,
    size: Vec2 = WINDOW_SIZE,
    *,
    lobby: str | None = None,
) -> None:
    """Open the client window and run the render loop for ``network``."""
    _open_window(size)
    picker = LobbyPicker(
        network.nick,
        address=format_endpoint(*network.address),
        lobby=lobby or network.session.lobby or "",
    )
    tutorial_visible = True
    forfeit_confirming = False

    while not window_should_close():
        network.poll()

        screen = Vec2(float(get_screen_width()), float(get_screen_height()))
        board_center = Rect(PIXEL_ORIGIN, screen).center
        mouse = _mouse_position()
        state = network.session.state
        tutorial_visible = _handle_input(
            network,
            picker,
            tutorial_visible=tutorial_visible,
            state=state,
            mouse=mouse,
            board_center=board_center,
        )

        session_status = network.session_status()
        overlay = _Overlay(
            picker=picker,
            status=session_status,
            state=state,
            forfeit_confirming=forfeit_confirming,
        )

        draw_frame(
            RenderContext(
                view=network.controller.view(),
                size=screen,
                board_center=board_center,
                mouse=mouse,
                tutorial_visible=tutorial_visible,
                status=status_line(session_status),
                overlay=overlay.draw if overlay.active else None,
            ),
        )

        forfeit_confirming = _apply_overlay(
            network, picker, overlay, forfeit_confirming=forfeit_confirming
        )

    close_window()


def _handle_input(  # noqa: PLR0913
    network: NetworkGame,
    picker: LobbyPicker,
    *,
    tutorial_visible: bool,
    state: ConnectionState,
    mouse: Vec2,
    board_center: Vec2,
) -> bool:
    if state is ConnectionState.CHOOSING:
        picker.sync(
            network.lobbies,
            notice=(
                network.session.reject_code
                or network.session.error
                or picker.action_error
            ),
            connected=network.connected and picker.endpoint == network.address,
        )
        return tutorial_visible

    if state in (ConnectionState.FINISHED, ConnectionState.ERROR):
        return tutorial_visible

    if is_key_pressed(KEY_TUTORIAL_TOGGLE):
        tutorial_visible = not tutorial_visible
    handle_mouse(network.controller, _mouse_event(mouse), board_center)
    return tutorial_visible


def _apply_overlay(
    network: NetworkGame,
    picker: LobbyPicker,
    overlay: _Overlay,
    *,
    forfeit_confirming: bool,
) -> bool:
    match overlay.state:
        case ConnectionState.CHOOSING:
            return _apply_choosing(network, picker, overlay)
        case ConnectionState.FINISHED | ConnectionState.ERROR:
            _apply_end(network, overlay)
            return False
        case ConnectionState.PLAYING:
            return _apply_forfeit(network, overlay, confirming=forfeit_confirming)
        case _:
            return forfeit_confirming


def _apply_choosing(
    network: NetworkGame,
    picker: LobbyPicker,
    overlay: _Overlay,
) -> bool:
    action = picker.take_action()
    if action is PickerAction.REFRESH:
        picker.set_action_error(None)
        network.refresh_lobbies()

    chosen = overlay.chosen
    needs_connect = not network.connected or picker.endpoint != network.address
    if action is PickerAction.CONNECT or (chosen is not None and needs_connect):
        endpoint = picker.endpoint
        if endpoint is None:
            picker.set_action_error("Enter a valid server as host:port")
            return False
        picker.set_action_error(None)
        if not network.connect_to(*endpoint):
            return False
        if chosen is None:
            return False

    if chosen is not None:
        picker.set_action_error(None)
        network.select_lobby(chosen, nick=picker.nick)
    return False


def _apply_end(network: NetworkGame, overlay: _Overlay) -> None:
    if overlay.end_action is EndAction.REMATCH:
        network.vote_rematch()
    elif overlay.end_action is EndAction.LOBBY:
        network.return_to_lobby_selector()


def _apply_forfeit(
    network: NetworkGame,
    overlay: _Overlay,
    *,
    confirming: bool,
) -> bool:
    if overlay.forfeit_action is ForfeitAction.OPEN:
        return True
    if overlay.forfeit_action is ForfeitAction.CANCEL:
        return False
    if overlay.forfeit_action is ForfeitAction.CONFIRM:
        network.forfeit()
        return False
    return confirming


def _open_window(size: Vec2) -> None:
    set_config_flags(ConfigFlags.FLAG_MSAA_4X_HINT | ConfigFlags.FLAG_WINDOW_RESIZABLE)
    init_window(int(size.x), int(size.y), WINDOW_TITLE)
    set_window_min_size(MIN_WINDOW_WIDTH, MIN_WINDOW_HEIGHT)
    set_target_fps(TARGET_FPS)
    configure_gui_style()


def _mouse_position() -> Vec2:
    position = get_mouse_position()
    return Vec2(position.x, position.y)


def _mouse_event(mouse: Vec2) -> MouseEvent:
    return MouseEvent(
        pressed=is_mouse_button_pressed(MouseButton.MOUSE_BUTTON_LEFT),
        released=is_mouse_button_released(MouseButton.MOUSE_BUTTON_LEFT),
        position=mouse,
    )
