"""Headless tests for mouse-to-intent routing (raylib is not imported)."""

import hive_native
from hive_client.app.controller import GameController
from hive_client.domain.game import ORIGIN
from hive_client.domain.geometry import TilePointer
from hive_client.domain.moves import Move
from hive_client.domain.pieces import Piece, PieceKind, Player
from hive_client.ui.geometry import Vec2, hex_to_pixel
from hive_client.ui.input import MouseEvent, handle_mouse
from hive_client.ui.layout import BOARD_HEX_SIZE, PALETTE_PIECES

CENTER = Vec2(400.0, 300.0)


def _seated(game: hive_native.Game | None = None) -> GameController:
    native = hive_native.Game() if game is None else game
    return GameController(
        native,
        native.submit,
        can_act=lambda: True,
        local_player=Player.White,
    )


def _top(game: hive_native.Game, tile: TilePointer) -> Piece:
    piece = game.top(tile)
    assert piece is not None
    return piece


def _game_with_white_queen_and_black_ant() -> hive_native.Game:
    game = hive_native.Game()
    game.apply(Move.place(ORIGIN, PieceKind.Queen))
    game.apply(Move.place(TilePointer(1, 0), PieceKind.Ant))
    return game


def _press(controller: GameController, point: Vec2) -> None:
    handle_mouse(
        controller, MouseEvent(pressed=True, released=False, position=point), CENTER
    )


def _release(controller: GameController, point: Vec2) -> None:
    handle_mouse(
        controller, MouseEvent(pressed=False, released=True, position=point), CENTER
    )


def _move(controller: GameController, point: Vec2) -> None:
    handle_mouse(
        controller, MouseEvent(pressed=False, released=False, position=point), CENTER
    )


def _drag(controller: GameController, start: Vec2, end: Vec2) -> None:
    _press(controller, start)
    _release(controller, end)


def _palette_point(kind: PieceKind) -> Vec2:
    rect = next(rect for palette_kind, rect in PALETTE_PIECES if palette_kind is kind)
    return rect.center


def test_palette_drag_places_opening_piece() -> None:
    """Dragging a palette piece to the centre performs the opening placement."""
    controller = _seated()
    _drag(
        controller,
        _palette_point(PieceKind.Queen),
        hex_to_pixel(ORIGIN, CENTER, BOARD_HEX_SIZE),
    )

    assert _top(controller.game, ORIGIN).kind is PieceKind.Queen
    assert controller.current_player is Player.Black
    assert controller.state.drag is None


def test_click_without_drag_does_not_place_piece() -> None:
    """A press/release without moving off the tile places nothing."""
    controller = _seated()
    _drag(
        controller,
        hex_to_pixel(ORIGIN, CENTER, BOARD_HEX_SIZE),
        hex_to_pixel(ORIGIN, CENTER, BOARD_HEX_SIZE),
    )

    assert controller.game.stacks() == []
    assert controller.state.drag is None


def test_board_drag_moves_piece() -> None:
    """Dragging a piece to a target executes the move."""
    controller = _seated(_game_with_white_queen_and_black_ant())
    _press(controller, hex_to_pixel(ORIGIN, CENTER, BOARD_HEX_SIZE))
    drag = controller.state.drag
    assert drag is not None
    target = next(iter(drag.targets))
    _release(controller, hex_to_pixel(target, CENTER, BOARD_HEX_SIZE))

    assert controller.current_player is Player.Black
    assert _top(controller.game, target).kind is PieceKind.Queen
    assert controller.state.drag is None


def test_hover_over_own_piece_exposes_targets() -> None:
    """Hovering an own piece previews its legal moves without clicking."""
    controller = _seated(_game_with_white_queen_and_black_ant())
    _move(controller, hex_to_pixel(ORIGIN, CENTER, BOARD_HEX_SIZE))

    assert controller.state.hovered_tile == ORIGIN
    assert controller.view().hover_targets


def test_hover_before_queen_shows_hint() -> None:
    """Hovering a movable piece without a Queen explains why it is blocked."""
    game = hive_native.Game()
    game.apply(Move.place(ORIGIN, PieceKind.Ant))
    game.apply(Move.place(TilePointer(1, 0), PieceKind.Ant))
    controller = _seated(game)
    _move(controller, hex_to_pixel(ORIGIN, CENTER, BOARD_HEX_SIZE))

    assert controller.view().hint is not None
    assert not controller.view().hover_targets


def test_hover_over_palette_exposes_placement_targets() -> None:
    """Hovering a palette piece previews its placement tiles."""
    controller = _seated()
    _move(controller, _palette_point(PieceKind.Ant))

    assert controller.state.hovered_kind is PieceKind.Ant
    assert controller.view().hover_targets == frozenset({ORIGIN})


def test_hover_in_palette_gap_is_ignored() -> None:
    """Hovering the gap between palette tiles must not crash."""
    controller = _seated()
    _kind, first = PALETTE_PIECES[0]
    gap_point = Vec2(first.pos.x + 4, first.pos.y + first.size.y + 2)

    _move(controller, gap_point)

    assert not controller.view().hover_targets


def test_hover_far_from_hive_is_ignored() -> None:
    """Hovering outside the playable area neither previews nor changes anything."""
    controller = _seated(_game_with_white_queen_and_black_ant())
    _move(controller, hex_to_pixel(TilePointer(20, -10), CENTER, BOARD_HEX_SIZE))

    assert not controller.view().hover_targets
    assert controller.current_player is Player.White
