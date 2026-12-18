"""Players, piece kinds, and pieces."""

from __future__ import annotations

from enum import IntEnum
from typing import NamedTuple

__all__ = ["PIECE_KINDS", "PIECE_LETTERS", "Piece", "PieceKind", "Player"]


class Player(IntEnum):
    """Player colour: White moves first, Black second."""

    Black = 0
    White = 1

    def __repr__(self) -> str:
        """Return a readable enum reference for logs."""
        return f"{type(self).__name__}.{self.name}"


class PieceKind(IntEnum):
    """Kind of Hive piece."""

    Queen = 0
    Spider = 1
    Beetle = 2
    Grasshopper = 3
    Ant = 4

    def __repr__(self) -> str:
        """Return a readable enum reference for logs."""
        return f"{type(self).__name__}.{self.name}"


#: Stable display/iteration order used by palettes and UI lists.
PIECE_KINDS: tuple[PieceKind, ...] = (
    PieceKind.Queen,
    PieceKind.Spider,
    PieceKind.Beetle,
    PieceKind.Grasshopper,
    PieceKind.Ant,
)


#: Single-letter display and wire code; uppercase for White, lowercase for Black.
PIECE_LETTERS: dict[PieceKind, str] = {
    PieceKind.Queen: "Q",
    PieceKind.Spider: "S",
    PieceKind.Ant: "A",
    PieceKind.Beetle: "B",
    PieceKind.Grasshopper: "G",
}


class Piece(NamedTuple):
    """A piece on the board: kind plus owning player."""

    kind: PieceKind
    owner: Player
