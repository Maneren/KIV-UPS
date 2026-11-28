"""Command-line entry point for the Hive client."""

from __future__ import annotations

import argparse
import contextlib
import os
import re
from collections.abc import Sequence
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from hive_client.app.network import NetworkGame

__all__ = ["DEFAULT_HOST", "DEFAULT_PORT", "main"]

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 8080
NICK_MAX_LENGTH = 16
LOBBY_MAX_LENGTH = 32

_NAME_PATTERN = re.compile(r"[A-Za-z0-9_-]+")


def _name(value: str, label: str, max_length: int) -> str:
    if not 1 <= len(value) <= max_length or not _NAME_PATTERN.fullmatch(value):
        msg = f"{label} must be 1-{max_length} characters from [A-Za-z0-9_-]"
        raise argparse.ArgumentTypeError(msg)
    return value


def _nick(value: str) -> str:
    return _name(value, "nick", NICK_MAX_LENGTH)


def _lobby(value: str) -> str:
    return _name(value, "lobby", LOBBY_MAX_LENGTH)


def _default_nick() -> str:
    candidate = os.environ.get("USER") or "player"
    valid = 1 <= len(candidate) <= NICK_MAX_LENGTH
    if valid and _NAME_PATTERN.fullmatch(candidate):
        return candidate
    return "player"


def main(argv: Sequence[str] | None = None) -> int:
    """Parse arguments and run the Hive client."""
    parser = argparse.ArgumentParser(
        prog="hive_client",
        description="Hive game client (Python)",
    )
    _ = parser.add_argument("--host", default=DEFAULT_HOST, help="Server host")
    _ = parser.add_argument(
        "--port",
        type=int,
        default=DEFAULT_PORT,
        help="Server port",
    )
    _ = parser.add_argument(
        "--local",
        action="store_true",
        help="Play hot-seat instead of connecting to a server",
    )
    _ = parser.add_argument(
        "--nick",
        type=_nick,
        default=_default_nick(),
        help="Player nick (default: $USER)",
    )
    _ = parser.add_argument(
        "--lobby",
        type=_lobby,
        default=None,
        help="Lobby name (default: choose from a list)",
    )
    args = parser.parse_args(argv)
    host: str = args.host
    port: int = args.port

    # Import the GUI lazily so ``--help`` and headless imports do not need
    # raylib or a display.
    from hive_client.ui.app import run  # noqa: PLC0415 - lazy GUI import

    if args.local:
        with contextlib.suppress(KeyboardInterrupt):
            run()
        return 0

    from hive_client.app.network import NetworkGame  # noqa: PLC0415 - lazy import

    network: NetworkGame = NetworkGame(host, port, args.nick, args.lobby)
    network.connect()
    try:
        with contextlib.suppress(KeyboardInterrupt):
            run(network)
    finally:
        network.close()

    return 0
