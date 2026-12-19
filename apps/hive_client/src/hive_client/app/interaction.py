"""Pure interaction rules: hover previews, drag starts, and the render snapshot."""

from __future__ import annotations

from dataclasses import dataclass, field
from types import MappingProxyType

import hive_native

from hive_client.app.view import DragState, GameView, Hint, StackView
from hive_client.domain.geometry import TilePointer
from hive_client.domain.moves import Move
from hive_client.domain.pieces import PieceKind, Player

__all__ = [
    "InteractionState",
    "board_drag",
    "build_game_view",
    "drop_move",
    "hover_hint",
    "hover_targets",
    "is_local_turn",
    "palette_drag",
]


@dataclass
class InteractionState:
    """Transient hover and drag state owned by the controller."""

    hovered_tile: TilePointer | None = None
    hovered_kind: PieceKind | None = None
    hover_targets: frozenset[TilePointer] = field(default_factory=frozenset)
    drag: DragState | None = None

    def clear_hover(self) -> None:
        """Forget the hovered tile, piece kind, and their targets."""
        self.hovered_tile = None
        self.hovered_kind = None
        self.hover_targets = frozenset()


def is_local_turn(game: hive_native.Game, local_player: Player | None) -> bool:
    """Return whether this client holds a seat and that seat is to move."""
    return local_player is not None and game.current_player is local_player


def placement_targets(game: hive_native.Game) -> frozenset[TilePointer]:
    """Return every tile where the next placement is legal."""
    return frozenset(game.placement_targets())


def move_targets(game: hive_native.Game, tile: TilePointer) -> frozenset[TilePointer]:
    """Return the tiles a piece on ``tile`` can slide or hop to."""
    return frozenset(
        move.to_tile for move in game.moves_from(tile) if not move.is_placement
    )


def hover_targets(
    game: hive_native.Game,
    tile: TilePointer | None,
    kind: PieceKind | None,
) -> frozenset[TilePointer]:
    """Return the legal targets to preview for a hovered tile or palette kind."""
    if kind is not None:
        return placement_targets(game) if game.can_place(kind) else frozenset()
    return move_targets(game, tile) if tile is not None else frozenset()


def hover_hint(game: hive_native.Game, tile: TilePointer | None) -> Hint | None:
    """Explain why a hovered piece of the side to move cannot move yet."""
    if tile is None:
        return None
    top = game.top(tile)
    if top is None or top.owner is not game.current_player:
        return None
    if game.has_placed_queen(game.current_player):
        return None
    return Hint.NEEDS_QUEEN


def palette_drag(game: hive_native.Game, kind: PieceKind) -> DragState | None:
    """Return a drag of a fresh ``kind`` piece, or None when none is left."""
    if not game.can_place(kind):
        return None
    return DragState(
        kind=kind,
        owner=game.current_player,
        from_tile=None,
        targets=placement_targets(game),
    )


def board_drag(
    game: hive_native.Game,
    tile: TilePointer,
    movable: frozenset[TilePointer],
) -> DragState | None:
    """Return a drag of the piece on ``tile``, or None when it cannot move."""
    top = game.top(tile)
    if top is None or tile not in movable:
        return None
    return DragState(
        kind=top.kind,
        owner=top.owner,
        from_tile=tile,
        targets=move_targets(game, tile),
    )


def drop_move(drag: DragState, tile: TilePointer) -> Move:
    """Return the move that completes ``drag`` on ``tile``."""
    if drag.from_tile is None:
        return Move.place(tile, drag.kind)
    return Move.move(drag.from_tile, tile, drag.kind)


def build_game_view(
    game: hive_native.Game,
    state: InteractionState,
    *,
    palette_player: Player,
    local_turn: bool,
) -> GameView:
    """Build the immutable game view for one frame."""
    drag = state.drag
    # A drag already shows its own targets; suppress the hover preview.
    hovered_tile = None if drag is not None else state.hovered_tile
    hover = frozenset() if drag is not None else state.hover_targets
    return GameView(
        stacks=tuple(
            StackView(tile=tile, pieces=tuple(pieces)) for tile, pieces in game.stacks()
        ),
        clickable_tiles=frozenset(game.clickable_tiles()),
        movable_tiles=frozenset(game.movable_tiles()) if local_turn else frozenset(),
        current_player=game.current_player,
        palette_player=palette_player,
        result=game.result,
        remaining=MappingProxyType(game.remaining(palette_player)),
        hovered_tile=hovered_tile,
        hover_targets=hover,
        hint=hover_hint(game, hovered_tile),
        drag=drag,
    )
