"""Ready-made solids under Manim's names: a sphere, boxes, a cylinder, a cone, a torus, a dot, a line, an arrow (C5).

Each is a fixed mesh (`shapes.py`) that its node moves, turns and stretches to its size. So a radius, a height or an
end may follow a value (`Sphere(radius=r.value)`, `Line3D(a.live.get_center(), b.live.get_center())`), any number of
like solids share one mesh in the package, and each frame stands alone. Where a size changes the shape and not only
its scale (a rounded edge, a torus's tube beside its ring) it is a number.

They are lit, opaque and closed, with exact normals. The number of sides follows the size, so that an outline is within
a tenth of a pixel of round in a 4K picture eight units high; `resolution=` states it, as faces round (Manim's pair is
taken by its first number)."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import Group, Surface
from palladion.expr import call_site
from palladion.mobject.owner import Owner
from palladion.mobject.values import as_point, fold, is_expr, point
from palladion.theme import constants as C
from palladion.theme.colors import BLUE, WHITE

from . import placing, shapes
from .coloring import SurfaceHandle, surface_color
from .placing import add, is_live, mul

_LIVE_SIDES = 128  # of a round thing whose size is not known when it is made
_SHORT = 1e-6  # of a line between two moving points, which may meet


def _refuse(message: str):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = call_site()
    raise DiagnosticError("SOLID_INVALID", message, file, line)


def _size(value, what: str, name: str, *, least_open: bool = True):
    """A length: a number above 0 (at least 0 where `least_open` is False), or one that follows a value."""
    v = fold(value)
    if is_expr(v):
        return v
    if not isinstance(v, float) or not math.isfinite(v) or v < 0 or least_open and v == 0:
        _refuse(f"{what}({name}={value!r}): a length {'above 0' if least_open else 'of 0 or more'}, or one that follows a "
                "value")
    return v


def _number(value, what: str, name: str, why: str):
    if is_expr(fold(value)):
        _refuse(f"{what}({name}=...) follows a value, which it cannot: {why}")
    return fold(value)


def _sides(resolution, radius, what: str) -> int:
    if resolution is None:
        return _LIVE_SIDES if is_live(radius) else shapes.sides_for(float(radius))
    n = resolution[0] if isinstance(resolution, (tuple, list)) else resolution
    if isinstance(n, bool) or not isinstance(n, (int, np.integer)) or n < 3:
        _refuse(f"{what}(resolution={resolution!r}): the number of faces round it, a whole number of at least 3")
    return int(n)


def _direction(direction, what: str):
    d = as_point(direction, "direction")
    if is_live(*d):
        length = X.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2])
    elif not (length := float(np.linalg.norm(d.astype(float)))):
        _refuse(f"{what}(direction={direction!r}) has no direction: its length is 0")
    return placing.direction_turn(d, length)


class Solid(SurfaceHandle):
    """A mesh drawn moved, turned and stretched: what the solids below are."""

    def __init__(self, shape, *, place=(0., 0., 0.), turn=(0., 0., 0., 1.), size=(1., 1., 1.), color=None, default=BLUE,
                 opacity=None, metalness: float = 0.0, roughness: float = 0.5, casts_shadows: bool = True,
                 key: str | None = None):
        what = type(self).__name__
        node = Surface(mesh=shape.mesh, casts_shadows=casts_shadows, key=key, type_name=what.lstrip("_"))
        surface_color(node, what, color=color, default=default, color_by=None, palette=None, color_range=None)
        node.metalness, node.roughness = metalness, roughness
        if opacity is not None:
            node.opacity = opacity
            node.double_sided = is_expr(fold(opacity)) or fold(opacity) < 1  # its far side shows through
        node.translation, node.rotation, node.scale = tuple(place), tuple(turn), tuple(size)
        super().__init__(node)


class Sphere(Solid):
    """`Sphere(radius=1)` about `center`."""

    _FORM = ((0., 0., 1.),)

    def __init__(self, center=C.ORIGIN, radius=1, *, resolution=None, **kwargs):
        r = _size(radius, type(self).__name__, "radius")
        super().__init__(shapes.sphere(_even(_sides(resolution, r, type(self).__name__))),
                         place=as_point(center, "center"), size=(r, r, r), **kwargs)


def _even(n: int) -> int:
    return n + n % 2


class Dot3D(Sphere):
    """A small ball that marks a point of the scene."""

    def __init__(self, point=C.ORIGIN, radius=0.08, color=WHITE, **kwargs):
        super().__init__(point, radius, color=color, **kwargs)


class Box(Solid):
    """`Box(width, depth, height)`: along x, y and z, about the origin. `bevel=` rounds its edges and corners by that
    radius, which then stays one size: of a box with a bevel the lengths are numbers."""

    def __init__(self, width=1, depth=1, height=1, bevel=0, **kwargs):
        what = type(self).__name__
        size = [_size(v, what, name) for v, name in ((width, "width"), (depth, "depth"), (height, "height"))]
        r = _number(_size(bevel, what, "bevel", least_open=False), what, "bevel", "a rounded edge changes the shape")
        if not r:
            super().__init__(shapes.box(), size=size, **kwargs)
            return
        if is_live(*size):
            _refuse(f"{what}(bevel={bevel!r}): a side that follows a value would stretch the rounding with it: leave the "
                    "bevel out, or make the lengths numbers and scale the whole box")
        if 2 * r > min(size) * (1 + 1e-12):
            _refuse(f"{what}(bevel={bevel!r}): at most half its shortest side, {min(size) / 2:g}")
        super().__init__(shapes.rounded_box(*size, r, max(2, math.ceil(shapes.sides_for(r) / 4))), **kwargs)


class Cube(Box):
    """`Cube(side_length=2)`, Manim's, but opaque unless `opacity=` says otherwise."""

    def __init__(self, side_length=2, **kwargs):
        super().__init__(side_length, side_length, side_length, **kwargs)


class Prism(Box):
    """Manim's name for a box, `Prism(dimensions=(3, 2, 1))` along x, y and z."""

    def __init__(self, dimensions=(3, 2, 1), **kwargs):
        super().__init__(*dimensions, **kwargs)


class Cylinder(Solid):
    """`Cylinder(radius=1, height=2, direction=P.OUT)`, about the origin, its axis along `direction`. Closed at its
    ends."""

    _FORM = ((-.5, 1., 0.), (.5, 1., 0.))

    def __init__(self, radius=1, height=2, direction=C.OUT, *, resolution=None, **kwargs):
        what = type(self).__name__
        r, h = _size(radius, what, "radius"), _size(height, what, "height")
        super().__init__(shapes.cylinder(_sides(resolution, r, what)), turn=_direction(direction, what), size=(r, r, h),
                         **kwargs)


class Cone(Solid):
    """`Cone(base_radius=1, height=1, direction=P.OUT)`, its tip towards `direction` and the middle of its height at the
    origin. Closed at its base; `show_base=False` leaves it open."""

    _FORM = ((-.5, 1., 0.), (.5, 0., 0.))

    def __init__(self, base_radius=1, height=1, direction=C.OUT, show_base: bool = True, *, resolution=None, **kwargs):
        what = type(self).__name__
        r, h = _size(base_radius, what, "base_radius"), _size(height, what, "height")
        super().__init__(shapes.cone(_sides(resolution, r, what), bool(show_base)), turn=_direction(direction, what),
                         size=(r, r, h), **kwargs)
        if not show_base:
            self.node.double_sided = True


class Torus(Solid):
    """`Torus(major_radius=3, minor_radius=1)`: a ring round z, its tube `minor_radius` thick from the tube's middle."""

    def __init__(self, major_radius=3, minor_radius=1, *, resolution=None, **kwargs):
        what = type(self).__name__
        R, r = (_number(_size(v, what, n), what, n, "the ring and its tube are one shape; animate its scale, or draw it as a "
                        "ParametricSurface of the value")
                for v, n in ((major_radius, "major_radius"), (minor_radius, "minor_radius")))
        n = _sides(resolution, R + r, what)
        m = _sides(resolution[1] if isinstance(resolution, (tuple, list)) else None, r, what)
        super().__init__(shapes.torus(n, m, r / R), size=(R, R, R), **kwargs)
        self._FORM = ((0., 1., r / R),)


def _between(start, end, what: str):
    """From one point to another: middle, turn and length. Two that stand still are apart."""
    a, b = as_point(start, "start"), as_point(end, "end")
    v = [fold(q - p) for p, q in zip(a, b, strict=True)]
    middle = [mul(0.5, add(p, q)) for p, q in zip(a, b, strict=True)]
    if not is_live(*v):
        length = math.sqrt(sum(float(c) ** 2 for c in v))
        if not length:
            _refuse(f"{what}: its two ends are one point, {tuple(float(c) for c in a)}")
        return a, b, middle, placing.direction_turn(v, length), length, v
    length = X.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    return a, b, middle, placing.direction_turn(v, length), X.maximum(length, _SHORT), v


def _end(solid, z: float):
    """Where the middle of a solid's top (`z` .5) or bottom (-.5) stands in the scene."""
    from palladion.mobject.membership import to_scene

    (a, off), = to_scene(solid, placing.map_live(solid.node, np.array([(0., 0., z)])))
    return point([a[0][k] if off[k] is None else add(a[0][k], off[k]) for k in range(3)])


class Line3D(Solid):
    """A round rod from `start` to `end`, `thickness` its radius, as in Manim. Its ends may follow what moves:
    `Line3D(a.live.get_center(), b.live.get_center())`."""

    _FORM = Cylinder._FORM

    def __init__(self, start=C.LEFT, end=C.RIGHT, thickness=0.02, color=WHITE, *, resolution=None, **kwargs):
        what = type(self).__name__
        r = _size(thickness, what, "thickness")
        _, _, middle, turn, length, _ = _between(start, end, what)
        super().__init__(shapes.cylinder(_sides(resolution, r, what)), place=middle, turn=turn, size=(r, r, length),
                         color=color, **kwargs)

    def get_start(self):
        return _end(self, -.5)

    def get_end(self):
        return _end(self, .5)

    def get_start_and_end(self):
        return self.get_start(), self.get_end()


class _Rod(Solid):
    _FORM = Cylinder._FORM


class _Tip(Solid):
    _FORM = Cone._FORM


class Arrow3D(Owner):
    """An arrow from `start` to `end`: a rod of radius `thickness` and a cone, `height` long and `base_radius` wide at
    its base. Both ends may follow what moves; the cone keeps its size, but on an arrow shorter than two cones it
    shrinks with it. `arrow.rod` and `arrow.tip` are its parts."""

    def __init__(self, start=C.LEFT, end=C.RIGHT, thickness=0.02, height=0.3, base_radius=0.08, color=WHITE, *,
                 resolution=None, key: str | None = None, **kwargs):
        what = type(self).__name__
        r, h, w = (_size(v, what, n) for v, n in ((thickness, "thickness"), (height, "height"),
                                                  (base_radius, "base_radius")))
        a, b, _, turn, length, v = _between(start, end, what)
        live = is_live(length, h)
        tip = X.minimum(h, 0.5 * length) if live else min(h, 0.5 * length)
        k = tip / h  # 1, or how much smaller a short arrow's cone is
        share = tip / length
        rod_end = [add(b[i], mul(-share, v[i])) for i in range(3)]
        half = [add(b[i], mul(-0.5 * share, v[i])) for i in range(3)]
        self.rod = _Rod(shapes.cylinder(_sides(resolution, r, what)), color=color,
                         place=[mul(0.5, add(a[i], rod_end[i])) for i in range(3)], turn=turn,
                         size=(mul(r, k), mul(r, k), add(length, mul(-1.0, tip))), key="rod", **kwargs)
        self.tip = _Tip(shapes.cone(_sides(resolution, w, what)), color=color, place=half, turn=turn,
                         size=(mul(w, k), mul(w, k), tip), key="tip", **kwargs)
        super().__init__(Group(key=key, type_name=what), self.rod, self.tip)

    def get_start(self):
        return _end(self.rod, -.5)

    def get_end(self):
        return _end(self.tip, .5)

    def get_start_and_end(self):
        return self.get_start(), self.get_end()


__all__ = ["Solid", "Sphere", "Dot3D", "Box", "Cube", "Prism", "Cylinder", "Cone", "Torus", "Line3D", "Arrow3D"]
