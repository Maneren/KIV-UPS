"""
Headless tests for the application controller.

These tests intentionally import no raylib modules: the controller and view
model are the UI-independent seam between game rules and rendering.
"""

from collections.abc import Callable

import hive_native
from hive_client.app.controller import GameController
from hive_client.app.view import Hint
from hive_client.domain.game import ORIGIN
from hive_client.domain.geometry import TilePointer
from hive_client.domain.moves import Move
from hive_client.domain.pieces import Piece, PieceKind, Player


def _seated(
    game: hive_native.Game | None = None,
    *,
    local_player: Player = Player.White,
    submit: Callable[[Move], bool] | None = None,
    can_act: Callable[[], bool] = lambda: True,
) -> GameController:
    native = hive_native.Game() if game is None else game
    return GameController(
        native,
        submit or native.submit,
        can_act=can_act,
        local_player=local_player,
    )


def _top(game: hive_native.Game, tile: TilePointer) -> Piece:
    piece = game.top(tile)
    assert piece is not None
    return piece


def _game_with_white_queen_and_black_ant() -> hive_native.Game:
    game = hive_native.Game()
    # ``apply`` is the low-level transition used for setting up fixtures.
    game.apply(Move.place(ORIGIN, PieceKind.Queen))
    game.apply(Move.place(TilePointer(1, 0), PieceKind.Ant))
    return game


def test_opening_placement_only_at_origin() -> None:
    """The opening piece is only accepted at the board centre."""
    controller = _seated()

    assert controller.begin_palette_drag(PieceKind.Queen)
    assert not controller.drop_on_tile(TilePointer(1, 0))
    assert controller.game.stacks() == []

    assert controller.begin_palette_drag(PieceKind.Queen)
    assert controller.drop_on_tile(ORIGIN)
    assert controller.current_player is Player.Black


def test_hover_own_piece_exposes_moves() -> None:
    """Hovering an own movable piece previews its moves."""
    controller = _seated(_game_with_white_queen_and_black_ant())

    controller.hover(tile=ORIGIN)

    assert controller.state.hovered_tile == ORIGIN
    assert controller.state.hover_targets
    view = controller.view()
    assert view.hovered_tile == ORIGIN
    assert view.hover_targets
    assert view.hint is None


def test_hover_own_piece_before_queen_shows_hint() -> None:
    """A piece cannot move before the Queen is placed, so show a hint."""
    game = hive_native.Game()
    game.apply(Move.place(ORIGIN, PieceKind.Ant))
    game.apply(Move.place(TilePointer(1, 0), PieceKind.Ant))
    controller = _seated(game)

    controller.hover(tile=ORIGIN)

    view = controller.view()
    assert not view.hover_targets
    assert view.hint is Hint.NEEDS_QUEEN


def test_hover_opponent_piece_exposes_no_moves() -> None:
    """Hovering a piece that is not the current player's shows no targets."""
    controller = _seated(_game_with_white_queen_and_black_ant())

    controller.hover(tile=TilePointer(1, 0))

    assert not controller.state.hover_targets
    assert not controller.view().hover_targets


def test_hover_palette_exposes_placement_targets() -> None:
    """Hovering a palette piece previews where it could be placed."""
    controller = _seated()

    controller.hover(kind=PieceKind.Ant)

    assert controller.state.hovered_kind == PieceKind.Ant
    assert controller.view().hover_targets == frozenset({ORIGIN})


def test_palette_drag_places_first_piece() -> None:
    """Dragging from the palette can perform the opening placement."""
    controller = _seated()

    assert controller.begin_palette_drag(PieceKind.Queen)
    assert controller.state.drag is not None
    assert controller.state.drag.targets == frozenset({ORIGIN})
    assert controller.drop_on_tile(ORIGIN)

    assert _top(controller.game, ORIGIN).kind is PieceKind.Queen
    assert controller.state.drag is None


def test_palette_drag_rejects_exhausted_piece_kind() -> None:
    """A kind with no supply left cannot start a palette drag."""
    controller = _seated(_game_with_white_queen_and_black_ant())

    assert not controller.begin_palette_drag(PieceKind.Queen)


def test_palette_drag_ignores_illegal_drop() -> None:
    """Dropping outside the legal targets changes nothing."""
    controller = _seated()
    assert controller.begin_palette_drag(PieceKind.Queen)

    assert not controller.drop_on_tile(TilePointer(4, -2))
    assert controller.game.stacks() == []


def test_board_drag_moves_piece() -> None:
    """Dragging an existing piece to a target executes the move."""
    controller = _seated(_game_with_white_queen_and_black_ant())

    assert controller.begin_board_drag(ORIGIN)
    assert controller.state.drag is not None
    target = next(iter(controller.state.drag.targets))
    assert controller.drop_on_tile(target)

    assert controller.current_player is Player.Black
    assert _top(controller.game, target).kind is PieceKind.Queen


def test_view_reports_remaining_pieces_for_current_player() -> None:
    """The view model reports supplies for the player to move."""
    controller = _seated()
    view = controller.view()

    counts = view.remaining
    assert counts[PieceKind.Queen] == 1
    assert counts[PieceKind.Spider] == 2
    assert view.current_player is Player.White
    assert view.palette_player is Player.White


def test_injected_submit_replaces_native_submit() -> None:
    """The controller routes drops through the injected callback."""
    submitted: list[Move] = []
    controller = _seated(submit=lambda move: submitted.append(move) or True)

    assert controller.begin_palette_drag(PieceKind.Queen)
    assert controller.drop_on_tile(ORIGIN)

    assert submitted == [Move.place(ORIGIN, PieceKind.Queen)]
    assert controller.game.stacks() == []


def test_disabled_controller_ignores_input() -> None:
    """A disabled controller rejects hovers and drags but still renders."""
    controller = _seated(can_act=lambda: False)
    controller.hover(kind=PieceKind.Ant)
    assert controller.state.hovered_kind is None
    assert not controller.begin_palette_drag(PieceKind.Queen)
    assert not controller.begin_board_drag(ORIGIN)

    open_gate = [True]
    dragged = _seated(can_act=lambda: open_gate[0])
    assert dragged.begin_palette_drag(PieceKind.Queen)
    open_gate[0] = False
    assert not dragged.drop_on_tile(ORIGIN)
    assert dragged.game.stacks() == []


def test_view_palette_uses_local_player() -> None:
    """The palette reflects the local player even on the opponent's turn."""
    controller = _seated(
        _game_with_white_queen_and_black_ant(),
        local_player=Player.Black,
    )

    view = controller.view()

    assert view.current_player is Player.White
    assert view.palette_player is Player.Black
    assert view.remaining[PieceKind.Ant] == 2


def test_movable_tiles_only_include_current_players_movable_pieces() -> None:
    """Only the on-turn player's top pieces with legal moves are highlighted."""
    controller = _seated(_game_with_white_queen_and_black_ant())

    assert controller.view().movable_tiles == frozenset({ORIGIN})


def test_movable_tiles_hidden_during_opponent_turn() -> None:
    """A networked client does not highlight pieces while the opponent is on turn."""
    controller = _seated(
        _game_with_white_queen_and_black_ant(),
        local_player=Player.Black,
    )

    assert controller.view().movable_tiles == frozenset()


def test_movable_tiles_shown_during_local_turn() -> None:
    """A networked client highlights its own movable pieces on its turn."""
    controller = _seated(
        _game_with_white_queen_and_black_ant(),
        local_player=Player.White,
    )

    assert controller.view().movable_tiles == frozenset({ORIGIN})
