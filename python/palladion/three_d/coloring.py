"""What an author says of a surface's colour: one `color=`, or `color_by=` with a `palette=` and a `color_range=`."""

from __future__ import annotations

import inspect
import math

from palladion.core import ColorBy
from palladion.expr import Expr, call_site, trace
from palladion.theme.colors import srgb_to_linear
from palladion.theme.colors import color as _color
from palladion.theme.palettes import DEFAULT_PALETTE, palette_stops

_AXES = {"height": "z", "x": "x", "y": "y", "z": "z"}


def _refuse(message: str):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = call_site()
    raise DiagnosticError("SURFACE_COLOR_INVALID", message, file, line)


def _value(color_by, fn, what: str):
    """`color_by` as a ColorBy's value: an axis, or a formula of (u, v), or of the point (x, y, z) `fn` puts there."""
    if isinstance(color_by, str):
        if color_by not in _AXES:
            _refuse(f'{what}(color_by={color_by!r}): write "height", "x", "y", or a function of (u, v) or of (x, y, z)')
        return _AXES[color_by]
    if not callable(color_by) or isinstance(color_by, Expr):
        _refuse(f'{what}(color_by={color_by!r}): write "height", "x", "y", or a function of (u, v) or of (x, y, z)')
    if fn is None:
        _refuse(f"{what}(color_by=<function>): a mesh has no function to colour by; write \"height\", \"x\" or \"y\"")
    try:
        count = sum(p.kind in (p.POSITIONAL_ONLY, p.POSITIONAL_OR_KEYWORD) and p.default is p.empty
                    for p in inspect.signature(color_by).parameters.values())
    except (TypeError, ValueError):
        count = 2
    if count not in (2, 3):
        _refuse(f"{what}(color_by=<function of {count}>): it takes the surface's (u, v), or the point's (x, y, z)")
    out = trace(color_by if count == 2 else lambda u, v: color_by(*fn(u, v)), 2)
    if len(out) != 1:
        _refuse(f"{what}(color_by=<function>) gives {len(out)} numbers: it gives one, whose colour the palette has")
    return out[0]


def surface_color(node, fn, what: str, *, color, default, color_by, palette, color_range) -> None:
    """Colours `node`, whose function is `fn` (None for a mesh). With nothing stated `default` colours it: a colour,
    or "height" by the default palette."""
    if color is not None and (color_by is not None or palette is not None or color_range is not None):
        _refuse(f"{what}(color=..., color_by=...): color= gives the surface one colour, and color_by=, palette= and "
                "color_range= colour it by value: write one of the two")
    if color is None and color_by is None:
        if palette is not None or color_range is not None or default == "height":
            color_by = "height"
        else:
            color = default
    if color is not None:
        node.base_color = srgb_to_linear(_color(color))
        return
    value = _value(color_by, fn, what)
    try:
        stops, pairs = palette_stops(DEFAULT_PALETTE if palette is None else palette)
    except (ValueError, TypeError) as e:
        _refuse(f"{what}(palette=...): {e}")
    span = None
    if color_range is not None:
        try:
            low, high = (float(v) for v in color_range)
        except (TypeError, ValueError):
            _refuse(f"{what}(color_range={color_range!r}): the values of the palette's two ends, as two numbers")
        if not (math.isfinite(low) and math.isfinite(high)) or low == high:
            _refuse(f"{what}(color_range=({low:g}, {high:g})): two finite numbers, and not the same one")
        span = low, high
    if pairs:
        values = [v for _, v in stops]
        low, high = span = span or (values[0], values[-1])
        if low > high or values[0] < low or values[-1] > high:
            _refuse(f"{what}(palette=...): its values run from {values[0]:g} to {values[-1]:g}, beyond "
                    f"color_range=({low:g}, {high:g}): widen the range, or leave it out")
        stops = tuple((c, (v - low) / (high - low) if high > low else 0.0) for c, v in stops)
    node.color_by = ColorBy(value, tuple((tuple(c), min(max(p, 0.0), 1.0)) for c, p in stops), span)
    node.base_color = srgb_to_linear(min(stops, key=lambda s: abs(s[1] - 0.5))[0])  # what get_color answers
