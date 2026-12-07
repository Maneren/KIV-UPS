"""Validation rules for player nicks and lobby names."""

from __future__ import annotations

__all__ = [
    "LOBBY_MAX_LENGTH",
    "NAME_CHARS",
    "NAME_MIN_LENGTH",
    "NICK_MAX_LENGTH",
    "is_valid_name",
]

NAME_MIN_LENGTH = 3
NICK_MAX_LENGTH = 16
LOBBY_MAX_LENGTH = 32
#: Printable ASCII, including the interior space allowed in names.
NAME_CHARS = frozenset(chr(code) for code in range(0x20, 0x7F))


def is_valid_name(value: str, max_length: int) -> bool:
    """
    Return whether ``value`` is a valid name.

    Names are 3 to ``max_length`` printable ASCII characters. Spaces are
    allowed inside a name but not as the first or last character.
    """
    if not NAME_MIN_LENGTH <= len(value) <= max_length:
        return False
    if value[0] == " " or value[-1] == " ":
        return False
    return NAME_CHARS.issuperset(value)
