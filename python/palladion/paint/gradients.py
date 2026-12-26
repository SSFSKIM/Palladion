"""Gradients as an author writes them (C2): colours, wherever a colour goes.

A `Gradient` is a value and draws nothing by itself. A shape that takes one gets nodes of its own for it
(`paint/node.py`), so the same gradient can be given to many shapes, and each is then animated by itself.

It lies in a **frame**: the box of the shape it paints, as that is at each instant (the default); the box of something
else (`across=`), as it stands before the timeline; or a place in the scene (`start=` and `end=`, `at=`), from where it goes
with its shape. In a box, places run from -1 to 1 from its middle to its sides, as Manim's directions do."""

from __future__ import annotations

import math
from collections.abc import Mapping
from typing import NamedTuple

import numpy as np

from palladion.expr import Expr
from palladion.theme.colors import Color, LiveColor, color, is_color, linear_to_srgb, srgb_to_linear
from palladion.theme.constants import DOWN, ORIGIN
from palladion.theme.tokens import named

MIXES = ("oklab", "srgb", "linear")
SPREADS = ("pad", "repeat", "reflect")


class Stop(NamedTuple):
    """A colour (encoded sRGB) and its opacity at a place from 0 to 1."""

    at: float | Expr
    color: Color
    opacity: float | Expr = 1.0


def _number(v, what: str):
    if isinstance(v, Expr):
        return v
    if isinstance(v, bool) or not isinstance(v, (int, float, np.integer, np.floating)):
        raise TypeError(f"{what} is a number, not {v!r}")
    if not math.isfinite(v):
        raise ValueError(f"{what} is finite, not {v}")
    return float(v)


def _share(v, what: str):
    v = _number(v, what)
    if isinstance(v, float) and not 0.0 <= v <= 1.0:
        raise ValueError(f"{what} lies from 0 to 1, not at {v:g}")
    return v


def _with_opacity(c) -> tuple:
    """A colour, whose own opacity counts (`"#ffffff66"`), or a pair of a colour and its opacity: `(GOLD, .4)`."""
    if isinstance(c, Paint):
        raise TypeError(f"a gradient is made of colours, and one of these is {c!r}")
    if isinstance(c, (tuple, list)) and not isinstance(c, (Color, LiveColor)) and len(c) == 2:
        return color(c[0]), _share(c[1], "a colour's opacity")
    c = color(c)
    return c, getattr(c, "_alpha", 1.0)


def _stops(colors) -> tuple[Stop, ...]:
    if len(colors) == 1 and isinstance(colors[0], str) and not is_color(colors[0]):  # a token's several colours
        got = named(colors[0], "a gradient")
        colors = got if isinstance(got, tuple) and not isinstance(got, (Color, LiveColor)) else colors
    if len(colors) == 1 and isinstance(colors[0], Mapping):
        items = [(_share(at, "a colour's place"), c) for at, c in colors[0].items()]
        for (a, _), (b, _) in zip(items, items[1:]):
            if isinstance(a, float) and isinstance(b, float) and b < a:
                raise ValueError(f"the places of a gradient's colours rise, and {b:g} comes after {a:g}")
    else:
        if len(colors) == 1 and isinstance(colors[0], (list, tuple)) and not isinstance(colors[0], (Color, LiveColor)):
            raise TypeError("write the colours one after another, `LinearGradient(a, b, c)`, or with their places, "
                            "`LinearGradient({0: a, .7: b, 1: c})`")
        items = [(k / max(len(colors) - 1, 1), c) for k, c in enumerate(colors)]
    if not items:
        raise ValueError("a gradient has a colour at least")
    return tuple(Stop(at, *_with_opacity(c)) for at, c in items)


def _vector(v, what: str) -> tuple:
    if isinstance(v, Expr) or np.ndim(v) == 0 or len(v) not in (2, 3):
        raise TypeError(f"{what} has two or three components, not {v!r}")
    return tuple(_number(x, what) for x in v[:2])


class Paint:
    """What an author gives where a colour goes and is none: a gradient, a picture."""


class Gradient(Paint):
    """What every gradient has: its `stops`, how colours mix between them and what lies beyond the ends. Its geometry is
    two circles, `(x, y, radius)`, in its frame: coordinate 0 of its colours lies on the first, 1 on the second; of a
    linear one the radii don't count."""

    radial = False
    along_sheen = False  # whether it is a list of colours, which lies as `set_sheen_direction` says

    grainy = False  # whether any was ever given a grain

    def __init__(self, colors, mix: str, spread: str, across, grain):
        if mix not in MIXES:
            raise ValueError(f"mix is one of {', '.join(map(repr, MIXES))}, not {mix!r}")
        if spread not in SPREADS:
            raise ValueError(f"spread is one of {', '.join(map(repr, SPREADS))}, not {spread!r}")
        self.stops, self.mix, self.spread, self.across = _stops(colors), mix, spread, across
        self.in_scene = False  # whether `ends` are the scene's, not a box's
        self.grain = _share(grain, "a gradient's grain")
        if self.grained():
            Gradient.grainy = True

    def grained(self) -> bool:
        return isinstance(self.grain, Expr) or self.grain != 0

    def _made(self) -> str:
        return ", ".join(repr(s.color) if s.opacity == 1.0 else repr((s.color, s.opacity)) for s in self.stops)

    def __repr__(self) -> str:
        return f"{type(self).__name__}({self._made()}{f', grain={self.grain!r}' if self.grained() else ''})"

    def key(self) -> tuple:
        """Everything it says: two gradients of one key paint alike."""
        return (type(self).__name__, self.stops, self.ends, self.mix, self.spread, self.grain, self.in_scene, None if self.across is None else id(self.across))

    def __eq__(self, other) -> bool:
        if not isinstance(other, Gradient):
            return NotImplemented
        return self is other or (not any(isinstance(x, Expr) for g in (self, other) for x in g._numbers())
                                 and self.key() == other.key())

    __hash__ = object.__hash__

    def _numbers(self) -> list:
        return [x for s in self.stops for x in (s.at, *s.color, s.opacity)] + [x for end in self.ends for x in end] + [self.grain]

    def with_count(self, count: int) -> tuple[Stop, ...]:
        """Its stops as `count` of them that paint the same, so that it can turn into a gradient of so many."""
        have = len(self.stops)
        if count < have:
            raise ValueError(f"{self!r} has {have} colours, more than {count}")
        if have == 1:
            return tuple(self.stops[0]._replace(at=k / max(count - 1, 1)) for k in range(count))
        out, gaps = [], have - 1
        for k, (a, b) in enumerate(zip(self.stops, self.stops[1:])):
            out.append(a)
            more = (count - have) * (k + 1) // gaps - (count - have) * k // gaps
            out.extend(self._between(a, b, (j + 1) / (more + 1)) for j in range(more))
        return (*out, self.stops[-1])

    def _between(self, a: Stop, b: Stop, p: float) -> Stop:
        """What it paints at the share `p` of the way from one stop to the next."""
        numbers = (a.at, *a.color, a.opacity, b.at, *b.color, b.opacity)
        if any(isinstance(x, Expr) for x in numbers):
            return a  # a second stop there: it paints the same, and only turns less evenly
        if self.grained():  # one between would have grains of its own colour
            return a
        opacity = a.opacity + p * (b.opacity - a.opacity)
        # Colours weigh by their opacity (PaintUse's gradients are premultiplied).
        w = p if opacity == 0 else p * b.opacity / opacity
        x, y = (_mixing(s.color, self.mix) for s in (a, b))
        mixed = _encoded([u + w * (v - u) for u, v in zip(x, y, strict=True)], self.mix)
        return Stop(a.at + p * (b.at - a.at), Color([min(max(v, 0.0), 1.0) for v in mixed]), opacity)


class LinearGradient(Gradient):
    """Colours along a line: `LinearGradient("#0b1d4a", "#f7a072")` runs from the top of the shape to its bottom.

    `direction` is the way it runs through the shape's box, from side to side or, for one like `UR`, from corner to
    corner. A dict says where each colour lies, from 0 to 1, and a pair gives a colour an opacity:
    `LinearGradient({0: NIGHT, .7: ROSE, 1: (GOLD, .5)})`. `across=` another object, a group for one, lets several
    shapes share the light: give each the same gradient. `start=` and `end=`, two points of the scene as the shape stands then, place
    it instead; it goes with the shape from there.
    `mix` is the space in which colours mix: "oklab", "srgb" or "linear". `spread` is what lies beyond the ends: "pad",
    "repeat" or "reflect". `grain`, from 0 to 1, breaks the ways between the colours up in grains of them."""

    def __init__(self, *colors, direction=DOWN, start=None, end=None, across=None, mix: str = "oklab",
                 spread: str = "pad", grain=0):
        super().__init__(colors, mix, spread, across, grain)
        if (start is None) != (end is None):
            raise ValueError("start and end, the points between which a gradient runs, come together")
        if start is not None:
            if across is not None or direction is not DOWN:
                raise ValueError("start and end say where a gradient lies: leave out direction and across")
            self.in_scene = True
            self.ends = (*_vector(start, "start"), 0.0), (*_vector(end, "end"), 0.0)
        else:
            x, y = _vector(direction, "direction")
            if x == 0.0 and y == 0.0:
                raise ValueError("a gradient's direction is not ORIGIN: UP, RIGHT, UR and the like")
            self.ends = (-x, -y, 0.0), (x, y, 0.0)


class RadialGradient(Gradient):
    """Colours from the middle out: `RadialGradient("#fffbe0", "#ffd070")` runs from the centre of the shape to its sides.

    `center`, `focus` (where the first colour lies) and `radius` count in halves of the shape's box: `center=UP` is the
    middle of its top side, `focus=.4*UL` a highlight up on the left, `radius=1` reaches the sides. `at=`, a point of
    the scene as the shape stands then, places it instead, with `radius` in units; it goes with the shape from there. Colours, `across`, `mix`, `spread` and `grain` are as in
    `LinearGradient`. One that ends in `(color, 0)` is a soft light."""

    radial = True

    def __init__(self, *colors, center=ORIGIN, radius=1.0, focus=None, at=None, across=None, mix: str = "oklab",
                 spread: str = "pad", grain=0):
        super().__init__(colors, mix, spread, across, grain)
        if at is not None:
            if across is not None or center is not ORIGIN:
                raise ValueError("at= says where a gradient lies: leave out center and across")
            self.in_scene, center = True, at
        c = _vector(center, "at" if self.in_scene else "center")
        radius = _number(radius, "radius")
        if isinstance(radius, float) and radius <= 0:
            raise ValueError(f"a gradient's radius is more than 0, not {radius:g}")
        f = c if focus is None else _vector(focus, "focus")
        self.ends = (*f, 0.0), (*c, radius)


# -- the spaces colours mix in ---------------------------------------------------------------------------------------
_TO_LMS = np.array([[0.4122214708, 0.5363325363, 0.0514459929], [0.2119034982, 0.6806995451, 0.1073969566],
                    [0.0883024619, 0.2817188376, 0.6299787005]])
_TO_LAB = np.array([[0.2104542553, 0.7936177850, -0.0040720468], [1.9779984951, -2.4285922050, 0.4505937099],
                    [0.0259040371, 0.7827717662, -0.8086757660]])


def _mixing(c, mix: str) -> list[float]:
    if mix == "srgb":
        return [float(v) for v in c]
    lin = srgb_to_linear(c)
    return list(lin) if mix == "linear" else list(_TO_LAB @ np.cbrt(_TO_LMS @ np.array(lin)))


def _encoded(v, mix: str) -> list[float]:
    if mix == "srgb":
        return list(v)
    lin = v if mix == "linear" else np.linalg.solve(_TO_LMS, np.linalg.solve(_TO_LAB, np.array(v)) ** 3)
    return [float(x) for x in linear_to_srgb(tuple(float(max(x, 0.0)) for x in lin))]


def with_stops(gradient: Gradient, stops) -> Gradient:
    """`gradient` with other colours, all else as it was."""
    out = object.__new__(type(gradient))
    out.__dict__.update(gradient.__dict__)
    out.stops = tuple(stops)
    return out


def as_gradient(paint, like: Gradient) -> Gradient:
    """`paint`, a gradient or a colour, as a gradient that `like` can turn into or come from: a colour is `like` with
    that colour everywhere."""
    if isinstance(paint, Gradient):
        return paint
    c = color(paint)
    return with_stops(like, (Stop(s.at, c, 1.0) for s in like.stops))


def gradient_of(radial: bool, stops, ends, mix: str, spread: str, across, in_scene: bool, grain=0) -> Gradient:
    """The gradient that says just this, as a shape's node holds it."""
    out = object.__new__(RadialGradient if radial else LinearGradient)
    out.stops, out.ends, out.mix, out.spread = tuple(stops), ends, mix, spread
    out.across, out.in_scene, out.grain = across, in_scene, grain
    return out


def faded(gradient: Gradient, to, share: float) -> Gradient:
    """`gradient` with each of its colours `share` of the way to the colour `to`, in encoded sRGB (Manim's `fade_to`)."""
    from palladion.theme.colors import interpolate_color

    return with_stops(gradient, (s._replace(color=interpolate_color(s.color, to, share)) for s in gradient.stops))


def from_list(colors, direction) -> LinearGradient:
    """Manim's list of colours: evenly along the sheen's direction."""
    out = LinearGradient(*colors, direction=direction)
    out.along_sheen = True
    return out


__all__ = ["LinearGradient", "RadialGradient"]
