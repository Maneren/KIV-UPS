"""Validation rules for player nicks and lobby names."""

from __future__ import annotations

import pytest
from hive_client.domain.names import NAME_MAX_LENGTH, is_valid_name


@pytest.mark.parametrize(
    "name",
    [
        "abc",
        "alice huang",
        "a.b-c_d",
        "lobby~42",
        "x" * NAME_MAX_LENGTH,
    ],
)
def test_valid_names(name: str) -> None:
    assert is_valid_name(name, NAME_MAX_LENGTH)


def test_name_limit() -> None:
    assert is_valid_name("x" * NAME_MAX_LENGTH, NAME_MAX_LENGTH)
    assert not is_valid_name("x" * (NAME_MAX_LENGTH + 1), NAME_MAX_LENGTH)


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
        "x" * (NAME_MAX_LENGTH + 1),
    ],
)
def test_invalid_names(name: str) -> None:
    assert not is_valid_name(name, NAME_MAX_LENGTH)
