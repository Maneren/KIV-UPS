"""Validation rules for player nicks and lobby names."""

from __future__ import annotations

import pytest
from hive_client.domain.names import (
    LOBBY_MAX_LENGTH,
    NICK_MAX_LENGTH,
    is_valid_name,
)


@pytest.mark.parametrize(
    "name",
    [
        "abc",
        "alice huang",
        "a.b-c_d",
        "lobby~42",
        "x" * NICK_MAX_LENGTH,
    ],
)
def test_valid_nicks(name: str) -> None:
    assert is_valid_name(name, NICK_MAX_LENGTH)


def test_valid_lobby_uses_lobby_limit() -> None:
    assert is_valid_name("x" * LOBBY_MAX_LENGTH, LOBBY_MAX_LENGTH)
    assert not is_valid_name("x" * (LOBBY_MAX_LENGTH + 1), LOBBY_MAX_LENGTH)


@pytest.mark.parametrize(
    "name",
    [
        "",
        "ab",
        " leading",
        "trailing ",
        "tab\tchar",
        "del\x7fchar",
        "non-ascii-é",
        "x" * (NICK_MAX_LENGTH + 1),
    ],
)
def test_invalid_nicks(name: str) -> None:
    assert not is_valid_name(name, NICK_MAX_LENGTH)
