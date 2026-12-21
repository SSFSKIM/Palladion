"""A plane vector field sampled once in space. Motion stays in the package."""

from __future__ import annotations

import math
from fractions import Fraction
from types import MappingProxyType

import numpy as np

from palladion import expr as X
from palladion.compat import idioms
from palladion.geometry import Polygon
from palladion.geometry._space import times
from palladion.mobject import VMobject, as_point
from palladion.mobject.values import fold
from palladion.tex.matrix import KeyedGroup
from palladion.theme.colors import color as parse_color

from ._values import varies
from .regions import MovingRegion


def _near_steps(start, end, step):
    # Both bounds contribute rounding error,
    # especially when their difference is small. Don't snap a nonzero
    # span to zero, or guess a tick when the uncertainty reaches half a step.
    span = end - start
    n = round(span / step)
    tolerance = max(abs(start), abs(end), abs(span)) * Fraction(math.ulp(1.))
    if n and abs(span - n*step) <= tolerance < step/2:
        return n
    return None


def _coordinate(x):
    # Preserve simple rational pitches such as thirds whenever converting
    # back gives the exact authored float. Otherwise keep the binary value
    # (e.g. pi and pi/2 are exact multiples). No snapping by screen size.
    value = Fraction(x)
    simple = value.limit_denominator(65536)
    return simple if float(simple) == x else value


def _axis(spec, name):
    if len(spec) not in (2, 3) or varies(spec) or not all(math.isfinite(x) for x in spec):
        raise ValueError(f"VectorField {name}: give fixed finite (start, end[, step])")
    lo, hi, step = [_coordinate(float(v)) for v in (*spec, 1)[:3]]
    if step <= 0 or hi < lo:
        raise ValueError(f"VectorField {name}: use increasing bounds and a positive step")
    steps = _near_steps(lo, hi, step)
    return lo, step, 1 + (steps if steps is not None else (hi-lo)//step)


def _grid(axis, name):
    start, step, count = axis
    # Anchor the whole lattice at zero when it belongs on the grid. Just
    # snapping the zero sample leaves the neighbouring keys off by an ulp.
    tick = _near_steps(0, start, step)
    base = start if tick is None else tick*step
    sites = [float(base + i*step) for i in range(count)]
    sites[0] = float(start)
    if len(set(sites)) != count:
        raise ValueError(f"VectorField {name}: step too small for distinct sample positions")
    return sites


def _unit(u, v):
    # Normalize before squaring: field units need not be display units.
    if not varies((u, v)):
        length = math.hypot(u, v)
        if not math.isfinite(length):
            raise ValueError("VectorField requires finite vector magnitudes")
        return (u/length, v/length, length) if length else (0., 0., 0.)
    peak = X.maximum(abs(u), abs(v))
    divisor = X.where(peak > 0., peak, 1.)
    a, b = u / divisor, v / divisor
    norm = X.sqrt(a*a + b*b)
    safe = X.where(peak > 0., norm, 1.)
    return a / safe, b / safe, peak * norm


def _samples(x_range, y_range):
    xs, ys = _axis(x_range, "x_range"), _axis(y_range, "y_range")
    if xs[2] * ys[2] > 65536:
        raise ValueError("VectorField exceeds 65536 sites; increase x_range or y_range step")
    return _grid(xs, "x_range"), _grid(ys, "y_range"), float(min(xs[1], ys[1]))


def _outline(func, point, spacing, length_func):
    p = as_point(point)
    x, y, z = p
    u, v, w = as_point(func(p), "VectorField result")
    if varies((z, w)) or z != 0 or w != 0:
        raise ValueError("VectorField is planar; point and vector must have z=0")
    ux, uy, length = _unit(u, v)
    if length_func is None:
        size = .45 * spacing * fold(X.tanh(length))
    else:
        size = fold(length_func(length))
    dx, dy = fold(ux*size), fold(uy*size)

    def at(along, across):
        return (x + along*dx - across*dy, y + along*dy + across*dx, 0.)

    # Start at the centre of the tail; vertex 4 is the tip.
    vertices = [(x, y, 0.), at(0., -.052), at(.65, -.052), at(.65, -.19),
                at(1., 0.), at(.65, .19), at(.65, .052), at(0., .052)]
    return vertices, length


class _Silhouette(VMobject):
    # Each end and the next start within one outline were made from
    # the very same vertex. A nearby but different tail is a new arrow,
    # even when a zoom or translation puts it inside a join tolerance.
    def _structure(self, points):
        if points.dtype == object:
            return super()._structure(points)
        stop = len(points) // 4 * 4
        seams = np.arange(4, stop, 4)
        cuts = seams[np.any(points[seams - 1, :2] != points[seams, :2], axis=1)]
        bounds = [0, *cuts.tolist(), stop]
        return list(zip(bounds, bounds[1:])) if stop else []

    def _subpath_spans(self):
        return self._structure(self._pts)


class _MovingArrow(MovingRegion):
    def get_end(self):
        return self._vertex(4)


class _StaticArrow(Polygon):
    def get_end(self):
        return self.get_vertices()[4]


class ArrowVectorField(KeyedGroup):
    """One arrow at each (x, y) of a fixed grid, including on-grid endpoints.

    func takes a point (x,y,0) in field coordinates and returns two or
    three components (z must be zero). A tracker or time in its result
    moves the existing arrows. Zero vectors have no ink. By default
    length saturates below half a grid step; length_func receives the
    magnitude and returns a display length in scene units. Use identity
    for exact lengths. Colour interpolates over the *unscaled* magnitudes,
    clamped to magnitude_range, unless color fixes a single ink.

    arrows[x, y] is the existing mark. The lookup is read-only: marks
    can be styled, moved and reordered, but membership is fixed. For
    a different collection use VGroup(*field). get_vector(p) makes a
    new mark at p in the original coordinates, before group placement.
    """

    def __init__(self, func, *, x_range=(-6, 6), y_range=(-3, 3), length_func=None,
                 color=None, colors=("#408cd4", "#ffce70"), magnitude_range=(0., 2.), key=None):
        super().__init__(key=key)
        xs, ys, self.spacing = _samples(x_range, y_range)
        self.func = func
        self.length_func = length_func
        self.colors = tuple(map(parse_color, (color,) if color is not None else colors))
        self.low, self.high = map(float, magnitude_range)
        if not self.colors or not (math.isfinite(self.low) and math.isfinite(self.high) and self.low < self.high):
            raise ValueError("VectorField needs at least one color and an increasing finite magnitude_range")
        self._arrows = {(x, y): self.get_vector((x, y), key=self.child_key(f"at.{x},{y}"))
                        for y in ys for x in xs}
        self.add(*self._arrows.values())

    @property
    def arrows(self):
        return MappingProxyType(self._arrows)

    def _set_members(self, members):
        if len(members) != len(self._arrows) or set(map(id, members)) != set(map(id, self._arrows.values())):
            raise ValueError("VectorField has a fixed grid; use VGroup(*field) to edit membership")
        super()._set_members(members)

    @staticmethod
    def scale_func(func, scalar):
        """Scale the physical field before applying the display length and colour map."""
        return lambda p: times(as_point(func(p)), scalar)

    @staticmethod
    def silhouette(func, *, color, x_range=(-6, 6), y_range=(-3, 3), key=None):
        """One path for a static, single-colour background, using default lengths.

        Unlike a field with individual marks, this path has one paint,
        one transform and no independently editable arrows.
        """
        xs, ys, spacing = _samples(x_range, y_range)
        outlines = []
        for y in ys:
            for x in xs:
                vertices, length = _outline(func, (x, y), spacing, None)
                if varies(length):
                    raise ValueError("silhouette requires a static field; use VectorField for live arrows")
                if length:
                    outlines.append(vertices)
        path = _Silhouette(key=key, fill_opacity=1., stroke_width=0., color=color)
        if outlines:
            # Construct all closed subpaths together; appending to a long
            # path once per site makes building a dense field quadratic.
            points = np.asarray(outlines)
            a = points.reshape(-1, 3)
            b = np.roll(points, -1, axis=1).reshape(-1, 3)
            path.set_anchors_and_handles(a, (2*a + b)/3, (a + 2*b)/3, b)
        return path

    def _paint(self, magnitude):
        rgb = self.colors[0]
        if len(self.colors) == 1:
            return rgb
        step = (self.high - self.low) / (len(self.colors) - 1)
        for i, (a, b) in enumerate(zip(self.colors, self.colors[1:])):
            t = X.minimum(1., X.maximum(0., (magnitude - self.low) / step - i))
            rgb = tuple(v + (y-x)*t for v, x, y in zip(rgb, a, b))
        return tuple(map(fold, rgb))

    def get_vector(self, point, *, key=None):
        vertices, length = _outline(self.func, point, self.spacing, self.length_func)
        style = dict(stroke_width=0., fill_opacity=1., key=key)
        mark = _MovingArrow(vertices, **style) if varies(vertices) else _StaticArrow(*vertices, **style)
        mark.node.fill_color = self._paint(length)
        mark.node.visible = fold(X.where(length > 0, 1., 0.))
        return mark


idioms.install(ArrowVectorField, "class:ArrowVectorField")
VectorField = ArrowVectorField
__all__ = ["ArrowVectorField", "VectorField"]
