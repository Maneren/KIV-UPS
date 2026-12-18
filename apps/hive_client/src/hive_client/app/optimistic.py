"""Optimistic local moves: applied at once, then confirmed or rolled back."""

from __future__ import annotations

from dataclasses import dataclass, field

import hive_native

from hive_client.domain.moves import Move

__all__ = ["MoveSync", "PendingMove"]


@dataclass(frozen=True)
class PendingMove:
    """A local move awaiting the server's echo, with the state to roll back to."""

    move: Move
    snapshot: hive_native.Game


def _apply(game: hive_native.Game, move: Move) -> None:
    game.apply(move)
    # Both clients apply the same rule to the same position, so the turn stays
    # in sync without a PASS message on the wire.
    game.pass_if_stuck()


@dataclass
class MoveSync:
    """Tracks one unconfirmed local move and the remote moves queued behind it."""

    pending: PendingMove | None = None
    deferred: list[Move] = field(default_factory=list)

    @property
    def awaiting_confirmation(self) -> bool:
        """Return whether a local move is waiting for the server."""
        return self.pending is not None

    def reset(self) -> None:
        """Forget any pending move and queued remote moves."""
        self.pending = None
        self.deferred.clear()

    def discard_deferred(self) -> None:
        """Drop queued remote moves that a server snapshot will supersede."""
        self.deferred.clear()

    def submit(self, game: hive_native.Game, move: Move) -> bool:
        """Apply ``move`` locally, remembering the state it replaced."""
        snapshot = game.clone()
        if not game.submit(move):
            return False
        game.pass_if_stuck()
        self.pending = PendingMove(move, snapshot)
        return True

    def receive(self, game: hive_native.Game, move: Move) -> None:
        """Apply a remote move, or queue it until the pending move is settled."""
        if self.pending is None:
            _apply(game, move)
        elif move == self.pending.move:
            self.confirm(game)
        else:
            self.deferred.append(move)

    def confirm(self, game: hive_native.Game) -> None:
        """Accept the pending move and apply the queued remote moves."""
        self.pending = None
        self._flush(game)

    def rollback(self, game: hive_native.Game) -> hive_native.Game:
        """Discard the pending move and return the state it replaced."""
        if self.pending is None:
            return game
        snapshot = self.pending.snapshot
        self.pending = None
        return snapshot

    def reject(self, game: hive_native.Game) -> hive_native.Game:
        """Roll back the pending move, then apply the queued remote moves."""
        game = self.rollback(game)
        self._flush(game)
        return game

    def _flush(self, game: hive_native.Game) -> None:
        deferred, self.deferred = self.deferred, []
        for move in deferred:
            _apply(game, move)
