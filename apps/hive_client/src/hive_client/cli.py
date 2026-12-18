"""Command-line entry point for the Hive client."""

from __future__ import annotations

import argparse
import contextlib
import os
from collections.abc import Sequence

from hive_client.domain.names import (
    LOBBY_MAX_LENGTH,
    NAME_MIN_LENGTH,
    NICK_MAX_LENGTH,
    is_valid_name,
)
from hive_client.logging import DEFAULT_LOG_LEVEL, configure

__all__ = ["DEFAULT_HOST", "DEFAULT_PORT", "main"]

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 8080


def _name(value: str, label: str, max_length: int) -> str:
    if not is_valid_name(value, max_length):
        msg = (
            f"{label} must be {NAME_MIN_LENGTH}-{max_length} printable ASCII "
            "characters with no leading or trailing space"
        )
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
        "--nick",
        type=_nick,
        default=_default_nick(),
        help="Player nick (default: $USER)",
    )
    _ = parser.add_argument(
        "--lobby",
        type=_lobby,
        default=None,
        help="Lobby name to prefill (default: choose from a list)",
    )
    _ = parser.add_argument(
        "--log-level",
        type=str.upper,
        choices=("DEBUG", "INFO", "WARNING", "ERROR", "CRITICAL"),
        default=DEFAULT_LOG_LEVEL,
        help=f"Console log level (default: {DEFAULT_LOG_LEVEL})",
    )
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    """Parse arguments, connect to the server, and run the Hive client."""
    args = _build_parser().parse_args(argv)
    configure(args.log_level)

    # Import the GUI lazily so ``--help`` and headless imports do not need
    # raylib or a display.
    from hive_client.app.network import NetworkGame  # noqa: PLC0415 - lazy import
    from hive_client.ui.app import run  # noqa: PLC0415 - lazy GUI import

    network = NetworkGame(args.host, args.port, args.nick, None)
    try:
        with contextlib.suppress(KeyboardInterrupt):
            run(network, lobby=args.lobby)
    finally:
        network.close()
    return 0
