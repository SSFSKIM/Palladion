"""Manim's style keywords on a handle's node (C3 AD12).

`color` sets fill and stroke colour, as Manim's `set_color` does; the others set one
property each. Manim's `stroke_width` w is w · 0.01 units at the default frame (AD4).
"""

from __future__ import annotations

from palladion.theme.colors import color as _color

STROKE_WIDTH_UNIT = 0.01

STYLE_KEYWORDS = ("color", "fill_color", "fill_opacity", "stroke_color", "stroke_width", "stroke_opacity")


def apply_style(node, *, color=None, fill_color=None, fill_opacity=None, stroke_color=None, stroke_width=None,
                stroke_opacity=None):
    """Sets the given style keywords on a core shape node; returns it."""
    if color is not None:
        node.fill_color = node.stroke_color = _color(color)
    if fill_color is not None:
        node.fill_color = _color(fill_color)
    if stroke_color is not None:
        node.stroke_color = _color(stroke_color)
    if fill_opacity is not None:
        node.fill_opacity = fill_opacity
    if stroke_opacity is not None:
        node.stroke_opacity = stroke_opacity
    if stroke_width is not None:
        node.stroke_width = stroke_width * STROKE_WIDTH_UNIT
    return node
