"""Parsing and formatting of server ``host:port`` addresses."""

from __future__ import annotations

__all__ = [
    "ENDPOINT_CHARS",
    "MAX_ENDPOINT_LENGTH",
    "MAX_HOST_LENGTH",
    "format_endpoint",
    "parse_endpoint",
]

MAX_HOST_LENGTH = 255
MAX_ENDPOINT_LENGTH = MAX_HOST_LENGTH + 7
ENDPOINT_CHARS = frozenset(chr(code) for code in range(0x21, 0x7F))
MIN_PORT = 1
MAX_PORT = 65535


def parse_endpoint(text: str) -> tuple[str, int] | None:
    """Return ``(host, port)`` from ``host:port`` or ``[host]:port`` text."""
    value = text.strip()
    if not value or not ENDPOINT_CHARS.issuperset(value):
        return None
    if value.startswith("["):
        host, sep, port_text = value[1:].partition("]:")
        if not sep:
            return None
    else:
        host, sep, port_text = value.rpartition(":")
        if not sep or ":" in host:
            return None
    if (
        not host
        or len(host) > MAX_HOST_LENGTH
        or not port_text.isascii()
        or not port_text.isdigit()
    ):
        return None
    port = int(port_text)
    if not MIN_PORT <= port <= MAX_PORT:
        return None
    return host, port


def format_endpoint(host: str, port: int) -> str:
    """Format ``host`` and ``port`` as an editable address string."""
    if ":" in host:
        return f"[{host}]:{port}"
    return f"{host}:{port}"
