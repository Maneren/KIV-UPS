"""A single-client fake Hive server for transport and network tests."""

from __future__ import annotations

import contextlib
import socket
import threading
import time
from typing import Self

from hive_client.wire.codec import serialize
from hive_client.wire.messages import Login

__all__ = ["MockHiveServer"]


class MockHiveServer:
    """Accept clients in sequence and record newline-delimited frames."""

    def __init__(self) -> None:
        """Bind to an ephemeral loopback port and start accepting."""
        self._listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._listener.bind(("127.0.0.1", 0))
        self._listener.listen(5)
        self._listener.settimeout(0.1)
        self.host, self.port = self._listener.getsockname()

        self._condition = threading.Condition()
        self._frames: list[str] = []
        self._connection: socket.socket | None = None
        self._closed = False
        self._wait_cursor = 0

        self._thread = threading.Thread(target=self._serve, daemon=True)
        self._thread.start()

    def __enter__(self) -> Self:
        return self

    def __exit__(self, *_: object) -> None:
        self.close()

    @property
    def frames(self) -> list[str]:
        """Return a copy of every frame received so far."""
        with self._condition:
            return list(self._frames)

    def login_frame(self, nick: str, lobby: str) -> str:
        """Return the serialized login frame for ``nick`` in ``lobby``."""
        return serialize(Login(nick=nick, lobby=lobby))

    def wait_for_connection(self, timeout: float = 2.0) -> None:
        """Block until a client is connected."""
        self._wait_for_connection(timeout)

    def drop_connection(self) -> None:
        """Close the active connection, as if the network failed."""
        with self._condition:
            connection, self._connection = self._connection, None
            self._condition.notify_all()

        if connection is not None:
            with contextlib.suppress(OSError):
                connection.shutdown(socket.SHUT_RDWR)
            connection.close()

    def wait_for_command(self, expected: str, timeout: float = 2.0) -> None:
        """Block until the next frame arrives and require it to be ``expected``."""
        deadline = time.monotonic() + timeout
        with self._condition:
            while self._wait_cursor >= len(self._frames):
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise AssertionError(
                        f"timed out waiting for {expected!r}; got {self._frames!r}"
                    )
                self._condition.wait(remaining)

            actual = self._frames[self._wait_cursor]
            if actual != expected:
                raise AssertionError(
                    f"expected {expected!r}, got {actual!r}; frames={self._frames!r}"
                )
            self._wait_cursor += 1

    def send_message(self, line: str) -> None:
        """Send one frame, appending a newline when missing."""
        self.send_raw(line if line.endswith("\n") else f"{line}\n")

    def send_raw(self, data: bytes | str) -> None:
        """Send raw bytes (or ASCII text) to the connected client."""
        payload = data.encode("ascii") if isinstance(data, str) else data
        self._wait_for_connection().sendall(payload)

    def close(self) -> None:
        """Close the connection and listener (idempotent)."""
        with self._condition:
            self._closed = True
            connection, self._connection = self._connection, None
            self._condition.notify_all()

        if connection is not None:
            with contextlib.suppress(OSError):
                connection.close()
        with contextlib.suppress(OSError):
            self._listener.close()

        self._thread.join(timeout=1.0)

    def _wait_for_connection(self, timeout: float = 2.0) -> socket.socket:
        deadline = time.monotonic() + timeout
        with self._condition:
            while self._connection is None:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise AssertionError("no client connected")
                self._condition.wait(remaining)
            return self._connection

    def _serve(self) -> None:
        while not self._closed:
            connection = self._accept()
            if connection is None:
                return

            with self._condition:
                if self._closed:
                    connection.close()
                    return
                self._connection = connection
                self._condition.notify_all()

            self._read_connection(connection)

            with self._condition:
                if self._connection is connection:
                    self._connection = None
                self._condition.notify_all()

            with contextlib.suppress(OSError):
                connection.close()

    def _read_connection(self, connection: socket.socket) -> None:
        buffer = ""
        connection.settimeout(0.1)
        while not self._closed:
            try:
                chunk = connection.recv(4096)
            except TimeoutError:
                continue
            except OSError:
                return

            if not chunk:
                return

            buffer += chunk.decode("ascii")
            while "\n" in buffer:
                line, buffer = buffer.split("\n", 1)
                with self._condition:
                    self._frames.append(line)
                    self._condition.notify_all()

    def _accept(self) -> socket.socket | None:
        while not self._closed:
            try:
                connection, _ = self._listener.accept()
            except TimeoutError:
                continue
            except OSError:
                return None
            return connection
        return None
