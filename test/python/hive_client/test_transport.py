"""Tests for the TCP transport's framing and lifecycle."""

import logging
import socket
import time
from collections.abc import Generator

import pytest
from hive_client.wire.messages import Ack, Leave
from hive_client.wire.transport import (
    KEEPALIVE_IDLE,
    KEEPALIVE_INTERVAL,
    KEEPALIVE_PROBES,
    USER_TIMEOUT_MS,
    HiveClient,
)


@pytest.fixture
def connected() -> Generator[tuple[HiveClient, socket.socket]]:
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.bind(("127.0.0.1", 0))
    listener.listen(1)
    host, port = listener.getsockname()
    client = HiveClient(host, port)
    try:
        client.connect()
        server, _ = listener.accept()
        try:
            yield client, server
        finally:
            server.close()
    finally:
        client.close()
        listener.close()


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
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.bind(("127.0.0.1", 0))
    listener.listen(1)
    host, port = listener.getsockname()
    client = HiveClient(host, port)
    try:
        client.connect()
        server, _ = listener.accept()
        server.close()
        with pytest.raises(ConnectionError, match="closed"):
            client.poll(timeout=0.1)
    finally:
        client.close()
        listener.close()


def test_close_is_idempotent(connected: tuple[HiveClient, socket.socket]) -> None:
    client, _ = connected
    client.close()
    client.close()

    with pytest.raises(RuntimeError, match="not connected"):
        client.poll()


def test_transport_logs_wire_frames(
    connected: tuple[HiveClient, socket.socket],
    caplog: pytest.LogCaptureFixture,
) -> None:
    client, server = connected
    with caplog.at_level(logging.DEBUG, logger="hive_client"):
        client.send(Ack())
        server.sendall(b"HIVE LEAVE\n")
        assert client.poll(timeout=0.1) == [Leave()]

    messages = [
        record.getMessage()
        for record in caplog.records
        if record.name.startswith("hive_client")
    ]
    assert any("HIVE ACK" in message for message in messages)
    assert any("HIVE LEAVE" in message for message in messages)


def test_nonblocking_connect_reaches_listener() -> None:
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.bind(("127.0.0.1", 0))
    listener.listen(1)
    host, port = listener.getsockname()
    client = HiveClient(host, port)
    try:
        if client.begin_connect():
            deadline = time.monotonic() + 2.0
            while not client.finish_connect(0.05):
                assert time.monotonic() < deadline
        accepted, _ = listener.accept()
        try:
            assert client.connected
            client.send(Ack())
            assert accepted.recv(1024) == b"HIVE ACK\n"
        finally:
            accepted.close()
    finally:
        client.close()
        listener.close()


def test_nonblocking_connect_reports_refused() -> None:
    probe = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    probe.bind(("127.0.0.1", 0))
    host, port = probe.getsockname()
    probe.close()
    client = HiveClient(host, port)
    try:
        with pytest.raises(OSError):
            if client.begin_connect():
                deadline = time.monotonic() + 2.0
                while not client.finish_connect(0.05):
                    assert time.monotonic() < deadline
    finally:
        client.close()


def test_tcp_socket_gets_aggressive_keepalive() -> None:
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.bind(("127.0.0.1", 0))
    listener.listen(1)
    host, port = listener.getsockname()
    client = HiveClient(host, port)
    accepted = None
    try:
        client.connect()
        accepted, _ = listener.accept()
        client_socket = client._sock
        assert client_socket is not None
        assert client_socket.getsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE) == 1
        if hasattr(socket, "TCP_KEEPIDLE"):
            assert (
                client_socket.getsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPIDLE)
                == KEEPALIVE_IDLE
            )
        if hasattr(socket, "TCP_KEEPINTVL"):
            assert (
                client_socket.getsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPINTVL)
                == KEEPALIVE_INTERVAL
            )
        if hasattr(socket, "TCP_KEEPCNT"):
            assert (
                client_socket.getsockopt(socket.IPPROTO_TCP, socket.TCP_KEEPCNT)
                == KEEPALIVE_PROBES
            )
        if hasattr(socket, "TCP_USER_TIMEOUT"):
            assert (
                client_socket.getsockopt(socket.IPPROTO_TCP, socket.TCP_USER_TIMEOUT)
                == USER_TIMEOUT_MS
            )
    finally:
        if accepted is not None:
            accepted.close()
        client.close()
        listener.close()
