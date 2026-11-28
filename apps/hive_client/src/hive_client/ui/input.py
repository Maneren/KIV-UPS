"""
Translate mouse events into controller intents.

Hit-testing (pixels -> tiles / palette entries) lives here, in the UI layer.
The controller only ever sees domain coordinates and piece kinds.
"""

from __future__ import annotations

from dataclasses import dataclass

from hive_client.app.controller import GameController
from hive_client.domain.geometry import TilePointer
from hive_client.domain.pieces import PieceKind
from hive_client.ui.geometry import Vec2, contains, pixel_to_tile
from hive_client.ui.layout import BOARD_HEX_SIZE, PALETTE_BOUNDS, PALETTE_PIECES

__all__ = ["MouseEvent", "handle_mouse"]


@dataclass(frozen=True)
class MouseEvent:
    """Mouse state for a single frame."""

    pressed: bool
    released: bool
    position: Vec2


def handle_mouse(
    controller: GameController,
    event: MouseEvent,
    board_center: Vec2,
) -> None:
    """Process one frame of mouse input and update the hover preview."""
    if event.pressed:
        _on_press(controller, event.position, board_center)
    if event.released:
        _on_release(controller, event.position, board_center)

    if controller.state.drag is None:
        _update_hover(controller, event.position, board_center)


def _on_press(controller: GameController, point: Vec2, board_center: Vec2) -> None:
    if (kind := _palette_kind_at(point)) is not None:
        controller.begin_palette_drag(kind)
        return

    if (tile := _tile_at(controller, point, board_center)) is not None:
        controller.begin_board_drag(tile)


def _on_release(controller: GameController, point: Vec2, board_center: Vec2) -> None:
    if controller.state.drag is None:
        return

    tile = _tile_at(controller, point, board_center)
    if tile is not None and controller.drop_on_tile(tile):
        return

    controller.cancel_drag()


def _update_hover(controller: GameController, point: Vec2, board_center: Vec2) -> None:
    if (kind := _palette_kind_at(point)) is not None:
        controller.hover(kind=kind)
        return

    controller.hover(tile=_tile_at(controller, point, board_center))


def _tile_at(
    controller: GameController,
    point: Vec2,
    board_center: Vec2,
) -> TilePointer | None:
    tile = pixel_to_tile(point, board_center, BOARD_HEX_SIZE)
    view = controller.view()
    return tile if tile in view.clickable_tiles else None


def _palette_kind_at(point: Vec2) -> PieceKind | None:
    if not contains(PALETTE_BOUNDS, point):
        return None

    kinds = (kind for kind, rect in PALETTE_PIECES if contains(rect, point))

    return next(kinds, None)
