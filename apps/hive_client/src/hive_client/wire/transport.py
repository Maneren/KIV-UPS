"""TCP transport for the Hive protocol."""

from __future__ import annotations

import contextlib
import logging
import select
import socket

from hive_client.wire.codec import decode_frames, serialize
from hive_client.wire.messages import Command, IncomingMessage

__all__ = ["DEFAULT_CONNECT_TIMEOUT", "HiveClient"]

_log = logging.getLogger(__name__)

DEFAULT_CONNECT_TIMEOUT = 5.0
RECV_CHUNK_SIZE = 4096

# Kernel-level dead-peer detection: about 11 seconds (5 s idle plus three
# probes every 2 s). Without this a pulled cable can go unnoticed for minutes.
KEEPALIVE_IDLE = 5
KEEPALIVE_INTERVAL = 2
KEEPALIVE_PROBES = 3
# Bound unacknowledged sends so a move into a dead link fails within 15 s.
USER_TIMEOUT_MS = 15_000


def _configure_socket(sock: socket.socket) -> None:
    """Enable aggressive keepalive so a dead path becomes a socket error."""
    _set_option(sock, socket.SOL_SOCKET, getattr(socket, "SO_KEEPALIVE", None), 1)
    idle = getattr(socket, "TCP_KEEPIDLE", None) or getattr(
        socket, "TCP_KEEPALIVE", None
    )
    _set_option(sock, socket.IPPROTO_TCP, idle, KEEPALIVE_IDLE)
    _set_option(
        sock,
        socket.IPPROTO_TCP,
        getattr(socket, "TCP_KEEPINTVL", None),
        KEEPALIVE_INTERVAL,
    )
    _set_option(
        sock,
        socket.IPPROTO_TCP,
        getattr(socket, "TCP_KEEPCNT", None),
        KEEPALIVE_PROBES,
    )
    _set_option(
        sock,
        socket.IPPROTO_TCP,
        getattr(socket, "TCP_USER_TIMEOUT", None),
        USER_TIMEOUT_MS,
    )


def _set_option(
    sock: socket.socket, level: int, option: int | None, value: int
) -> None:
    if option is None:
        return
    with contextlib.suppress(OSError):
        sock.setsockopt(level, option, value)


class HiveClient:
    """A TCP connection to a Hive server with buffered line-based I/O."""

    def __init__(self, host: str, port: int) -> None:
        """Create a client for ``host``:``port`` (connection is lazy)."""
        self._host = host
        self._port = port
        self._sock: socket.socket | None = None
        self._buffer = ""

    @classmethod
    def from_socket(cls, sock: socket.socket) -> HiveClient:
        """Build a client around an already established socket."""
        client = cls("", 0)
        client._sock = sock
        _configure_socket(sock)
        return client

    @property
    def address(self) -> tuple[str, int]:
        """Return the server ``(host, port)`` this transport targets."""
        return self._host, self._port

    def set_address(self, host: str, port: int) -> None:
        """Change the server this transport targets for future connects."""
        self._host = host
        self._port = port

    def connect(self, timeout: float = DEFAULT_CONNECT_TIMEOUT) -> None:
        """Open a TCP connection to the server, replacing any stale socket."""
        self.close()
        _log.debug("connecting to %s:%d", self._host, self._port)
        self._sock = socket.create_connection((self._host, self._port), timeout)
        _configure_socket(self._sock)
        self._sock.settimeout(None)  # blocking after connect
        _log.debug("connected to %s:%d", self._host, self._port)

    @property
    def connected(self) -> bool:
        """Return whether a socket is currently open."""
        return self._sock is not None

    def close(self) -> None:
        """Close the TCP connection (idempotent)."""
        sock, self._sock = self._sock, None
        self._buffer = ""
        if sock is None:
            return

        _log.debug("closing connection to %s:%d", self._host, self._port)
        with contextlib.suppress(OSError):
            sock.shutdown(socket.SHUT_RDWR)
        sock.close()

    def send(self, cmd: Command) -> None:
        """Send a command to the server."""
        line = f"{serialize(cmd)}\n"
        _log.debug("-> %s", line.rstrip("\n"))
        self._connected().sendall(line.encode("ascii"))

    def poll(self, timeout: float | None = 0.0) -> list[IncomingMessage]:
        """
        Return every message that can be parsed without blocking.

        Waits up to ``timeout`` seconds for more data when the buffer holds no
        complete frame yet.  Raises :class:`ConnectionError` on EOF and
        :class:`ValueError` on malformed frames.
        """
        sock = self._connected()
        messages = self._drain()
        if not messages and select.select([sock], [], [], timeout)[0]:
            self._buffer += _recv_chunk(sock)
            messages = self._drain()
        return messages

    def _connected(self) -> socket.socket:
        if self._sock is None:
            raise RuntimeError("not connected")
        return self._sock

    def _drain(self) -> list[IncomingMessage]:
        messages, self._buffer = decode_frames(self._buffer)
        return messages


def _recv_chunk(sock: socket.socket) -> str:
    chunk = sock.recv(RECV_CHUNK_SIZE)
    if not chunk:
        _log.debug("server closed the connection")
        raise ConnectionError("server closed the connection")
    text = chunk.decode("ascii")
    _log.debug("<- %r", text)
    return text
