"""Validation rules for player nicks and lobby names."""

from __future__ import annotations

import string

__all__ = ["LOBBY_MAX_LENGTH", "NAME_CHARS", "NICK_MAX_LENGTH", "is_valid_name"]

NICK_MAX_LENGTH = 16
LOBBY_MAX_LENGTH = 32
NAME_CHARS = frozenset(string.ascii_letters + string.digits + "_-")


def is_valid_name(value: str, max_length: int) -> bool:
    """Return whether ``value`` is 1 to ``max_length`` characters from NAME_CHARS."""
    return 1 <= len(value) <= max_length and NAME_CHARS.issuperset(value)
