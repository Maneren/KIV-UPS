#!/usr/bin/env python3
"""E2E checks for server CLI configuration of lobby and player limits."""

from __future__ import annotations

import socket
import subprocess
import sys
import time
from collections.abc import Generator
from contextlib import contextmanager
from pathlib import Path

HOST = "127.0.0.1"
TIMEOUT = 5.0


class ServerFailed(RuntimeError):
    """The server did not start or exited unexpectedly."""


class Client:
    """Minimal line-oriented Hive protocol client."""

    def __init__(self, port: int) -> None:
        self.sock = socket.create_connection((HOST, port), timeout=TIMEOUT)
        self.buffer = b""

    def send(self, frame: str) -> None:
        self.sock.sendall(f"{frame}\n".encode("ascii"))

    def receive(self) -> str:
        while b"\n" not in self.buffer:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise ServerFailed("server closed the connection")
            self.buffer += chunk
        line, self.buffer = self.buffer.split(b"\n", 1)
        return line.decode("ascii")

    def login(self, nick: str, lobby: str) -> str:
        self.send(f"HIVE LOGIN {len(nick):02d}{nick} {len(lobby):02d}{lobby}")
        return self.receive()

    def leave(self) -> str:
        self.send("HIVE LEAVE")
        return self.receive()

    def close(self) -> None:
        self.sock.close()


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind((HOST, 0))
        return sock.getsockname()[1]


def wait_listening(proc: subprocess.Popen[str], port: int, log: Path) -> None:
    deadline = time.monotonic() + TIMEOUT
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            output = log.read_text(errors="replace")
            raise ServerFailed(f"server exited with {proc.returncode}:\n{output}")
        try:
            with socket.create_connection((HOST, port), timeout=0.1):
                return
        except OSError:
            time.sleep(0.05)
    raise ServerFailed("server did not start listening")


@contextmanager
def server(binary: str, *options: str) -> Generator[int]:
    """Start the server with ``options`` on a free port."""
    port = free_port()
    log = Path(f"/tmp/hive-limits-{port}.log")
    with log.open("w") as output:
        proc = subprocess.Popen(
            [binary, f"{HOST}:{port}", *options],
            stdout=output,
            stderr=subprocess.STDOUT,
            text=True,
        )
    try:
        wait_listening(proc, port, log)
        yield port
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=TIMEOUT)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
        log.unlink(missing_ok=True)


def expect(actual: str, wanted: str, context: str) -> None:
    if actual != wanted:
        raise AssertionError(f"{context}: expected {wanted!r}, got {actual!r}")


def check_player_limit(binary: str) -> None:
    with server(binary, "--max-lobbies", "10", "--max-players", "2") as port:
        first = Client(port)
        second = Client(port)
        third = Client(port)
        try:
            expect(first.login("alice", "one"), "HIVE LOBBY WAITING 0", "first login")
            expect(second.login("bob", "two"), "HIVE LOBBY WAITING 0", "second login")
            expect(
                third.login("carol", "three"),
                "HIVE REJECT BAD_STATE",
                "player limit",
            )

            expect(first.leave(), "HIVE ACK", "first leave")
            expect(
                third.login("carol", "three"),
                "HIVE LOBBY WAITING 0",
                "player limit released",
            )
        finally:
            for client in (first, second, third):
                client.close()


def check_lobby_limit(binary: str) -> None:
    with server(binary, "--max-lobbies", "1", "--max-players", "10") as port:
        first = Client(port)
        second = Client(port)
        try:
            expect(first.login("alice", "one"), "HIVE LOBBY WAITING 0", "first lobby")
            expect(
                second.login("bob", "two"),
                "HIVE REJECT BAD_STATE",
                "lobby limit",
            )

            expect(first.leave(), "HIVE ACK", "first leave")
            expect(
                second.login("bob", "two"),
                "HIVE LOBBY WAITING 0",
                "lobby limit released",
            )
        finally:
            first.close()
            second.close()


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(f"usage: {argv[0]} <server-binary>", file=sys.stderr)
        return 2

    binary = argv[1]
    check_player_limit(binary)
    check_lobby_limit(binary)
    print("OK: configurable lobby and player limits")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
