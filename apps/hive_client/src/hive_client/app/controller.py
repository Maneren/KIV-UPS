"""
UI-agnostic game interaction controller.

The controller translates high-level user intents (``begin_palette_drag``,
``begin_board_drag``, ``drop_on_tile``, ``hover``) into legal moves submitted to
the native :class:`hive_native.Game`.  It contains no raylib, pixel, or windowing
code, so the complete interaction model is testable headlessly.
"""

from __future__ import annotations

import logging
from collections.abc import Callable

import hive_native

from hive_client.app.interaction import (
    InteractionState,
    board_drag,
    build_view,
    drop_move,
    hover_targets,
    is_local_turn,
    palette_drag,
)
from hive_client.app.view import DragState, GameView
from hive_client.domain.geometry import TilePointer
from hive_client.domain.moves import Move
from hive_client.domain.pieces import PieceKind, Player

__all__ = ["GameController"]

_log = logging.getLogger(__name__)


class GameController:
    """Turn UI intents into validated native game mutations."""

    def __init__(
        self,
        game: hive_native.Game,
        submit: Callable[[Move], bool],
        *,
        can_act: Callable[[], bool],
        local_player: Player | None = None,
    ) -> None:
        """Wrap ``game``; drops go through ``submit`` while ``can_act`` holds."""
        self.game = game
        self.state = InteractionState()
        self._submit = submit
        self._can_act = can_act
        self._local_player = local_player

    @property
    def current_player(self) -> Player:
        """Return the player whose turn it is."""
        return self.game.current_player

    @property
    def palette_player(self) -> Player:
        """Return the player whose supply the palette shows."""
        if self._local_player is None:
            return self.current_player
        return self._local_player

    @property
    def local_player(self) -> Player | None:
        """Return the seat this client plays, or None before a game starts."""
        return self._local_player

    def set_local_player(self, player: Player | None) -> None:
        """Assign the seat this client plays."""
        self._local_player = player

    def replace_game(self, game: hive_native.Game) -> None:
        """Swap in ``game``, for example when a rejected move is rolled back."""
        self.game = game

    def accepts_input(self) -> bool:
        """Return whether the local player may act right now."""
        return self._can_act() and is_local_turn(self.game, self._local_player)

    def hover(
        self,
        *,
        tile: TilePointer | None = None,
        kind: PieceKind | None = None,
    ) -> None:
        """Preview legal targets for the piece under the cursor."""
        if not self.accepts_input():
            return
        if (tile, kind) == (self.state.hovered_tile, self.state.hovered_kind):
            return

        self.state.hovered_tile = tile
        self.state.hovered_kind = kind
        self.state.hover_targets = hover_targets(self.game, tile, kind)

    def begin_palette_drag(self, kind: PieceKind) -> bool:
        """Start dragging a fresh ``kind`` piece from the palette."""
        drag = palette_drag(self.game, kind) if self.accepts_input() else None
        return self._start_drag(drag)

    def begin_board_drag(self, tile: TilePointer) -> bool:
        """Start dragging an existing piece from ``tile``."""
        movable = frozenset(self.game.movable_tiles())
        drag = board_drag(self.game, tile, movable) if self.accepts_input() else None
        return self._start_drag(drag)

    def drop_on_tile(self, tile: TilePointer) -> bool:
        """Complete the active drag on ``tile`` and return whether it moved."""
        drag = self.state.drag
        if not self.accepts_input() or drag is None:
            _log.debug("drop ignored on %s (input closed or no drag)", tile)
            return False

        move = drop_move(drag, tile)
        applied = tile in drag.targets and self._submit(move)
        _log.debug("drop %s on %s accepted=%s", drag.kind.name, tile, applied)
        self.cancel_drag()
        if applied:
            self.state.clear_hover()
        return applied

    def cancel_drag(self) -> None:
        """Abandon the active drag."""
        self.state.drag = None

    def view(self) -> GameView:
        """Build an immutable snapshot for the renderer."""
        return build_view(
            self.game,
            self.state,
            palette_player=self.palette_player,
            local_turn=is_local_turn(self.game, self._local_player),
        )

    def _start_drag(self, drag: DragState | None) -> bool:
        if drag is None:
            _log.debug("drag rejected")
            return False
        _log.debug(
            "drag started: %s from %s with %d target(s)",
            drag.kind.name,
            drag.from_tile,
            len(drag.targets),
        )
        self.state.drag = drag
        return True
