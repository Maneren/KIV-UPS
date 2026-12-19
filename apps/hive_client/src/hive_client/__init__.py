"""Hive game client."""

# Keep package import side-effect free; raylib is loaded lazily by cli.main.

from hive_client.cli import DEFAULT_HOST as DEFAULT_HOST
from hive_client.cli import DEFAULT_PORT as DEFAULT_PORT
from hive_client.cli import main as main
