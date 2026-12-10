"""Shared fixtures for the Hive client tests."""

from __future__ import annotations

from collections.abc import Iterator

import pytest
from fakes import FakeServer
from hive_client.app.network import NetworkGame


@pytest.fixture
def server() -> Iterator[FakeServer]:
    with FakeServer() as server:
        yield server


@pytest.fixture
def network(server: FakeServer) -> Iterator[NetworkGame]:
    game = NetworkGame(
        server.host,
        server.port,
        "alice",
        "demo",
        client=server.client,
    )
    game.connect()
    server.wait_for_command(server.login_frame("alice", "demo"))
    yield game
    game.close()
