"""Command-line entry point for the Hive client."""

from __future__ import annotations

import argparse
import contextlib
import os
from collections.abc import Sequence
from typing import TYPE_CHECKING

from hive_client.domain.names import LOBBY_MAX_LENGTH, NICK_MAX_LENGTH, is_valid_name

if TYPE_CHECKING:
    from hive_client.app.network import NetworkGame

__all__ = ["DEFAULT_HOST", "DEFAULT_PORT", "main"]

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 8080


def _name(value: str, label: str, max_length: int) -> str:
    if not is_valid_name(value, max_length):
        msg = f"{label} must be 1-{max_length} characters from [A-Za-z0-9_-]"
        raise argparse.ArgumentTypeError(msg)
    return value


def _nick(value: str) -> str:
    return _name(value, "nick", NICK_MAX_LENGTH)


def _lobby(value: str) -> str:
    return _name(value, "lobby", LOBBY_MAX_LENGTH)


def _default_nick() -> str:
    candidate = os.environ.get("USER") or "player"
    if is_valid_name(candidate, NICK_MAX_LENGTH):
        return candidate
    return "player"


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="hive_client",
        description="Hive game client (Python)",
    )
    _ = parser.add_argument(
        "--host", default=DEFAULT_HOST, help=f"Server host (default: {DEFAULT_HOST})"
    )
    _ = parser.add_argument(
        "--port",
        type=int,
        default=DEFAULT_PORT,
        help=f"Server port (default: {DEFAULT_PORT})",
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
    return parser


def _run_window(network: NetworkGame | None = None) -> None:
    # Import the GUI lazily so ``--help`` and headless imports do not need
    # raylib or a display.
    from hive_client.ui.app import run  # noqa: PLC0415 - lazy GUI import

    with contextlib.suppress(KeyboardInterrupt):
        run(network)


def _play_online(args: argparse.Namespace) -> None:
    from hive_client.app.network import NetworkGame  # noqa: PLC0415 - lazy import

    network = NetworkGame(args.host, args.port, args.nick, args.lobby)
    network.connect()
    try:
        _run_window(network)
    finally:
        network.close()


def main(argv: Sequence[str] | None = None) -> int:
    """Parse arguments and run the Hive client."""
    args = _build_parser().parse_args(argv)
    if args.local:
        _run_window()
    else:
        _play_online(args)
    return 0
