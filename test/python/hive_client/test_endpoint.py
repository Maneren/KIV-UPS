"""Tests for server endpoint parsing and formatting."""

import pytest
from hive_client.domain.endpoint import format_endpoint, parse_endpoint


@pytest.mark.parametrize(
    ("text", "expected"),
    [
        ("127.0.0.1:8080", ("127.0.0.1", 8080)),
        ("example.test:1", ("example.test", 1)),
        ("example.test:65535", ("example.test", 65535)),
        ("[::1]:8080", ("::1", 8080)),
        ("  example.test:9000  ", ("example.test", 9000)),
    ],
)
def test_parse_valid_endpoints(
    text: str,
    expected: tuple[str, int],
) -> None:
    assert parse_endpoint(text) == expected


@pytest.mark.parametrize(
    "text",
    [
        "",
        "example.test",
        ":8080",
        "example.test:",
        "example.test:0",
        "example.test:65536",
        "example.test:abc",
        "::1:8080",
        "[::1:8080",
        "bad host:8080",
    ],
)
def test_parse_rejects_invalid_endpoints(text: str) -> None:
    assert parse_endpoint(text) is None


@pytest.mark.parametrize(
    ("host", "port", "expected"),
    [
        ("127.0.0.1", 8080, "127.0.0.1:8080"),
        ("::1", 8080, "[::1]:8080"),
    ],
)
def test_format_round_trips(host: str, port: int, expected: str) -> None:
    assert format_endpoint(host, port) == expected
    assert parse_endpoint(expected) == (host, port)
