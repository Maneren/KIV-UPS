"""Hive game client."""

# Keep package import side-effect free; raylib is loaded lazily by cli.main.

from hive_client.cli import DEFAULT_HOST, DEFAULT_PORT, main

__all__ = ["DEFAULT_HOST", "DEFAULT_PORT", "main"]
