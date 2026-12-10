"""Tests for the TCP transport's framing and lifecycle."""

import socket
from collections.abc import Generator

import pytest
from hive_client.wire.messages import Ack, Leave
from hive_client.wire.transport import HiveClient


@pytest.fixture
def connected() -> Generator[tuple[HiveClient, socket.socket]]:
    server, client_socket = socket.socketpair()
    client = HiveClient.from_socket(client_socket)
    try:
        yield client, server
    finally:
        client.close()
        server.close()


def test_poll_returns_empty_without_data(
    connected: tuple[HiveClient, socket.socket],
) -> None:
    client, _server = connected
    assert client.poll() == []


def test_poll_reassembles_fragmented_frames(
    connected: tuple[HiveClient, socket.socket],
) -> None:
    client, server = connected
    server.sendall(b"HIVE ACK")
    assert client.poll(timeout=0.1) == []

    server.sendall(b"\nHIVE LEAVE\n")
    assert client.poll(timeout=0.1) == [Ack(), Leave()]


def test_poll_returns_coalesced_frames(
    connected: tuple[HiveClient, socket.socket],
) -> None:
    client, server = connected
    server.sendall(b"HIVE ACK\nHIVE LEAVE\n")
    assert client.poll(timeout=0.1) == [Ack(), Leave()]


def test_poll_rejects_bad_magic(
    connected: tuple[HiveClient, socket.socket],
) -> None:
    client, server = connected
    server.sendall(b"BOGUS ACK\n")
    with pytest.raises(ValueError, match="bad magic"):
        client.poll(timeout=0.1)


def test_poll_raises_on_closed_connection() -> None:
    server, client_socket = socket.socketpair()
    client = HiveClient.from_socket(client_socket)
    server.close()
    try:
        with pytest.raises(ConnectionError, match="closed"):
            client.poll(timeout=0.1)
    finally:
        client.close()


def test_close_is_idempotent(connected: tuple[HiveClient, socket.socket]) -> None:
    client, _ = connected
    client.close()
    client.close()

    with pytest.raises(RuntimeError, match="not connected"):
        client.poll()
