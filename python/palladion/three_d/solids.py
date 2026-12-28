"""Ready-made solids under Manim's names: a sphere, boxes, a cylinder, a cone, a torus, a dot, a line, an arrow (C5).

Each is a fixed mesh (`shapes.py`) that its node moves, turns and stretches to its size. So a radius, a height or an
end may follow a value (`Sphere(radius=r.value)`, `Line3D(a.live.get_center(), b.live.get_center())`), any number of
like solids share one mesh in the package, and each frame stands alone. Where a size changes the shape and not only
its scale (a rounded edge, a torus's tube beside its ring) it is a number.

They are lit, opaque and closed, with exact normals. The outside alone is drawn, but for one that the camera is in, or that
lets light through, which are drawn from both sides; `double_sided=` states it. The number of sides follows the size, so that an outline is within
a tenth of a pixel of round in a 4K picture eight units high, and how near the camera comes to it (`roundness.py`);
`resolution=` states it, as faces round (Manim's pair is taken by its first number)."""

from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core import Group, Surface
from palladion.core.nodes import FILL_RULES
from palladion.expr import call_site
from palladion.mobject.frame import Frame, Hull, add, direction_turn, is_live, matrix_quaternion, mul
from palladion.mobject.owner import Owner
from palladion.mobject.values import as_middle, as_point, fold, is_expr, point
from palladion.theme import constants as C
from palladion.theme.colors import BLUE, WHITE

from . import depth, shapes
from .clear import ROUGHNESS, ClearParts, clear_of
from .clear import refuse as refuse_clear
from .coloring import SpaceHandle, SurfaceHandle, surface_look
from .lines import PIECES, LineHandle, refuse_of_a_line, refuse_two_widths, table_of
from .images import OVER
from .roundness import remeshed, rounded
from .shapes import Shape

_SHORT = 1e-6  # of a line between two moving points, which may meet


def _refuse(message: str, site=None):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = (call_site() if site is None else site)[:2]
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
        return shapes.LIVE_SIDES if is_live(radius) else shapes.sides_for(float(radius))
    n = resolution[0] if isinstance(resolution, (tuple, list)) else resolution
    if isinstance(n, bool) or not isinstance(n, (int, np.integer)) or n < 3:
        _refuse(f"{what}(resolution={resolution!r}): the number of faces round it, a whole number of at least 3")
    return int(n)


_ACROSS = (0, 1)  # of what stands along z


def _turned_round(solid, make, radius, resolution, axes: tuple = (0, 1, 2)):
    """Has `solid`, whose mesh `make(sides)` is one of radius 1, follow how near the camera comes; not where the author said
    how many sides it has."""
    if resolution is None:
        rounded(solid.node, 1.0, None if is_live(radius) else float(radius), remeshed(lambda k: make(shapes.sides_for(1.0, k))), axes)


def _bevel_steps(radius: float, pixels: float = shapes.PIXELS_PER_UNIT) -> int:
    """How many sides a rounded edge has, a quarter of a turn."""
    return max(2, math.ceil(shapes.sides_for(radius, pixels) / 4))


def _bevel(bevel, what: str, *lengths) -> float:
    """`bevel=` as a number, 0 for none, of a solid of these lengths."""
    b = _number(_size(bevel, what, "bevel", least_open=False), what, "bevel", "a rounded edge changes the shape")
    if b and is_live(*lengths):
        _refuse(f"{what}(bevel={bevel!r}): a length that follows a value would stretch the rounding with it: leave the bevel out, or make "
                "the lengths numbers and scale the whole of it")
    return b


def _direction(direction, what: str):
    d = as_point(direction, "direction")
    if is_live(*d):
        length = X.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2])
    elif not (length := float(np.linalg.norm(d.astype(float)))):
        _refuse(f"{what}(direction={direction!r}) has no direction: its length is 0")
    return direction_turn(d, length)


def _see_through(node, opacity) -> None:
    """Where a closed thing lets light through, its far side shows, so that side is drawn too."""
    v = fold(opacity)
    if isinstance(node, Surface) and (is_expr(v) or 0 < v < 1) and not node.sides_stated:
        node.double_sided = True


def _state_sides(node, double_sided) -> None:
    """What the author says of the sides that are drawn, whatever else asks for both; None: nothing."""
    if double_sided is not None:
        node.double_sided, node.shuts, node.sides_stated = bool(double_sided), False, True


class _Closed(SurfaceHandle):
    """A closed thing, or a side of one, of which only the outside is drawn while it is opaque and the camera isn't in it."""

    def _show_both_sides(self) -> None:
        """Of one that is open, unless the author said how many sides are drawn."""
        if not self.node.sides_stated:
            self.node.double_sided = True

    def set_fill(self, color=None, opacity=None, family: bool = True):
        super().set_fill(color, opacity, family)
        if opacity is not None and self._material():
            _see_through(self.__dict__.get("_real", self).node, opacity)
        return self


def _inked(color, ink, clear):
    """The colour a solid is given: the one stated, or `ink`, unless it is a clear one, which has none."""
    return ink if color is None and clear is None else color


class Solid(_Closed):
    """A mesh drawn moved, turned and stretched: what the solids below are. `color`, `roughness`, `metalness` and `specular`
    are each one for all of it or an `ImagePaint`; `normal` and `occlusion` are images (`three_d/images.py`). `coat`, `coat_roughness`,
    `coat_normal`, `anisotropy`, `anisotropy_turn`, `sheen` and `sheen_roughness`, a varnish over it, a gloss drawn out one way and the soft
    rim of cloth, are the properties of these names (`SurfaceHandle`). `material` is a `ShaderMaterial` in place of them all, and so is `clear`: `clear="glass"`, "water", "ice" or "ruby", or a `P.Clear`, makes it
    a clear solid that bends what is seen through it. Where such solids lie in one another the smaller one rules: water in a
    glass is a body that reaches a hair into the glass, and `clear="air"` is a bubble. A matte thing in water is a little
    darker than in air, as in nature. `inside` is what it is
    made of inside, seen where it is cut open (`cut_by`): a colour, or a `ShaderMatter`; the same as outside unless given.
    `double_sided`: whether its inside is drawn too; None draws it where it can be
    seen, which is while the camera is in it, or where it is see-through.

    `emission=P.YELLOW`, or an `ImagePaint`, is light of its own, added to what the lamps make of it, and `emission_strength=`
    how much: at 1 it is as bright as a thing of that colour in full light, at 4 a lamp in a lit room; what is above 1 blooms,
    where the frame has a bloom. Both are read, set, animated and follow values (`ball.animate.set(emission_strength=6)`). With
    `color=P.BLACK` it is light alone. The look of the film softens it as it softens all light; and it lights nothing round it:
    a lamp beside it does that.

    `unlit=True` shows the colour as it is written, as a flat drawing has it: no lamp shines on it, it throws no shadow, and the
    film's look, haze and glow leave it alone. What mirrors it does not show it lit."""

    _closes = (False, False)
    _deep = None  # how deep a place lies in it, for one that a formula says it of (`depth.py`)

    def _box(self) -> tuple:
        """The corners of the box about it, as it was made, in metres along its own axes."""
        p = np.asarray(self.node.mesh[0], float).reshape(-1, 3) * np.array([float(fold(v)) for v in self._made[2]])
        return p.min(0), p.max(0)

    def __init__(self, shape, *, place=(0., 0., 0.), turn=(0., 0., 0., 1.), size=(1., 1., 1.), color=None, default=BLUE,
                 opacity=None, metalness=0.0, roughness=ROUGHNESS, specular=1.0, normal=None, occlusion=None, emission=None, emission_strength=1,
                 unlit: bool = False, material=None, clear=None, casts_shadows: bool = True, double_sided: bool | None = None, lights_others: float = 1, glow=None, inside=None, key: str | None = None, **over):
        what = type(self).__name__
        node = Surface(mesh=shape.mesh, uvs=shape.uvs, shuts=True, tangents=self._ways(shape), casts_shadows=casts_shadows, lights_others=lights_others, key=key, type_name=what.lstrip("_"))
        node.mathematics = "body"
        node.closed = shape.body
        _state_sides(node, double_sided)
        surface_look(node, what, material=material, color=color, default=default, metalness=metalness, roughness=roughness, specular=specular,
                     normal=normal, occlusion=occlusion, emission=emission, emission_strength=emission_strength, unlit=unlit, clear=clear,
                     closes=shape.closes, **over)
        if opacity is not None:
            node.opacity = opacity
            _see_through(node, opacity)
        node.translation, node.rotation, node.scale = tuple(place), tuple(turn), tuple(size)
        super().__init__(node)
        self._closes = shape.closes
        self._made = self._stood = node.made = tuple(place), tuple(turn), tuple(size)
        self._first_effects(None, glow)
        if inside is not None:
            self.inside = inside

    def _ways(self, shape):
        """The way in which its gloss would be drawn out at each point, where its u and v don't say one: its node's `tangents`."""
        return None

    def _made_at(self, p) -> tuple:
        place, turn, size = self._stood  # the mesh is one of size 1, which these make the thing that was asked for
        if is_live(*place, *turn, *size):
            _refuse(f"{type(self).__name__}.point_at(...): its size, place or direction follows a value, so it was made nowhere in "
                    "particular: give the point as one of the world that follows the value too")
        x, y, z, w = np.array(turn, float) / np.linalg.norm(np.array(turn, float))
        back = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)],
                         [2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)],
                         [2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)]])
        return tuple(back @ (np.array(p, float) - np.array(place, float)) / np.array(size, float))


class Sphere(Solid):
    """`Sphere(radius=1)` about `center`.

    A picture on it, `color=P.ImagePaint("earth.jpg")`, goes once round, upright, its top at the pole of +z: its left edge is at
    +x, and it runs from there by +y. So the middle of a picture is at -x; of a map of the world that begins at 180 degrees
    west, `.rotate(P.PI)` brings Greenwich to +x, 90 degrees east to +y."""

    _HULL = Hull(((0., 0., 1.),))

    def __init__(self, center=C.ORIGIN, radius=1, *, resolution=None, **kwargs):
        r = _size(radius, type(self).__name__, "radius")
        super().__init__(shapes.sphere(_even(_sides(resolution, r, type(self).__name__))),
                         place=as_middle(center, type(self).__name__), size=(r, r, r), **kwargs)
        _turned_round(self, shapes.sphere, r, resolution)

    def _deep(self, x, y, z):
        return depth.ball(x, y, z, self._made[2][0])


def _even(n: int) -> int:
    return n + n % 2


class Dot3D(Sphere):
    """A small ball that marks a point of the scene."""

    def __init__(self, point=C.ORIGIN, radius=0.08, color=None, **kwargs):
        super().__init__(point, radius, color=_inked(color, WHITE, kwargs.get("clear")), **kwargs)


class Box(Solid):
    """`Box(width, depth, height)`: along x, y and z, about the origin. `bevel=` rounds its edges and corners by that
    radius, which then stays one size: of a box with a bevel the lengths are numbers."""

    def __init__(self, width=1, depth=1, height=1, bevel=0, **kwargs):
        what = type(self).__name__
        size = [_size(v, what, name) for v, name in ((width, "width"), (depth, "depth"), (height, "height"))]
        r = _bevel(bevel, what, *size)
        if not r:
            super().__init__(shapes.box(), size=size, **kwargs)
            self._HULL = Hull(half=(.5, .5, .5))
            return
        if 2 * r > min(size) * (1 + 1e-12):
            _refuse(f"{what}(bevel={bevel!r}): at most half its shortest side, {min(size) / 2:g}")
        super().__init__(shapes.rounded_box(*size, r, _bevel_steps(r)), **kwargs)
        rounded(self.node, r, r, remeshed(lambda k: shapes.rounded_box(*size, r, _bevel_steps(r, k))))
        self._HULL = Hull(half=tuple(float(v) / 2 - r for v in size), ball=r)
        self._sides = tuple(map(float, size)), float(r)
        self._fine = r

    def _deep(self, x, y, z):
        size, bevel = getattr(self, "_sides", (self._made[2], 0.0))
        return depth.box(x, y, z, [v / 2 for v in size], bevel)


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
    ends. `bevel=` rounds the rims of both by that radius, which then stays one size: its lengths are numbers then."""

    _HULL = Hull(((-.5, 1., 0.), (.5, 1., 0.)))

    def __init__(self, radius=1, height=2, direction=C.OUT, *, bevel=0, resolution=None, **kwargs):
        what = type(self).__name__
        r, h = _size(radius, what, "radius"), _size(height, what, "height")
        if b := _bevel(bevel, what, r, h):
            if b > min(r, h / 2) * (1 + 1e-12):
                _refuse(f"{what}(bevel={bevel!r}): at most its radius and half its height, {min(r, h / 2):g}")
            r, h, b = float(r), float(h), min(b, float(r), h / 2)
            n = _sides(resolution, r, what)
            super().__init__(shapes.rounded_cylinder(r, h, b, n, _bevel_steps(b)), turn=_direction(direction, what), **kwargs)
            if resolution is None:
                rounded(self.node, r, r, remeshed(lambda k: shapes.rounded_cylinder(r, h, b, shapes.sides_for(r, k), _bevel_steps(b, k))), _ACROSS)
            self._HULL = Hull(((b - h / 2, r - b, b), (h / 2 - b, r - b, b)))
            self._rims = r, h, b
            self._fine = b
            return
        super().__init__(shapes.cylinder(_sides(resolution, r, what)), turn=_direction(direction, what), size=(r, r, h),
                         **kwargs)
        _turned_round(self, shapes.cylinder, r, resolution, _ACROSS)

    def _deep(self, x, y, z):
        if (rims := getattr(self, "_rims", None)) is not None:
            r, h, b = rims
            return b + depth.cylinder(x, y, z, r - b, b - h / 2, h / 2 - b)
        r, _, h = self._made[2]
        return depth.cylinder(x, y, z, r, -h / 2, h / 2)


class Cone(Solid):
    """`Cone(base_radius=1, height=1, direction=P.OUT)`, its tip towards `direction` and the middle of its height at the
    origin. Closed at its base; `show_base=False` leaves it open. `bevel=` rounds the rim of its base by that radius, which then
    stays one size: its lengths are numbers then."""

    _HULL = Hull(((-.5, 1., 0.), (.5, 0., 0.)))

    def __init__(self, base_radius=1, height=1, direction=C.OUT, show_base: bool = True, *, bevel=0, resolution=None, **kwargs):
        what = type(self).__name__
        r, h = _size(base_radius, what, "base_radius"), _size(height, what, "height")
        if b := _bevel(bevel, what, r, h):
            if not show_base:
                _refuse(f"{what}(bevel={bevel!r}, show_base=False): the rounding goes over into the base: leave one of the two out")
            r, h = float(r), float(h)
            most = min(r, math.hypot(r, h)) * math.tan(math.atan2(h, r) / 2)  # where the rounding meets itself in the middle
            if b > most * (1 + 1e-12):
                _refuse(f"{what}(bevel={bevel!r}): of a cone of this shape at most {most:g}")
            b, n = min(b, most), _sides(resolution, r, what)
            super().__init__(shapes.rounded_cone(r, h, b, n, _bevel_steps(b)), turn=_direction(direction, what), **kwargs)
            if resolution is None:
                rounded(self.node, r, r, remeshed(lambda k: shapes.rounded_cone(r, h, b, shapes.sides_for(r, k), _bevel_steps(b, k))), _ACROSS)
            self._HULL = Hull(((b - h / 2, r - shapes.foot(r, h, b)[0], b), (h / 2, 0., 0.)))
            self._deep = None  # its triangles tell
            self._fine = b
            return
        super().__init__(shapes.cone(_sides(resolution, r, what), bool(show_base)), turn=_direction(direction, what),
                         size=(r, r, h), **kwargs)
        _turned_round(self, lambda n: shapes.cone(n, bool(show_base)), r, resolution, _ACROSS)
        if not show_base:
            self._show_both_sides()

    def _deep(self, x, y, z):
        r, _, h = self._made[2]
        return depth.cone(x, y, z, r, -h / 2, h / 2)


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
        if resolution is None:
            rounded(self.node, 1 + r / R, R + r, remeshed(lambda k: shapes.torus(
                shapes.sides_for(1 + r / R, k), shapes.sides_for(r / R, k), r / R)))
        self._HULL = Hull(((0., 1., r / R),))
        self._round = float(R), float(r)
        if r > R:  # its tube runs through itself, which its triangles tell
            self._deep = None

    def _deep(self, x, y, z):
        return depth.ring(x, y, z, *self._round)


def _between(start, end, what: str):
    """From one point to another: the two, the turn, the length and the way. Two that stand still are apart."""
    a, b = as_point(start, "start"), as_point(end, "end")
    v = [fold(q - p) for p, q in zip(a, b, strict=True)]
    if not is_live(*v):
        length = math.sqrt(sum(float(c) ** 2 for c in v))
        if not length:
            _refuse(f"{what}: its two ends are one point, {tuple(float(c) for c in a)}")
        return a, b, direction_turn(v, length), length, v
    length = X.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    return a, b, direction_turn(v, length), X.maximum(length, _SHORT), v


_FOOT, _TOP = (0.0, 0.0, 0.0), (0.0, 0.0, 1.0)  # of what stands on its foot, one high


def _end(solid, at):
    """Where a point of its own stands in the scene, numbers or expressions: the middle of a line's foot, (0, 0, 0)."""
    from palladion.mobject.membership import to_scene

    at = [fold(v) for v in at]
    own = np.array([[0.0 if is_expr(v) else v for v in at]]), tuple(v if is_expr(v) else None for v in at)
    (a, off), = to_scene(solid, Frame(solid.node).map_groups([own]))
    return point([a[0][k] if off[k] is None else add(a[0][k], off[k]) for k in range(3)])


class _Rod(Solid):
    """A cylinder that stands on its foot, its length its z: `Create` draws it on from there."""

    _HULL = Hull(((0., 1., 0.), (1., 1., 0.)))
    _GROWS = (False, False, True)

    def _reveal(self, start, end) -> list:
        from palladion.timeline.animation import Change

        if start is not None:
            raise NotImplementedError(f"a part of {self!r} that leaves its start: a line in space is drawn on from its start "
                                      "(Create), and does not leave it. Move its ends, or draw a Curve3D")
        return [Change(self.node, "scale", lambda p, cur: tuple(mul(c, end(p)) if grows else c
                                                                  for c, grows in zip(cur, self._GROWS, strict=True)))]

    def _deep(self, x, y, z):
        r, _, h = self._made[2]
        return depth.cylinder(x, y, z, r, 0.0, h)


def _standing_rod(n: int):
    return shapes.standing(shapes.cylinder, n)


def _standing_tip(n: int):
    return shapes.standing(shapes.cone, n)


class _Tip(_Rod):
    """A cone that stands on its foot."""

    _HULL = Hull(((0., 1., 0.), (1., 0., 0.)))
    _GROWS = (True, True, True)

    def _deep(self, x, y, z):
        r, _, h = self._made[2]
        return depth.cone(x, y, z, r, 0.0, h)


class Solids(ClearParts, depth.Deep, Owner):
    """An object made of several solids: a reveal draws them on one after another, itself nothing. How it shines and what lies over
    it (`roughness`, `coat`, ...) is said to all of them at once, and read of the first. It glows as they do."""

    _made_at, point_at = SpaceHandle._made_at, SpaceHandle.point_at

    def __init__(self, node, *parts, **kwargs):
        super().__init__(node, *parts, **kwargs)
        for m in parts:
            if isinstance(m, Solid):
                m.node.inner = True

    def _has_own_points(self) -> bool:
        return False

    def _set_casts(self, kind: str, given, changes: dict):
        parts = [p for p in self.submobjects if p._has_own_points()] if kind == "glow" else ()
        if not parts:
            return super()._set_casts(kind, given, changes)
        from .air import wide

        for part in parts:
            if isinstance(part, _Sweep):
                raise NotImplementedError(f"{self!r} has no glow yet, as its angle follows a value: lay a P.Halo(center, radius) where it "
                                          "should shine")
        real = [getattr(p, "_real", p) for p in parts]
        for part, h in zip(parts, real, strict=True):
            h._glows_wide = max(wide(p) for p in real)  # one light round all of it
            part._set_casts(kind, given, changes)
        return self


def _of_all(name: str) -> property:
    def parts(self):
        return [m for m in self.get_family() if isinstance(m, SurfaceHandle)]

    def read(self):
        return getattr(parts(self)[0], name)

    def write(self, value) -> None:
        for m in parts(self):
            setattr(m, name, value)

    return property(read, write, doc=getattr(SurfaceHandle, name).__doc__)


for _name in ("roughness", "metalness", "specular", *OVER):
    setattr(Solids, _name, _of_all(_name))
del _name


class Line3D(LineHandle, _Rod):
    """A round rod from `start` to `end`, `thickness` its radius, as in Manim: `.02` of a unit unless said, lit, with a shadow and
    the words of every `Solid`.

    With `stroke_width=4` in its place it is drawn as a line, as `Curve3D` draws one: in its `color` as that is written, or as light
    of its own by `emission=`, as wide on the screen wherever it stands, with no lamp on it and no shadow of it; and `blend=`,
    `motion_blur=`, `smears=`, `cap_style=` and `glow=` are as there.

    Its ends may follow what moves: `Line3D(a.live.get_center(), b.live.get_center())`. `Create` draws it on."""

    def __init__(self, start=C.LEFT, end=C.RIGHT, thickness=None, color=None, *, stroke_width=None, resolution=None, blend=None,
                 motion_blur=None, smears: bool | None = None, cap_style=None, **kwargs):
        what = type(self).__name__
        if stroke_width is not None:
            if thickness is not None:
                refuse_two_widths(what)
            a, _, turn, length, _ = _between(start, end, what)
            points = np.linspace((0., 0., 0.), (0., 0., 1.), PIECES)
            self._draw(table_of(points), color=color, default=WHITE, stroke_width=stroke_width, blend=blend, motion_blur=motion_blur,
                       smears=smears, cap_style=cap_style, resolution=resolution, **kwargs)
            self._made = self._stood = tuple(a), tuple(turn), (1., 1., length)
            self.node.translation, self.node.rotation, self.node.scale = self._stood
            self._HULL = Hull(((0., 0., 0.), (1., 0., 0.)))
            return
        refuse_of_a_line(what, blend=blend, motion_blur=motion_blur, smears=smears, cap_style=cap_style)
        r = _size(0.02 if thickness is None else thickness, what, "thickness")
        a, _, turn, length, _ = _between(start, end, what)
        super().__init__(shapes.standing(shapes.cylinder, _sides(resolution, r, what)), place=a, turn=turn, size=(r, r, length),
                         color=_inked(color, WHITE, kwargs.get("clear")), **kwargs)
        _turned_round(self, _standing_rod, r, resolution, _ACROSS)

    def get_start(self):
        return _end(self, self._at_share(0) if self._is_line() else _FOOT)

    def get_end(self):
        return _end(self, self._at_share(1) if self._is_line() else _TOP)

    def get_start_and_end(self):
        return self.get_start(), self.get_end()


class Arrow3D(Solids):
    """An arrow from `start` to `end`: a rod of radius `thickness` and a cone, `height` long and `base_radius` wide at
    its base. Both ends may follow what moves; the cone keeps its size, but on an arrow shorter than two cones it
    shrinks with it. `arrow.rod` and `arrow.tip` are its parts."""

    def __init__(self, start=C.LEFT, end=C.RIGHT, thickness=0.02, height=0.3, base_radius=0.08, color=None, *,
                 resolution=None, key: str | None = None, **kwargs):
        what, color = type(self).__name__, _inked(color, WHITE, kwargs.get("clear"))
        r, h, w = (_size(v, what, n) for v, n in ((thickness, "thickness"), (height, "height"),
                                                  (base_radius, "base_radius")))
        a, b, turn, length, v = _between(start, end, what)
        live = is_live(length, h)
        tip = X.minimum(h, 0.5 * length) if live else min(h, 0.5 * length)
        k = tip / h  # 1, or how much smaller a short arrow's cone is
        share = tip / length
        self.rod = _Rod(shapes.standing(shapes.cylinder, _sides(resolution, r, what)), color=color, place=a, turn=turn,
                        size=(mul(r, k), mul(r, k), add(length, mul(-1.0, tip))), key="rod", **kwargs)
        self.tip = _Tip(shapes.standing(shapes.cone, _sides(resolution, w, what)), color=color,
                        place=[add(b[i], mul(-share, v[i])) for i in range(3)], turn=turn,
                        size=(mul(w, k), mul(w, k), tip), key="tip", **kwargs)
        _turned_round(self.rod, _standing_rod, r, resolution, _ACROSS)
        _turned_round(self.tip, _standing_tip, w, resolution, _ACROSS)
        super().__init__(Group(key=key, type_name=what), self.rod, self.tip)

    def get_start(self):
        return _end(self.rod, _FOOT)

    def get_end(self):
        return _end(self.tip, _TOP)

    def get_start_and_end(self):
        return self.get_start(), self.get_end()


class _Run(NamedTuple):
    points: np.ndarray  # cubics k x 4 x 2, or points n x 2
    closed: bool
    shape: int = 0  # which of the shapes drawn it belongs to
    evenodd: bool = False  # how that one is filled


def _curves(outline, what: str, name: str) -> tuple[list, float, object]:
    """The lines of a flat shape, or of points, their z, and the shape's colour where it is one."""
    from palladion.mobject.handle import Mobject

    if not isinstance(outline, Mobject):
        try:
            p = np.array([[float(c) for c in q] for q in outline])
        except TypeError:
            _refuse(f"{what}({name}={outline!r}): a flat shape (P.Circle(), P.Polygon(...), a VMobject through points), or its "
                    "corners as points, numbers all")
        if p.ndim != 2 or p.shape[1] not in (2, 3) or len(p) < 2 or not np.isfinite(p).all():
            _refuse(f"{what}({name}=...): its corners as two or three numbers each, and at least two of them")
        z = p[:, 2] if p.shape[1] == 3 else np.zeros(1)
        runs, ink = [_Run(p[:, :2], len(p) > 2 and bool(np.linalg.norm(p[0] - p[-1]) < 1e-9))], None
    else:
        shapes_ = [m for m in outline.get_family() if m._has_own_points()]
        if not shapes_ or not all(hasattr(m, "get_subpaths") for m in shapes_):
            _refuse(f"{what}({name}={outline!r}): a flat shape whose curves Python holds (P.Circle(), P.Polygon(...), a "
                    "VMobject through points). The outlines of letters are the typesetter's, made after the "
                    "script has run: they are not drawn up yet")
        runs, z = [], []
        for k, m in enumerate(shapes_):
            evenodd = getattr(m.node, "fill_rule", 0) == FILL_RULES["evenodd"]
            try:
                paths = [np.asarray(path) for path in m.get_subpaths()]
            except (TypeError, NotImplementedError):  # a graph of a value has no points of its own
                paths = None
            for path in paths if paths is not None else (None,):
                if path is None or is_live(*path.reshape(-1)):
                    _refuse(f"{what}({name}={outline!r}): its points follow a value, and a solid's shape is fixed when it is "
                            "made; animate its depth, its angle, its scale or its place")
                q = path.astype(float).reshape(-1, 4, 3)
                z.append(q[..., 2].ravel())
                runs.append(_Run(q[..., :2], bool(np.linalg.norm(q[0, 0] - q[-1, 3]) < 1e-6), k, evenodd))
        if not runs:
            _refuse(f"{what}({name}={outline!r}) has no points")
        z = np.concatenate(z)
        filled = [m for m in shapes_ if not is_live(m.get_fill_opacity()) and m.get_fill_opacity() > 0]
        ink = filled[0].get_fill_color() if filled else shapes_[0].get_color()
    if np.ptp(z) > 1e-6:
        _refuse(f"{what}({name}=...): it must lie flat, in the picture's plane, and its points differ in z: turn the solid "
                "after it is made")
    return runs, float(z[0]), ink


def _lines(runs: list, closed: bool, pixels: float = shapes.PIXELS_PER_UNIT) -> list:
    """`[(line, its run)]`, their curves cut into sides for so many `pixels` a unit."""
    from . import outlines

    made = [(outlines.curved(r.points, closed or r.closed, pixels / shapes.PIXELS_PER_UNIT) if r.points.ndim == 3 else
             outlines.straight(r.points, closed or r.closed), r) for r in runs]
    return [(line, r) for line, r in made if len(line.points) > 1]


def _pieces(found: list, what: str, name: str) -> list:
    from . import outlines

    lines = outlines.apart([line for line, _ in found])
    found = [f for f in found if any(f[0] is line for line in lines)]
    if lines and outlines.crossing([line.points for line in lines]):
        _refuse(f"{what}({name}=...): its lines cross each other or themselves, so what is inside is not said: draw "
                "round them in one line, or make a solid of each, which may stand in one another")
    if not lines or any(len(line.points) < 3 or abs(outlines.area(line.points)) < 1e-12 for line in lines):
        _refuse(f"{what}({name}=...): it encloses no area")
    return outlines.nested(outlines.edges([(line, r.shape, r.evenodd) for line, r in found]))


class Extrusion(Solid):
    """`Extrusion(outline, depth)`: a flat shape drawn up along z, from its own plane to `depth` above it. `outline` is a
    2D shape, its holes kept and its colour taken unless `color=` says another, or its corners as points. `bevel=` rounds
    the edges of both ends by that radius. The depth may follow a value where there is no bevel.

    `Extrusion(outline, along=way)` carries it along a way instead: a moulding round a room, a picture's frame, a gutter, a road, a ribbon, a horn.
    `way` is a list of points, run through smoothly, with a mitred corner where it turns by more than `crease`, 30 degrees (`crease=P.PI` has none, 0 no
    bends), or a curve, `P.Curve3D`, `P.Circle`; one that ends where it began is a ring. The origin of the shape's drawing runs on the way, its x to the right of
    who goes along it and its y up. It turns no more than the way does; `up=P.OUT` keeps its top up all along, as of a road that climbs in
    bends. `size` and `turn`, a factor and an angle, are each a number, a list of them along the way, `size=(1, .8, 0)`, or a function of how far
    along it is, from 0 to 1. An image on it, `normal=` or `color=P.ImagePaint(...)`, lies along the way, one to a metre unless its `repeat=` says more."""

    def __init__(self, outline, depth=None, bevel=0, *, along=None, size=1, turn=0, up=None, crease: float | None = None, color=None, **kwargs):
        from . import outlines

        what = type(self).__name__
        if along is not None:
            if depth is not None or bevel:
                _refuse(f"{what}(along=...): a way in place of a depth, and no bevel; P.Rounded rounds its ends")
            return self._along(outline, along, size, turn, up, crease, color, kwargs)
        if not (isinstance(size, (int, float)) and size == 1 and isinstance(turn, (int, float)) and turn == 0 and up is None and crease is None):
            _refuse(f"{what}(size=..., turn=..., up=..., crease=...) go with along=, the way that it is carried along")
        d = _size(1 if depth is None else depth, what, "depth")
        r = _number(_size(bevel, what, "bevel", least_open=False), what, "bevel", "a rounded edge changes the shape")
        runs, z, ink = _curves(outline, what, "outline")
        pieces = _pieces(_lines(runs, True), what, "outline")
        if r and is_live(d):
            _refuse(f"{what}(bevel={bevel!r}): a depth that follows a value would stretch the rounding with it: leave the "
                    "bevel out, or make the depth a number")
        if r and 2 * r > d * (1 + 1e-12):
            _refuse(f"{what}(bevel={bevel!r}): at most half its depth, {d / 2:g}")
        if r and not outlines.fits(pieces, r):
            most = 0.0
            for k in range(1, 13):
                most += r / 2**k if outlines.fits(pieces, most + r / 2**k) else 0
            _refuse(f"{what}(bevel={bevel!r}): this outline has parts too narrow, or curves too tight, to be rounded by more "
                    f"than about {most:.2g}")
        p = np.vstack([line.points for piece in pieces for line in piece])
        middle = (p.min(0) + p.max(0)) / 2
        pieces = [[line._replace(points=line.points - middle) for line in piece] for piece in pieces]
        deep = float(d) if r else 1.0
        try:
            shape = shapes.extruded(pieces, deep, r, _bevel_steps(r) if r else 0)
        except ValueError as e:
            _refuse(f"{what}(outline=...): {e}")
        super().__init__(shape, place=(*middle, z), size=(1.0, 1.0, 1.0 if r else d),
                         color=_inked(color, ink, kwargs.get("clear")),
                         **kwargs)
        if r:
            self._fine = r
        if r or any(run.points.ndim == 3 for run in runs):

            def again(pixels):
                finer = [[line._replace(points=line.points - middle) for line in piece] for piece in _pieces(_lines(runs, True, pixels), what, "outline")]
                return shapes.extruded(finer, deep, r, _bevel_steps(r, pixels) if r else 0)

            half = float(np.ptp(p, 0).max()) / 2
            rounded(self.node, half, half, remeshed(again), _ACROSS)

    def _along(self, outline, way, size, turn, up, crease: float | None, color, kwargs) -> None:
        from palladion.mobject.handle import Mobject

        from . import sweeps, tubes
        from .pace import points_of

        what = f"{type(self).__name__}(along=...)"
        runs, _, ink = _curves(outline, what, "outline")
        pieces = _pieces(_lines(runs, True), what, "outline")
        if isinstance(way, Mobject) or callable(way):
            line = points_of(way, lambda message: _refuse(f"{what}: " + message.partition("this ")[1] + message.partition("this ")[2]))
        else:
            try:
                line = np.array([[float(c) for c in as_point(p, "a point of the way")] for p in way])
            except TypeError:
                _refuse(f"{what}: a list of points, numbers all, or a curve that stands still")
            if not np.isfinite(line).all():
                _refuse(f"{what}: a point of the way is not finite")
            line = line[tubes.distinct(line)] if len(line) else line
            if len(line) < 2:
                _refuse(f"{what}: at least two points in different places")
            ring = len(line) > 3 and bool(np.linalg.norm(line[0] - line[-1]) < 1e-9 * np.ptp(line, 0).max())
            line = sweeps.smoothly(line[:-1] if ring else line, ring, sweeps.CREASE if crease is None else float(crease))
        closed = len(line) > 3 and bool(np.linalg.norm(line[-1] - line[0]) <= 1e-6 * np.ptp(line, 0).max())
        if closed:
            line = line[:-1]
        try:
            shape = sweeps.swept(pieces, line, closed, size=size, turn=turn, up=None if up is None else as_point(up, "up").astype(float),
                                 crease=sweeps.CREASE if crease is None else max(float(crease), 1e-3))
        except sweeps.Folds as e:
            _refuse(f"{what}: about ({', '.join(f'{v:.3g}' for v in e.args[0])}) the way bends more sharply than the shape is wide, so its inner side would "
                    "fold over. Give it a wider bend, or a smaller shape there")
        except ValueError as e:
            _refuse(f"{what}: {e}")
        middle = (shape[0].min(0) + shape[0].max(0)) / 2
        shape = shapes.Shape(shape[0] - middle, shape[1], shape[2], shape.uvs.reshape(-1, 2), shape.closes)
        super().__init__(shape, place=tuple(middle), color=ink if color is None else color, **kwargs)


class _Turned(Solid):
    def _ways(self, shape):
        """Round the axis it is turned about, as a lathe's marks lie; of a flat side through that, away from it. On the axis there
        is no way, and none is said: the corners about it say theirs, however few the triangles are."""
        if shape.uvs is not None or not len(shape[2]):
            return None
        points, normals = np.asarray(shape[0]), np.asarray(shape[2])
        out = np.zeros((len(points), 4))
        for way in (np.column_stack([points[:, 0], points[:, 1], np.zeros(len(points))]), np.column_stack([-points[:, 1], points[:, 0], np.zeros(len(points))])):
            way = way - normals * np.einsum("ij,ij->i", way, normals)[:, None]
            size = np.linalg.norm(way, axis=1)
            sure = size > 1e-6 * max(np.abs(points).max(), 1e-30)
            out[sure, :3] = way[sure] / size[sure, None]
        out[:, 3] = 1.0
        return out.reshape(-1)


class _Sweep(_Closed):
    """The side of a solid of revolution whose angle follows a value: a stretch of the profile without corners, turned."""

    def __init__(self, arc, angle, n: int, *, color, opacity, casts_shadows, double_sided, lights_others, key, **surface):
        def at(powers, t):
            out = powers[-1]
            for c in powers[-2::-1]:
                out = add(mul(out, t), c)
            return out

        node = Surface(lambda u, v: (mul(at(arc.x, v), X.cos(u * angle)), mul(at(arc.x, v), X.sin(u * angle)), at(arc.y, v)),
                       u_range=(0, 1), v_range=(-1, 1), samples=(n + 1, arc.sides + 1), casts_shadows=casts_shadows,
                       lights_others=lights_others, key=key, type_name="Sweep", shuts=True)
        _state_sides(node, double_sided)
        surface_look(node, "SolidOfRevolution", color=color, default=BLUE, **surface)
        if opacity is not None:
            node.opacity = opacity
            _see_through(node, opacity)
        super().__init__(node)


class SolidOfRevolution(Solids):
    """`SolidOfRevolution(profile, axis=P.OUT, angle=P.TAU)`: what a flat shape or curve sweeps as it turns about an axis.

    About an axis in the picture's plane (`P.RIGHT`, `P.UP`, any between) the profile turns out of the place where it is
    drawn, about the line through `about_point`: the area under a graph about the x axis. About `P.OUT` it stands up, its
    x the distance from the axis and its y the height, as on a lathe. A curve that is not closed is filled in to the axis;
    a closed shape beside the axis makes a ring. The angle may follow a value (`angle=turned.value`), and the solid sweeps
    open as it grows; at an angle of 0 or less it is the flat profile. In the profile's colour unless `color=` says
    another."""

    def __init__(self, profile, axis=C.OUT, angle=C.TAU, *, about_point=C.ORIGIN, color=None, opacity=None, resolution=None,
                 metalness: float = 0.0, roughness: float = ROUGHNESS, specular: float = 1.0, emission=None, emission_strength=1, unlit: bool = False,
                 material=None, clear=None, casts_shadows: bool = True, double_sided: bool | None = None, lights_others: float = 1, inside=None, glow=None, key: str | None = None, **over):
        what = type(self).__name__
        turn = fold(angle)
        if not is_expr(turn) and not 0 < turn <= C.TAU * (1 + 1e-9):
            _refuse(f"{what}(angle={angle!r}): an angle above 0 and at most a whole turn, P.TAU, or one that follows a value")
        d = as_point(axis, "axis")
        if is_live(*d) or not np.linalg.norm(d.astype(float)):
            _refuse(f"{what}(axis={axis!r}): a direction, as numbers")
        d = d.astype(float) / np.linalg.norm(d.astype(float))
        flat = abs(d[2]) < 1e-9
        if not flat and abs(abs(d[2]) - 1) > 1e-9:
            _refuse(f"{what}(axis={axis!r}): P.OUT, or an axis in the picture's plane, where the profile lies: turn the solid "
                    "after it is made")
        runs, z, ink = _curves(profile, what, "profile")
        middle = as_point(about_point, "about_point")
        if flat:
            if is_live(*middle):
                _refuse(f"{what}(about_point=...): numbers: the shape of the solid is worked out from it")
            c = middle.astype(float)
            along, across = d[:2], np.array((d[1], -d[0]))
            sums = sum(float(((r.points.reshape(-1, 2) - c[:2]) @ across).sum()) for r in runs)
            across = across if sums >= 0 else -across
            flipped = [r._replace(points=np.stack([(r.points - c[:2]) @ across, (r.points - c[:2]) @ along], -1)) for r in runs]
            x = np.array((*across, 0.0))
            way = matrix_quaternion(np.column_stack([x, np.cross(d, x), d]))
        else:
            flipped, way = runs, (0., 0., 0., 1.) if d[2] > 0 else (1., 0., 0., 0.)
        lines = [(self._closed(line, what), r) for line, r in _lines(flipped, False)]
        pieces = _pieces(lines, what, "profile")
        far = max(float(line.points[:, 0].max()) for line, _ in lines)
        n = _even(_sides(resolution, far, what))
        if clear is not None and is_expr(turn) and not (clear := clear_of(clear)).thin:
            refuse_clear(f"{what}(angle=..., clear=...): while its angle follows a value it is drawn as its sides and its two ends, each a sheet, "
                         "and there is no inside that light could go through",
                         "Give the angle as a number and bring the solid in by FadeIn or GrowFromCenter, or show a matte one while it sweeps.")
        look = dict(color=_inked(color, ink, clear), material=material, clear=clear, opacity=opacity, metalness=metalness, roughness=roughness,
                    specular=specular, emission=emission, emission_strength=emission_strength, unlit=unlit, casts_shadows=casts_shadows,
                    double_sided=double_sided, lights_others=lights_others, **over)
        try:
            if inside is not None and is_expr(turn):
                _refuse(f"{what}(inside=...): with an angle that follows a value it is made of sheets, whose cut has no face: give "
                        "the angle as a number")
            parts = self._swept(pieces, turn, n, look) if is_expr(turn) else [
                _Turned(Shape(*shapes.join(*(shapes.revolved(p[0], p[1:], float(min(turn, C.TAU)), n) for p in pieces))),
                        key="body", inside=inside, **look)]
        except ValueError as e:
            _refuse(f"{what}(profile=...): {e}")
        for part in parts:  # the area under a graph as it turns, or a pot on a wheel
            part.node.mathematics = "formula" if flat or is_expr(turn) else "body"
        if resolution is None:
            if is_expr(turn):
                for part in parts:
                    if isinstance(part, _Sweep):
                        rounded(part.node, far, far, lambda node, k: setattr(node, "samples", (_even(shapes.sides_for(far, k)) + 1, node.samples[1])))
            else:

                def again(pixels):
                    finer = _pieces([(self._closed(line, what), r) for line, r in _lines(flipped, False, pixels)], what, "profile")
                    return Shape(*shapes.join(*(shapes.revolved(q[0], q[1:], float(min(turn, C.TAU)), _even(shapes.sides_for(far, pixels)))
                                                for q in finer)))

                rounded(parts[0].node, far, far, remeshed(again, parts[0]._ways))
        node = Group(key=key, type_name=what)
        node.translation = tuple(middle) if not flat else (float(c[0]), float(c[1]), float(add(c[2], z)))
        node.rotation = tuple(way)
        super().__init__(node, *parts)
        self._first_effects(None, glow)

    @staticmethod
    def _closed(line, what: str):
        """The profile's line, a curve closed by way of the axis."""
        from . import outlines

        p = line.points
        size = float(np.abs(p).max())
        p[np.abs(p[:, 0]) <= 1e-9 * size, 0] = 0.0
        if (p[:, 0] < 0).any():
            _refuse(f"{what}(profile=...): it lies on both sides of the axis: keep it on one, or move the axis with "
                    "about_point=")
        if line.closed:
            return line
        ends = [(0.0, q[1]) for q in (p[-1], p[0]) if q[0] > 0]
        if not ends:
            back = outlines._unit(p[:1] - p[-1:])
            return line._replace(arrive=np.vstack([back, line.arrive[1:]]), leave=np.vstack([line.leave[:-1], back]), closed=True)
        more = outlines.straight(np.vstack([p[-1:], ends, p[:1]]), False)
        return outlines.Line(np.vstack([p, more.points[1:-1]]), np.vstack([more.arrive[-1:], line.arrive[1:], more.arrive[1:-1]]),
                             np.vstack([line.leave[:-1], more.leave[:1], more.leave[1:-1]]), True)

    @staticmethod
    def _swept(pieces, angle, n: int, look: dict) -> list:
        from . import outlines

        angle = X.maximum(angle, 0.0)  # below 0 it would be drawn inside out
        half = mul(0.5, angle)
        parts = []
        for piece in pieces:
            for line in piece:
                p, m = line.points, len(line.points)
                corner = ~line.smooth() | (p[:, 0] == 0)
                starts = np.nonzero(corner)[0] if corner.any() else np.array([0])
                for a, b in zip(starts, np.r_[starts[1:], starts[0] + m]):
                    if (p[np.arange(a, b + 1) % m, 0] > 0).any():
                        parts += [_Sweep(arc, angle, n, key=f"side{len(parts) + i}", **look)
                                  for i, arc in enumerate(outlines.arcs(line, a, b))]
            for name, facing, spin in (("start", -1.0, (0., 0., 0., 1.)), ("end", 1.0, (0., 0., X.sin(half), X.cos(half)))):
                face = Shape(*shapes.cut(piece[0], piece[1:], 0.0, facing), body=False)
                parts.append(_Turned(face, turn=spin, key=f"{name}{len(parts)}", **look))
        p = np.vstack([line.points for piece in pieces for line in piece])
        far, low, high = float(p[:, 0].max()), float(p[:, 1].min()), float(p[:, 1].max())
        for part in parts:  # whichever way a part is turned about the axis
            part.node.closed_box = (-far, -far, low, far, far, high)
        return parts


__all__ = ["Extrusion", "SolidOfRevolution", "Solid", "Sphere", "Dot3D", "Box", "Cube", "Prism", "Cylinder", "Cone", "Torus", "Line3D", "Arrow3D"]
