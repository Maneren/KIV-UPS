"""TCP transport for the Hive protocol."""

from __future__ import annotations

import contextlib
import select
import socket

from hive_client.wire.codec import parse_command, serialize
from hive_client.wire.messages import MAGIC, Command, IncomingMessage

__all__ = ["HiveClient"]


class HiveClient:
    """A TCP connection to a Hive server with buffered line-based I/O."""

    def __init__(self, host: str, port: int) -> None:
        """Create a client for ``host``:``port`` (connection is lazy)."""
        self._host = host
        self._port = port
        self._sock: socket.socket | None = None
        self._buffer = ""
        self._pending: list[IncomingMessage] = []

    def connect(self, timeout: float = 5.0) -> None:
        """Open a TCP connection to the server."""
        self._sock = socket.create_connection((self._host, self._port), timeout)
        self._sock.settimeout(None)  # blocking after connect

    def close(self) -> None:
        """Close the TCP connection (idempotent)."""
        sock, self._sock = self._sock, None
        self._buffer = ""
        self._pending = []
        if sock is None:
            return

        with contextlib.suppress(OSError):
            sock.shutdown(socket.SHUT_RDWR)
        sock.close()

    def send(self, cmd: Command) -> None:
        """Send a command to the server."""
        line = serialize(cmd) + "\n"
        self._socket().sendall(line.encode("ascii"))

    def poll(self, timeout: float | None = 0.0) -> list[IncomingMessage]:
        """
        Return every message that can be parsed without blocking.

        Waits up to ``timeout`` seconds for more data when the buffer holds no
        complete frame yet.  Raises :class:`ConnectionError` on EOF and
        :class:`ValueError` on malformed frames.
        """
        sock = self._socket()
        if not self._pending:
            self._pending.extend(self._take_messages())

        if not self._pending:
            readable, _, _ = select.select([sock], [], [], timeout)
            if not readable:
                return []
            self._read_chunk()
            self._pending.extend(self._take_messages())

        messages, self._pending = self._pending, []
        return messages

    def receive(self) -> IncomingMessage:
        """Block until one full message is available and parse it."""
        sock = self._socket()
        while not self._pending:
            self._pending.extend(self._take_messages())
            if self._pending:
                break
            readable, _, _ = select.select([sock], [], [], None)
            if readable:
                self._read_chunk()

        return self._pending.pop(0)

    def _socket(self) -> socket.socket:
        if self._sock is None:
            raise RuntimeError("not connected")
        return self._sock

    def _read_chunk(self) -> None:
        chunk = self._socket().recv(4096)
        if not chunk:
            raise ConnectionError("server closed the connection")
        self._buffer += chunk.decode("ascii")

    def _take_messages(self) -> list[IncomingMessage]:
        messages: list[IncomingMessage] = []
        while "\n" in self._buffer:
            line, self._buffer = self._buffer.split("\n", 1)
            tokens = line.split(" ")
            if not tokens or tokens[0] != MAGIC:
                raise ValueError(f"bad magic: {tokens[0] if tokens else None!r}")
            messages.append(parse_command(tokens[1:]))
        return messages
