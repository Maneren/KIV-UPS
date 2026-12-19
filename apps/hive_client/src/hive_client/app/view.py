"""Immutable, render-ready presentation snapshots of a client session."""

# The renderer and prompts consume these snapshots and never touch mutable state.

from __future__ import annotations

from collections.abc import Mapping
from dataclasses import dataclass
from enum import Enum, auto

from hive_client.app.session import SessionStatus
from hive_client.domain.game import GameResult
from hive_client.domain.geometry import TilePointer
from hive_client.domain.pieces import Piece, PieceKind, Player

__all__ = ["ClientView", "DragState", "GameView", "Hint", "StackView"]


class Hint(Enum):
    """Why hovering a piece shows no move targets."""

    NEEDS_QUEEN = auto()


@dataclass(frozen=True)
class StackView:
    """A tile and the pieces stacked on it, bottom first."""

    tile: TilePointer
    pieces: tuple[Piece, ...]


@dataclass(frozen=True)
class DragState:
    """A drag in progress, either from the palette or from the board."""

    kind: PieceKind
    owner: Player
    from_tile: TilePointer | None
    targets: frozenset[TilePointer]


@dataclass(frozen=True)
class GameView:
    """Everything the renderer needs for one frame."""

    stacks: tuple[StackView, ...]
    clickable_tiles: frozenset[TilePointer]
    movable_tiles: frozenset[TilePointer]
    current_player: Player
    palette_player: Player
    result: GameResult
    remaining: Mapping[PieceKind, int]
    hovered_tile: TilePointer | None
    hover_targets: frozenset[TilePointer]
    hint: Hint | None
    drag: DragState | None


@dataclass(frozen=True)
class ClientView:
    """Everything the UI needs for one frame, built from one snapshot point."""

    status: SessionStatus
    game: GameView
