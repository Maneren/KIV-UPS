"""Console logging setup for the Hive client."""

from __future__ import annotations

import logging
import sys

__all__ = ["DEFAULT_LOG_LEVEL", "LOG_FORMAT", "configure"]

DEFAULT_LOG_LEVEL = "INFO"
LOG_FORMAT = "%(asctime)s %(levelname)-8s %(name)s: %(message)s"


def configure(level: str = DEFAULT_LOG_LEVEL) -> None:
    """Send ``hive_client`` logs at ``level`` and above to stderr."""
    logger = logging.getLogger("hive_client")
    logger.setLevel(level.upper())
    if logger.handlers:
        return
    handler = logging.StreamHandler(sys.stderr)
    handler.setFormatter(logging.Formatter(LOG_FORMAT))
    logger.addHandler(handler)
