"""Palettes: colours in order, for a surface coloured by value and for a gradient (C5, C2).

A palette is a tuple of `(colour, place)` stops, sRGB-encoded colours at places that rise from 0 to 1; between two stops
colours mix in OKLab. `viridis`, `magma`, `inferno`, `plasma`, `cividis` and `coolwarm` are Matplotlib's maps of those names,
by nine of their colours (coolwarm: Kenneth Moreland's diverging map; the others: CC0)."""

from __future__ import annotations

import numpy as np

from .colors import Color, color, linear_to_srgb, srgb_to_linear

DEFAULT_PALETTE = "lagoon"


def _even(*colors: str) -> tuple[tuple[Color, float], ...]:
    return tuple((Color(c), k / (len(colors) - 1)) for k, c in enumerate(colors))


PALETTES: dict[str, tuple[tuple[Color, float], ...]] = {
    # Blue depths through a bright shore to warm heights: reads as height without a legend, on black.
    "lagoon": tuple((Color(c), p) for c, p in (("#1b2fc4", 0.0), ("#1f7ef2", 0.30), ("#35c8f5", 0.56),
                                               ("#a8f0dc", 0.74), ("#ffd766", 0.88), ("#ff9d3c", 1.0))),
    # Even steps of lightness: for values to be compared.
    "viridis": _even("#440154", "#472d7b", "#3b528b", "#2c728e", "#21918c", "#28ae80", "#5ec962", "#addc30", "#fde725"),
    "magma": _even("#000004", "#1d1147", "#51127c", "#832681", "#b73779", "#e75263", "#fc8961", "#fec488", "#fcfdbf"),
    "inferno": _even("#000004", "#210c4a", "#57106d", "#89226a", "#bb3755", "#e35932", "#f98d0a", "#f9ca32", "#fcffa4"),
    "plasma": _even("#0d0887", "#4c02a1", "#7e03a8", "#a92396", "#cb4778", "#e66c5c", "#f89441", "#fdc328", "#f0f921"),
    "cividis": _even("#00224e", "#1a386f", "#434e6c", "#61656f", "#7c7b78", "#9b9376", "#bbad6c", "#ddc958", "#fee838"),
    # Two ways from a neutral middle: for values on either side of one.
    "coolwarm": _even("#3b4cc0", "#6282ea", "#8db0fe", "#b9d0f9", "#dddcdc", "#f5c4ac", "#f4987a", "#dd5f4b", "#b40426"),
    "grey": _even("#262626", "#f2f2f2"),
}


def palette_stops(palette) -> tuple[tuple[tuple[Color, float], ...], bool]:
    """The stops of `palette`, and whether their places are values rather than shares of a range: a name of `PALETTES`
    or a list of colours is spread over a range from 0 to 1, and a list of `(colour, value)` pairs says where each
    colour lies. Raises ValueError, saying what to write."""
    if isinstance(palette, str):
        if palette not in PALETTES:
            raise ValueError(f"there is no palette {palette!r}: write one of {', '.join(map(repr, PALETTES))}, or a list "
                             "of colours")
        return PALETTES[palette], False
    items = list(palette)
    if not items:
        raise ValueError("a palette has a colour at least")
    pairs = [isinstance(x, (tuple, list)) and len(x) == 2 for x in items]
    if any(pairs):
        if not all(pairs):
            raise ValueError("a palette is a list of colours or a list of (colour, value) pairs, not some of each")
        stops = tuple((color(c), float(v)) for c, v in items)
        for (_, a), (_, b) in zip(stops, stops[1:]):
            if not a <= b:
                raise ValueError(f"a palette's values rise, and {b:g} comes after {a:g}")
        if any(v != v or v in (float("inf"), float("-inf")) for _, v in stops):
            raise ValueError("a palette's values are finite numbers")
        return stops, True
    colors = [color(c) for c in items]
    return tuple((c, k / max(len(colors) - 1, 1)) for k, c in enumerate(colors)), False


_LMS = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]])
_LAB = np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .7827717662, -.8086757660]])


def oklab_mix(a, b, t: float) -> tuple:
    """Two linear colours mixed in OKLab."""
    def lab(c):
        return _LAB @ np.cbrt(_LMS @ np.array(c, float))
    m = lab(a) + (lab(b) - lab(a)) * t
    return tuple(np.clip(np.linalg.solve(_LMS, np.linalg.solve(_LAB, m) ** 3), 0, 1).tolist())


def mixed(t: float, stops):
    """The colour at `t` of a palette's stops, mixed in OKLab; past its ends the end's."""
    t = min(max(t, stops[0][1]), stops[-1][1])
    for (a, p), (b, q) in zip(stops, stops[1:]):
        if t in (p, q):
            return a if t == p else b
        if t < q:
            return linear_to_srgb(oklab_mix(srgb_to_linear(a), srgb_to_linear(b), (t - p) / ((q - p) or 1.0)))
    return stops[-1][0]


__all__ = ["DEFAULT_PALETTE", "PALETTES", "mixed", "oklab_mix", "palette_stops"]
