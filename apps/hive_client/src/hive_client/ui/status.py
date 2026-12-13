"""One-line status messages for a networked session."""

from __future__ import annotations

from hive_client.app.session import ConnectionState, SessionStatus
from hive_client.domain.game import GameResult

__all__ = ["status_line"]

_WINNER_TEXT: dict[GameResult, str] = {
    GameResult.WHITE_WINS: "White wins",
    GameResult.BLACK_WINS: "Black wins",
}

_END_REASON_TEXT: dict[str, str] = {
    "SURROUND": "queen surrounded",
    "FORFEIT": "forfeit",
    "DISCONNECT": "opponent left",
}


def status_line(status: SessionStatus) -> str:  # noqa: PLR0911
    """Return the one-line status message shown under the board."""
    match status.state:
        case ConnectionState.CONNECTING:
            return "Connecting..."
        case ConnectionState.CHOOSING:
            return _choosing_text(status)
        case ConnectionState.LOBBY:
            return _lobby_text(status)
        case ConnectionState.PLAYING:
            return _playing_text(status)
        case ConnectionState.FINISHED:
            return _finished_text(status)
        case ConnectionState.RECONNECTING:
            return "Connection lost: reconnecting..."
        case ConnectionState.ERROR:
            return f"Connection error: {status.error or 'unknown'}"


def _finished_text(status: SessionStatus) -> str:
    if status.rematch_voted:
        return "Waiting for opponent's rematch vote"
    winner = _WINNER_TEXT.get(status.result)
    if winner is None:
        return "Game over"
    if status.end_reason is None:
        return winner
    return f"{winner}: {_END_REASON_TEXT.get(status.end_reason, status.end_reason)}"


def _choosing_text(status: SessionStatus) -> str:
    if status.reject_code is not None:
        return f"Could not join lobby ({status.reject_code})"
    return "Choose a lobby"


def _lobby_text(status: SessionStatus) -> str:
    match status.lobby_status:
        case "QUEUED":
            if status.lobby_count is None:
                return f"Lobby {status.lobby}: queued"
            return f"Lobby {status.lobby}: queued (#{status.lobby_count})"
        case "PROMOTED":
            return f"Lobby {status.lobby}: seat available"
        case "REMATCH_WAIT":
            return "Waiting for opponent's rematch vote"
        case _:
            return f"Lobby {status.lobby}: waiting for opponent"


def _playing_text(status: SessionStatus) -> str:
    if status.awaiting_confirmation:
        turn = "waiting for confirmation"
    elif status.your_turn:
        turn = "your move"
    else:
        turn = "opponent's move"

    opponent = f"vs {status.opponent}" if status.opponent else "in game"
    parts = [opponent, turn]
    if status.opponent_away:
        parts.append("opponent unavailable")
    if status.reject_code is not None:
        parts.append(f"move rejected: {status.reject_code}")
    return " | ".join(parts)
