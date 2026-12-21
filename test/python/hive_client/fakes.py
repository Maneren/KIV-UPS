"""Deterministic in-memory doubles for network-session tests."""

from __future__ import annotations

from typing import Self

from hive_client.wire.codec import parse_command, serialize
from hive_client.wire.messages import Command, IncomingMessage, Login
from hive_client.wire.transport import HiveClient


class FakeHiveClient(HiveClient):
    """An in-memory transport implementing the public ``HiveClient`` surface."""

    def __init__(self) -> None:
        """Start disconnected with empty command and message queues."""
        self._open = False
        self.commands: list[str] = []
        self.inbox: list[str] = []
        self.connect_count = 0
        self.fail_connect = False
        self.fail_send = False
        self.delay_connect = False
        self._pending_connect = False

    @property
    def connected(self) -> bool:
        """Return whether the fake transport is open."""
        return self._open

    def connect(self, timeout: float = 0.0) -> None:
        """Mark the transport connected, or fail when configured to."""
        if self.fail_connect:
            raise OSError("connection refused")
        self._open = True
        self.connect_count += 1

    def begin_connect(self) -> bool:
        """Start a fake non-blocking connect, honoring ``delay_connect``."""
        if self.delay_connect:
            self._pending_connect = True
            return True
        self.connect()
        return False

    def finish_connect(self, timeout: float = 0.0) -> bool:
        """Finish a pending fake connect unless ``delay_connect`` still holds."""
        if not self._pending_connect:
            return True
        if self.delay_connect:
            return False
        self._pending_connect = False
        self.connect()
        return True

    def close(self) -> None:
        """Mark the transport disconnected."""
        self._open = False
        self._pending_connect = False

    def send(self, cmd: Command) -> None:
        """Record a command, raising when no connection is open."""
        if not self._open:
            raise RuntimeError("not connected")
        if self.fail_send:
            raise OSError("broken pipe")
        self.commands.append(serialize(cmd))

    def poll(self, timeout: float | None = 0.0) -> list[IncomingMessage]:
        """Return all queued messages without waiting."""
        if not self._open:
            raise ConnectionError("server closed the connection")

        lines, self.inbox = self.inbox, []
        messages: list[IncomingMessage] = []
        for line in lines:
            if not line.startswith("HIVE "):
                raise ValueError(f"bad magic in {line!r}")
            message = parse_command(line.split(" ")[1:])
            messages.append(message)
        return messages


class FakeServer:
    """A synchronous stand-in for ``MockHiveServer`` backed by a fake client."""

    def __init__(self) -> None:
        """Create a fake server and its single client transport."""
        self.client = FakeHiveClient()
        self.host = "fake"
        self.port = 0
        self._cursor = 0

    def __enter__(self) -> Self:
        return self

    def __exit__(self, *_: object) -> None:
        self.close()

    @property
    def frames(self) -> list[str]:
        """Return every command the client has sent so far."""
        return list(self.client.commands)

    def login_frame(self, nick: str, lobby: str) -> str:
        """Return the serialized login frame for ``nick`` in ``lobby``."""
        return serialize(Login(nick=nick, lobby=lobby))

    def wait_for_command(self, expected: str) -> None:
        """Assert the next recorded command is exactly ``expected``."""
        if self._cursor >= len(self.client.commands):
            raise AssertionError(
                f"no command left; expected {expected!r}; got {self.client.commands!r}"
            )
        actual = self.client.commands[self._cursor]
        if actual != expected:
            raise AssertionError(
                f"expected {expected!r}, got {actual!r}; "
                f"frames={self.client.commands!r}"
            )
        self._cursor += 1

    def send_message(self, line: str) -> None:
        """Queue one frame for the client to read on its next poll."""
        self.client.inbox.append(line.removesuffix("\n"))

    def send_raw(self, data: bytes | str) -> None:
        """Queue raw payload as one frame."""
        if isinstance(data, bytes):
            data = data.decode("ascii")
        self.send_message(data)

    def drop_connection(self) -> None:
        """Close the client transport, as if the network failed."""
        self.client.close()

    def close(self) -> None:
        """Close the transport (idempotent)."""
        self.client.close()
