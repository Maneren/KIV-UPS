"""TCP transport for the Hive protocol."""

from __future__ import annotations

import contextlib
import errno
import logging
import os
import select
import socket

from hive_client.wire.codec import decode_frames, serialize
from hive_client.wire.messages import Command, IncomingMessage

_log = logging.getLogger(__name__)

DEFAULT_CONNECT_TIMEOUT = 5.0
RECV_CHUNK_SIZE = 4096

_CONNECT_PENDING = frozenset(
    {
        errno.EINPROGRESS,
        errno.EALREADY,
        errno.EWOULDBLOCK,
        errno.EAGAIN,
        getattr(errno, "WSAEWOULDBLOCK", errno.EWOULDBLOCK),
        getattr(errno, "WSAEINPROGRESS", errno.EINPROGRESS),
    }
)

# Kernel-level dead-peer detection: about 11 seconds (5 s idle plus three
# probes every 2 s). Without this a pulled cable can go unnoticed for minutes.
KEEPALIVE_IDLE = 5
KEEPALIVE_INTERVAL = 2
KEEPALIVE_PROBES = 3
# Bound unacknowledged sends so a move into a dead link fails within 15 s.
USER_TIMEOUT_MS = 15_000


def _configure_socket(sock: socket.socket) -> None:
    """Enable dead-peer detection on ``sock``."""
    tcp = socket.IPPROTO_TCP
    options = (
        (socket.SOL_SOCKET, getattr(socket, "SO_KEEPALIVE", None), 1),
        (
            tcp,
            getattr(socket, "TCP_KEEPIDLE", None)
            or getattr(socket, "TCP_KEEPALIVE", None),
            KEEPALIVE_IDLE,
        ),
        (tcp, getattr(socket, "TCP_KEEPINTVL", None), KEEPALIVE_INTERVAL),
        (tcp, getattr(socket, "TCP_KEEPCNT", None), KEEPALIVE_PROBES),
        (tcp, getattr(socket, "TCP_USER_TIMEOUT", None), USER_TIMEOUT_MS),
    )
    for level, option, value in options:
        _set_option(sock, level, option, value)


def _set_option(
    sock: socket.socket, level: int, option: int | None, value: int
) -> None:
    if option is None:
        return
    with contextlib.suppress(OSError):
        sock.setsockopt(level, option, value)


class HiveClient:
    """A TCP connection to a Hive server."""

    def __init__(self, host: str, port: int) -> None:
        """Create a client for ``host``:``port`` (connection is lazy)."""
        self._host = host
        self._port = port
        self._sock: socket.socket | None = None
        self._pending: socket.socket | None = None
        self._peer: tuple[int, tuple] | None = None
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
        self._peer = None

    def connect(self, timeout: float = DEFAULT_CONNECT_TIMEOUT) -> None:
        """Open a TCP connection to the server, replacing any stale socket."""
        self.close()
        _log.debug("connecting to %s:%d", self._host, self._port)
        sock = socket.create_connection((self._host, self._port), timeout)
        self._peer = (sock.family, sock.getpeername())
        self._establish(sock)

    def begin_connect(self) -> bool:
        """Start connecting without blocking; return whether it is still pending."""
        self.close()
        if self._peer is None:
            infos = socket.getaddrinfo(
                self._host,
                self._port,
                type=socket.SOCK_STREAM,
            )
            if not infos:
                raise OSError(f"cannot resolve {self._host}:{self._port}")
            family, _type, _proto, _canon, sockaddr = infos[0]
            self._peer = (family, sockaddr)
        family, sockaddr = self._peer
        _log.debug("connecting to %s:%d", self._host, self._port)
        sock = socket.socket(family, socket.SOCK_STREAM)
        try:
            sock.settimeout(0.0)
            error = sock.connect_ex(sockaddr)
        except BaseException:
            sock.close()
            raise
        if error == 0:
            self._establish(sock)
            return False
        if error not in _CONNECT_PENDING:
            sock.close()
            raise OSError(error, os.strerror(error))
        self._pending = sock
        return True

    def finish_connect(self, timeout: float = 0.0) -> bool:
        """Finish a pending connect; return False if it is still pending."""
        sock = self._pending
        if sock is None:
            return True
        _, writable, exceptional = select.select([], [sock], [sock], timeout)
        if not writable and not exceptional:
            return False
        self._pending = None
        error = sock.getsockopt(socket.SOL_SOCKET, socket.SO_ERROR)
        if error != 0:
            sock.close()
            raise OSError(error, os.strerror(error))
        self._establish(sock)
        return True

    @property
    def connected(self) -> bool:
        """Return whether a socket is currently open."""
        return self._sock is not None

    def close(self) -> None:
        """Close the TCP connection (idempotent)."""
        sock = self._sock
        pending = self._pending
        self._sock = None
        self._pending = None
        self._buffer = ""
        if sock is None and pending is None:
            return

        _log.debug("closing connection to %s:%d", self._host, self._port)
        for open_sock in (pending, sock):
            if open_sock is None:
                continue
            with contextlib.suppress(OSError):
                open_sock.shutdown(socket.SHUT_RDWR)
            open_sock.close()

    def _establish(self, sock: socket.socket) -> None:
        sock.settimeout(None)
        _configure_socket(sock)
        self._sock = sock
        _log.debug("connected to %s:%d", self._host, self._port)

    def send(self, cmd: Command) -> None:
        """Send a command to the server."""
        line = f"{serialize(cmd)}\n"
        _log.debug("-> %s", line.rstrip("\n"))
        self._connected().sendall(line.encode("ascii"))

    def poll(self, timeout: float | None = 0.0) -> list[IncomingMessage]:
        """Return parsed messages available within ``timeout`` seconds."""
        # Wait only when the buffer has no complete frame; raises ConnectionError
        # on EOF and ValueError on malformed frames.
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
