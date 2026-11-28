"""Text measuring, wrapping, and aligned drawing for the raylib UI."""

from __future__ import annotations

from typing import NamedTuple

from pyray import Color, draw_text, measure_text

from hive_client.ui.geometry import Vec2

__all__ = [
    "CENTER",
    "CENTER_LEFT",
    "CENTER_RIGHT",
    "TOP_CENTER",
    "TOP_LEFT",
    "TOP_RIGHT",
    "Anchor",
    "draw_text_at",
    "text_width",
    "wrap_text",
]


class Anchor(NamedTuple):
    """Fraction of the drawn text extent that sits at the given position."""

    x: float
    y: float


TOP_LEFT = Anchor(0.0, 0.0)
TOP_CENTER = Anchor(0.5, 0.0)
TOP_RIGHT = Anchor(1.0, 0.0)
CENTER_LEFT = Anchor(0.0, 0.5)
CENTER = Anchor(0.5, 0.5)
CENTER_RIGHT = Anchor(1.0, 0.5)


def text_width(text: str, font_size: int) -> float:
    """Return the rendered width of ``text``."""
    return float(measure_text(text, font_size))


def wrap_text(
    text: str,
    max_width: float,
    font_size: int,
    *,
    continuation_indent: str = "  ",
) -> list[str]:
    """
    Split ``text`` into lines no wider than ``max_width``.

    Lines starting with a ``"* "`` bullet indent their continuations to align
    with the bullet text.
    """
    if not text:
        return [""]

    indent = continuation_indent if text.startswith("* ") else ""
    lines: list[str] = []
    current = ""

    for word in text.split():
        candidate = word if not current else f"{current} {word}"
        if not current or measure_text(candidate, font_size) <= max_width:
            current = candidate
        else:
            lines.append(current)
            current = indent + word

    lines.append(current)
    return lines


def draw_text_at(
    text: str,
    pos: Vec2,
    font_size: int,
    color: Color,
    anchor: Anchor = TOP_LEFT,
) -> None:
    """Draw ``text`` so that ``anchor`` of its extent lands on ``pos``."""
    x = pos.x - text_width(text, font_size) * anchor.x
    y = pos.y - font_size * anchor.y
    draw_text(text, int(x), int(y), font_size, color)
