"""One scale from value to colour (package.fbs ColorScale), as a node: a tracker whose value is the range, the number of its
first colour and that of its last. It draws nothing; a formula reads the colour of a value from it (`color`), and a surface
that is coloured by a number wears it (`Surface.color_scale`)."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.ir import schema_fb as fb

from . import tables
from .nodes import MIXES, GradientStop, Prop, StopList, Tracker

P = fb.PropertyId
MOST = 1e30  # a number larger than this is none (cpp/eval/include/palladion/eval/scales.h kMost)

# Between linear light and OKLab, as the engine has them (cpp/eval/include/palladion/eval/stop_colours.h).
_CONES_OF = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]])
_LAB_OF = np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .7827717662, -.8086757660]])
_CONES_FROM = np.array([[1, .3963377774, .2158037573], [1, -.1055613458, -.0638541728], [1, -.0894841775, -1.2914855480]])
_LIGHT_FROM = np.array([[4.0767416621, -3.3077115913, .2309699292], [-1.2684380046, 2.6097574011, -.3413193965], [-.0041960863, -.7034186147, 1.7076147010]])


def into(color, mix: str) -> np.ndarray:
    """An encoded colour in the space that `mix` names."""
    c = np.asarray(color, float)
    if mix != "srgb":
        c = np.where(c <= .04045, c / 12.92, ((np.maximum(c, 0) + .055) / 1.055) ** 2.4)
    return _LAB_OF @ np.cbrt(_CONES_OF @ c) if mix == "oklab" else c


def out_of(c: np.ndarray, mix: str) -> np.ndarray:
    """The encoded colour, held to what a screen has, of one in that space."""
    if mix == "oklab":
        c = _LIGHT_FROM @ (_CONES_FROM @ c) ** 3
    c = np.clip(c, 0, 1)
    return c if mix == "srgb" else np.where(c <= .0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - .055)


class ColorScale(Tracker):
    """`stops`: (encoded colour, place from 0 to 1) pairs, places rising; two at one place are an edge. `ratio`: places are even
    by ratio. `missing`: the colour of what has no value; without one, what has none has no colour, and what has no other isn't
    drawn there."""

    KIND = fb.NodeKind.ColorScale
    value = Prop(P.ScaleRange, 2)
    fill_color = Prop(P.FillColor, 3)  # of what has no value, where `opacity` is 1
    columns = (tables.Column("color", "color", 4),)

    def __init__(self, stops, *, mix: str = "oklab", ratio: bool = False, missing=None, **kw):
        self.stops = tuple((tuple(float(x) for x in c), float(p)) for c, p in stops)
        self.mix, self.ratio, self.missing = mix, bool(ratio), None if missing is None else tuple(float(x) for x in missing)
        colors = []
        for c, p in self.stops:
            s = GradientStop()
            s.offset, s.fill_color = p, c
            colors.append(s)
        super().__init__(StopList(*colors), **kw)
        self.opacity = 0.0 if missing is None else 1.0
        if missing is not None:
            self.fill_color = self.missing
        tables.made = True  # so that what is read of it brings it onto the scene

    def color(self, value, low, high) -> tuple[X.Expr, ...]:
        """Red, green and blue of `value` where the range is from `low` to `high`, each a number or an expression,
        sRGB-encoded."""
        at = tuple(map(X.lift, (value, low, high)))
        return tuple(X.Expr(X.Op.ScaleColor, X.Type.F64, at, 0.0, 0, tables.ColumnTarget(self, 0, k)) for k in range(3))

    def expressions(self) -> list:
        """What a table has, here none beside its properties."""
        return []

    def worked_out(self, target: tables.ColumnTarget, at) -> float:
        """What a leaf that reads `target` gives at a value, a low and a high (cpp/eval/include/palladion/eval/scales.h)."""
        return self.at(*map(float, at))[target.component]

    def at(self, value: float, low: float, high: float) -> tuple[float, ...]:
        """Red, green, blue and opacity of `value` where the range is from `low` to `high`."""
        with np.errstate(all="ignore"):
            v, low, high = np.float64(value), np.float64(low), np.float64(high)
            places = np.array([p for _, p in self.stops])
            spans = max(abs(low), abs(high)) <= MOST and (low == high or not self.ratio or low * high > 0)
            t = np.float64("nan") if not (spans and abs(v) <= MOST) else np.float64(0.5) if low == high else \
                np.log(v / low) / np.log(high / low) if self.ratio else (v - low) / (high - low)
            # Told in 32 bits, and the number that a stop is at is on the side of the greater ones (ColourScale::edge).
            edges = np.float32(low * (high / low) ** places if self.ratio else low + places * (high - low))
            passed = places <= t if low == high else (np.float32(v) >= edges) != (high < low)
        if np.isnan(t):
            return (float("nan"),) * 3 + (0.0,) if self.missing is None else (*self.missing, 1.0)
        i = max(int(np.count_nonzero(passed)) - 1, 0)
        (a, start), (b, end) = self.stops[i], self.stops[min(i + 1, len(self.stops) - 1)]
        s = min(max((float(t) - start) / (end - start), 0.0), 1.0) if end > start else 0.0
        a, b = into(a, self.mix), into(b, self.mix)
        return (*map(float, out_of(a + (b - a) * s, self.mix)), 1.0)


def write(emitter, n: ColorScale) -> tuple[int, int]:
    """The kind of a ColorScale, by the scene's emitter."""
    b = emitter.b
    fb.ColorScaleStart(b)
    fb.ColorScaleAddStops(b, emitter.node_index[id(n.children[0])])
    fb.ColorScaleAddInterpolation(b, MIXES[n.mix])
    fb.ColorScaleAddSpacing(b, fb.ScaleSpacing.Ratio if n.ratio else fb.ScaleSpacing.Even)
    return n.KIND, fb.ColorScaleEnd(b)
