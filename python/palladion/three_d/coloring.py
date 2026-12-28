"""What every 3D surface is as an object: its place and size, and what an author says of its colour, one `color=`, or
`color_by=` with a `palette=` and a `color_range=`, or with a `ColorScale` as its palette."""

from __future__ import annotations

import math
from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core import ColorBy, meshes
from palladion.core.bodies import Skin
from palladion.core.nodes import thrown
from palladion.expr import call_site
from palladion.mobject import frame, stepping
from palladion.mobject.handle import Mobject
from palladion.mobject.owner import Owner
from palladion.paint.node import shaded
from palladion.theme.colors import linear_to_srgb, srgb_to_linear
from palladion.theme.colors import color as _color
from palladion.scale import ColorScale
from palladion.theme.palettes import DEFAULT_PALETTE, palette_stops

from .clear import ROUGHNESS, Clear, clear_of, make_clear, make_plain, refuse_look, said_clear
from .clear import refuse_beside as refuse_beside_clear
from .depth import Deep
from .emission import renew
from .images import ImagePaint, finish, lay, lean, shine, shone, spread, through_color, uncover, worn
from .materials import refuse_beside, wear_material, worn_material

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
stepping.register(globals())

_AXES = {"height": "z", "x": "x", "y": "y", "z": "z"}


class SpaceHandle(Mobject):
    """What has a place and a size in the scene's space. `_points` are its own points, n x 3, before its node's transform."""

    _Z_UP = True
    _expression_path = True  # a factor that follows a value may scale it: its node's transform takes one
    # Something that cuts it goes along with it (`mobject/cuts.py`), drawn in its coordinates as an owner's members are.
    RIGID, KEEPS_MEMBERS_PLACED, LAYS_OUT = True, False, False
    _member_groups, _member_read, _member_linear = Owner._member_groups, Owner._member_read, Owner._member_linear

    _HULL = None  # its outline in closed form (`frame.Hull`), for one whose size or direction follows a value

    def _point_groups(self, anchors: bool) -> list:
        return frame.map_points(self.node, self._points(), self._HULL)

    def _made_at(self, p) -> tuple:
        """The point `p` of it, as it was made, in its node's own space."""
        return tuple(p)

    def point_at(self, at):
        """The point `at` of it, in its own space, as it was made: `ball.point_at((0, 0, 1))` is the top of a ball of radius 1,
        wherever that goes. A point that follows it: `scene.camera.labels({skull.point_at((.2, -.9, 1.1)): "Nasal bone"})`,
        `P.Line3D(a.point_at((1, 0, 0)), b.point_at((-1, 0, 0)))`."""
        from .labels import point_at

        return point_at(self, at)

    def get_critical_point(self, direction):
        from palladion.mobject.handle import is_view
        from palladion.mobject.membership import owner_of
        from palladion.mobject.placement import _direction
        from palladion.mobject.values import point

        if (is_view(self) or _IN_CALL and stepping.CALL.get() is not None or self._submobjects or owner_of(self) is not None
                or frame.numbers(self.node)):
            return super().get_critical_point(direction)
        toward = np.sign(_direction(direction))  # said outright, so that what follows it stays a short expression
        low, high = frame.live_box(self.node, self._points(), self._HULL)
        return point([hi if s > 0 else lo if s < 0 else frame.mul(0.5, frame.add(lo, hi))
                      for lo, hi, s in zip(low, high, toward)])

    def _has_own_points(self) -> bool:
        return True

    def _frame_edit(self, L, about, v) -> None:
        from palladion.mobject.handle import _guard_edit

        if _IN_CALL and (call := stepping.CALL.get()) is not None:
            call.refuse_edit(self, "the frame")
        _guard_edit(self)
        frame.edit(self.node, L, about, v)

    def _free(self, name: str) -> None:
        """Refuses a new `name` where nothing may be set any more, or only an animation says what is."""
        from palladion.mobject.handle import _guard_edit, is_view

        if is_view(self):
            raise NotImplementedError(f"`.animate` sets the {name} of {self._real!r}, an image, which does not change yet: give "
                                      "it before the timeline")
        if _IN_CALL and (call := stepping.CALL.get()) is not None:
            call.refuse_edit(self, f"the {name}")
        _guard_edit(self)


class SurfaceHandle(Deep, SpaceHandle):
    """A lit surface. `get_center`, `width`, `depth` and the rest answer from the points it is drawn by; one that
    changes shape answers through `.live`."""

    _deep = None  # by a formula (`depth.py`)

    def _points(self) -> np.ndarray:
        """Its own points, n x 3, before its node's transform."""
        node = self.node
        if node.mesh is not None:
            return node.mesh[0].reshape(-1, 3)
        components = self.__dict__.get("_whole", node.components)
        if any(c.has_time for c in components[:3]):  # a tracker's value, another object's place, the time
            raise TypeError(f"{self!r} changes shape as the scene plays, so it has no one place or size: read it at each "
                            "moment, `surface.live.get_center()`, or place things by numbers")
        kept = self.__dict__.get("_grid_points")
        if kept is None or kept[0] is not components or kept[1] != node.samples:
            kept = self._grid_points = components, node.samples, grid_points(node, components)
        return kept[2]

    def _part(self, start, end):
        """`f(u, v)` of the surface from share `start` of its u range to `end`."""
        node = self.node
        if node.mesh is not None:
            raise NotImplementedError(f"{self!r} is a solid thing, which is not drawn on bit by bit: GrowFromCenter(it) or "
                                      "FadeIn(it) brings it in, and Create draws lines, curves and a formula's surface")
        low, high = node.u_range
        whole = node.components

        def part(u, v):
            along = frame.mul(high - low, start) + low + (end - start) * (u - low)
            return X.substitute(whole, {0: along, 1: v})

        return part

    def _reveal(self, start, end) -> list:
        """`Create` and its kin: the shares it is drawn between are two values the formula reads."""
        from palladion.mobject.tracker import ValueTracker
        from palladion.timeline.animation import Change

        shares = self.__dict__.get("_shares")
        if shares is None:
            shares = ValueTracker(0), ValueTracker(1)
            self._uncovers(*(s.value for s in shares))
            self._shares = shares
        return [Change(t.node, "value", lambda p, cur, f=f: (f(p), 0.0))
                for t, f in zip(shares, (start, end), strict=True) if f is not None]

    def _uncovers(self, start, end) -> None:
        """Has it be there from the share `start` of its u range to `end`."""
        uncover(self.node, repr(self), start, end)
        if self.node.lines is not None:  # they stay where they are on what is there
            self.node.trim_start, self.node.trim_end = start, end
        part = X.trace(self._part(start, end), 2)
        self._whole = self.node.whole = self.node.components
        self.node.components = part

    def _copied(self) -> None:
        super()._copied()
        renew(self.node)

    def _of_a_surface(self, name: str) -> None:
        """Refuses `name`, a word for surfaces, on what is drawn as none (`lines.LineHandle`)."""

    def _shine(self, name: str):
        image = shone(self.node, name)
        if image is not None:
            return image if isinstance(image, ImagePaint) else None
        return self.node.base(name)

    def _free(self, name: str) -> None:
        super()._free(name)
        if name == "clear":
            return
        if getattr(self.node, "clear", None) is not None:
            refuse_beside_clear(self._called(), name, self.node._clear_said)
        if self.node.shader is not None and name != "material" and not (self.node.shader.matter and name in ("metalness", "roughness")):
            refuse_beside(type(self).__name__, name, self.node.shader)

    def _called(self) -> str:
        """What a refusal calls it."""
        return type(self).__name__

    def _set_shine(self, name: str, value) -> None:
        self._free(name)
        if self.node.shader is not None and isinstance(value, ImagePaint):
            refuse_beside(type(self).__name__, name, self.node.shader)
        shine(self.node, type(self).__name__, getattr(self, "_closes", (False, False)), **{name: value})

    @property
    def color_by(self):
        """What number it is coloured by: "height", "x" or "y", "formula" for a function of u and v, "vertex" for a mesh's
        own, or None for one that has a colour."""
        by = getattr(self.node, "color_by", None)
        return by and {"z": "height"}.get(by.value, by.value)

    @color_by.setter
    def color_by(self, value) -> None:
        from palladion.mobject.handle import _guard_edit, is_view

        if is_view(self) or _IN_CALL and stepping.CALL.get() is not None:
            raise NotImplementedError("a surface keeps the number it is coloured by while the scene plays: give it `color_by=` a function "
                                      "of u and v that reads a `ValueTracker`, and animate that")
        self._of_a_surface("color_by")
        _guard_edit(self)
        if self.node.clear is not None:
            refuse_beside_clear(self._called(), "color_by", self.node._clear_said)
        if self.node.shader is not None:
            refuse_beside(type(self).__name__, "color_by", self.node.shader)
        if self.node.color_by is None:
            surface_color(self.node, type(self).__name__, color=None, default="height", color_by=value, palette=None, color_range=None)
        else:
            was = self.node.color_by
            derived = self.node.shape is not None and was.range == _sampled_range(self.node, was.value)  # which nobody stated
            self.node.color_by = replace(was, value=_value(self.node, value, type(self).__name__))
            if derived:  # the colours run over the other numbers
                self.node.color_by = replace(self.node.color_by, range=_sampled_range(self.node, self.node.color_by.value))

    def set_fill_by_checkerboard(self, *colors, **kwargs):
        refuse_checkerboard(f"{type(self).__name__}.set_fill_by_checkerboard(...)")

    def set_fill_by_value(self, *args, **kwargs):
        """Refused: Manim's name for `color_by=` with `palette=`."""
        _refuse(f"{type(self).__name__}.set_fill_by_value(axes, colorscale=, axis=): a surface is coloured by value as it is made: "
                "`color_by=\"height\"` (or \"x\", \"y\") with `palette=[(BLUE, -1), (GREEN, 0), (RED, 1)]`, whose numbers are its own heights")

    @property
    def roughness(self):
        """How rough it is, from 0, polished, to 1: a number, or an `ImagePaint` that says it at each place."""
        return self._shine("roughness")

    @roughness.setter
    def roughness(self, value) -> None:
        self._set_shine("roughness", value)

    @property
    def metalness(self):
        """How much of it is metal, from 0 to 1: a number, or an `ImagePaint`."""
        return self._shine("metalness")

    @metalness.setter
    def metalness(self, value) -> None:
        self._set_shine("metalness", value)

    @property
    def specular(self):
        """How much white gloss lies on what of it is no metal: 1 as on paint, glass or skin, 0 none at any angle, as on velvet
        or dry earth, above 1 more than those have, up to 25, a mirror. A number, or an `ImagePaint`."""
        return self._shine("specular")

    @specular.setter
    def specular(self, value) -> None:
        self._set_shine("specular", value)

    @property
    def coat(self):
        """How much of it lies under a clear coat, a layer of varnish, lacquer or water: 0, none, to 1. A number, or an `ImagePaint`
        whose red says it. The coat has a gloss of its own over whatever the surface is, and takes a little light from that."""
        return self._shine("coat")

    @coat.setter
    def coat(self, value) -> None:
        self._set_shine("coat", value)

    @property
    def coat_roughness(self):
        """How rough that coat is, from 0, polished, to 1: a number, or an `ImagePaint` whose green says it."""
        return self._shine("coat_roughness")

    @coat_roughness.setter
    def coat_roughness(self, value) -> None:
        self._set_shine("coat_roughness", value)

    @property
    def coat_normal(self):
        """The `ImagePaint` that says which way the coat faces at each place, or None: it lies level over what `normal` leans."""
        return worn(self.node, "coat_normal")

    @coat_normal.setter
    def coat_normal(self, value) -> None:
        self._free("coat_normal")
        lean(self.node, type(self).__name__, "coat_normal", value, getattr(self, "_closes", (False, False)))

    @property
    def anisotropy(self):
        """How far its gloss is drawn out one way, from 0 to 1, as on brushed or turned metal, hair cloth and satin: along the
        way in which its `u` grows (round a ball, a cylinder or a cone), or `anisotropy_turn` from there. Scratches run across that way.
        A number, or an `ImagePaint`: how much in its blue, and which way in its red and green."""
        return self._shine("anisotropy")

    @anisotropy.setter
    def anisotropy(self, value) -> None:
        self._set_shine("anisotropy", value)

    @property
    def anisotropy_turn(self):
        """The angle, in radians, from the way in which its `u` grows towards that of its `v`, along which its gloss is drawn out."""
        return self._shine("anisotropy_turn")

    @anisotropy_turn.setter
    def anisotropy_turn(self, value) -> None:
        self._set_shine("anisotropy_turn", value)

    @property
    def sheen(self):
        """The soft bright rim of fibres that stand off it, as on velvet, wool, felt, a peach or dust: a colour, a number from 0
        to 1 for a white one, or an `ImagePaint` in colours."""
        return self._shine("sheen")

    @sheen.setter
    def sheen(self, value) -> None:
        self._set_shine("sheen", value)

    @property
    def sheen_roughness(self):
        """How wide that rim is, from 0 to 1, 0.3 unless stated: a number, or an `ImagePaint` whose green says it."""
        return self._shine("sheen_roughness")

    @sheen_roughness.setter
    def sheen_roughness(self, value) -> None:
        self._set_shine("sheen_roughness", value)

    @property
    def translucent(self):
        """How much of the light that it scatters goes on through it, a thin sheet, to its other side, from 0 to 1: a number,
        or an `ImagePaint` that says it at each place."""
        return self._shine("translucency")

    @translucent.setter
    def translucent(self, value) -> None:
        self._set_shine("translucency", value)

    @property
    def translucent_color(self):
        """The colour of the light that goes through it, or an `ImagePaint` of it; None is the surface's own colour."""
        return self._through_color()

    @translucent_color.setter
    def translucent_color(self, value) -> None:
        self._set_through_color(value)

    @property
    def translucent_spread(self):
        """How widely it scatters what goes through it. At 1, or None, evenly to all sides, as thick paper does, so that nothing is seen
        through it. At 0 it goes straight on, as through stained glass: what stands behind is seen in the sheet's colour, and that colour lies on
        the floor behind it, sharp near by and softer further off. Between the two both grow softer, `.5` say. Or by the name of a thing:
        "stained glass", "frosted glass", "voile", "silk", "linen", "tracing paper", "tissue", "parchment" or "leaf"."""
        return self._through_spread()

    @translucent_spread.setter
    def translucent_spread(self, value) -> None:
        self._set_through_spread(value)

    def _through_spread(self):
        return self.node._spread_said

    def _set_through_spread(self, value) -> None:
        self._free("translucent_spread")
        spread(self.node, type(self).__name__, value)

    def _through_color(self):
        node = self.node
        return None if node.own_through else worn(node, "translucent_color") or linear_to_srgb(node.base("translucent_color"))

    def _set_through_color(self, value) -> None:
        self._free("translucent_color")
        through_color(self.node, type(self).__name__, value if value is None or isinstance(value, ImagePaint) else srgb_to_linear(_color(value)),
                      getattr(self, "_closes", (False, False)))

    @property
    def normal(self):
        """The `ImagePaint` that says which way it faces at each place, or None."""
        return worn(self.node, "normal")

    @normal.setter
    def normal(self, value) -> None:
        self._free("normal")
        lean(self.node, type(self).__name__, "normal", value, getattr(self, "_closes", (False, False)))

    @property
    def occlusion(self):
        """The `ImagePaint` that says how much of the light from all sides reaches each place, or None."""
        return worn(self.node, "occlusion")

    @occlusion.setter
    def occlusion(self, value) -> None:
        self._free("occlusion")
        lean(self.node, type(self).__name__, "occlusion", value, getattr(self, "_closes", (False, False)))

    def _put_cut_color(self, color) -> None:
        self.node.cut_color, self._style["cut_color"], self.node.inside = srgb_to_linear(color), color, None

    def _put_matter(self, matter) -> None:
        self.node.made_inside(matter._inside())
        self._style.pop("cut_color", None)

    @property
    def closed(self) -> bool:
        """Whether it bounds a body, so that a face closes it where it is cut open (`cut_by`); else it is a sheet, whose back
        shows there. `closed=True` or `False` says so where the SDK's own answer is wrong."""
        return self.node.bounds_body()

    @closed.setter
    def closed(self, value) -> None:
        _guard_closed(self)
        say_closed(self.node, type(self).__name__, value)

    @property
    def material(self):
        """The `ShaderMaterial` it is made of, or None. Setting one puts it in the place of the colours, the images and the
        shine that it had; None gives it back its one colour."""
        return worn_material(self.node)

    @material.setter
    def material(self, value) -> None:
        self._free("material")
        wear_material(self.node, type(self).__name__, value)

    @property
    def clear(self) -> Clear | None:
        """What it is as a clear solid (`P.Clear`), glass, water or a gem, or None. Setting one puts it in the place of the colours, the
        images and the shine that it had; None gives it back its colour. Its tint and its roughness are animated,
        `gem.animate.set(clear="sapphire")`."""
        return self._said_clear()

    @clear.setter
    def clear(self, value) -> None:
        self._set_clear(value)

    def _said_clear(self) -> Clear | None:
        return said_clear(self.node)

    def _set_clear(self, value) -> None:
        self._free("clear")
        if value is None:
            make_plain(self.node, type(self).__name__)
        else:
            make_clear(self.node, self._called(), clear_of(value), own=self._own_thickness())

    def _own_thickness(self) -> float | None:
        """The mean way through it, where it is a formula's surface whose maker knows that."""
        return None

    @property
    def casts_shadows(self) -> bool:
        """Whether it throws a shadow."""
        return self.node.casts_shadows

    @casts_shadows.setter
    def casts_shadows(self, value) -> None:
        self._for_the_film("casts_shadows", bool(value), "whether it throws a shadow")

    @property
    def lights_others(self) -> float:
        """How much its emission lights other things, over what is seen of it: 1 as it is, 0 not at all, more than 1 as film crews
        hide a lamp behind what glows."""
        return getattr(self.node, "lights_others", 0.0)

    @lights_others.setter
    def lights_others(self, value) -> None:
        self._for_the_film("lights_others", thrown(value), "how much it lights others")

    def _for_the_film(self, name: str, value, what: str) -> None:
        from palladion.mobject.at_line import FilmHolds
        from palladion.mobject.handle import _guard_edit, is_view

        if value or name != "casts_shadows":
            self._of_a_surface(name)
        if is_view(self):
            raise FilmHolds(f"{self._real!r}: {what} holds for the whole film: say {name}= where it "
                            "is made, or show a copy that says otherwise in its place")
        if _IN_CALL and (call := stepping.CALL.get()) is not None:
            call.refuse_edit(self, what)
        _guard_edit(self)
        setattr(self.node, name, value)


def grid_points(node, components=None) -> np.ndarray:
    """The points of a formula's surface that does not change, those the engine draws it by."""
    from palladion.layout.ink import _Over

    nu, nv = node.samples
    u = np.repeat(np.linspace(*node.u_range, nu), nv)
    v = np.tile(np.linspace(*node.v_range, nv), nu)
    over = _Over([u, v], {})
    with np.errstate(all="ignore"):
        points = np.stack([np.broadcast_to(np.asarray(over.value(c, None), float), u.shape)
                           for c in (components or node.components)[:3]], 1)
    return points[np.isfinite(points).all(1)]


class NotClosedWarning(UserWarning):
    """CUT_NOT_CLOSED (a registered warning code), at the author's line."""

    def __init__(self, message: str):
        self.code, self.text = "CUT_NOT_CLOSED", message
        super().__init__(message)

    def __str__(self) -> str:
        return f"{self.code}: {self.text}"


def _guard_closed(h) -> None:
    from palladion.mobject.at_line import FilmHolds
    from palladion.mobject.handle import _guard_edit, is_view

    if is_view(h):
        raise FilmHolds(f"{h._real!r}: whether it is closed holds for the whole film: say closed= where it is made")
    if _IN_CALL and (call := stepping.CALL.get()) is not None:
        call.refuse_edit(h, "whether it is closed")
    _guard_edit(h)


def _yes(what: str, value) -> bool:
    if not isinstance(value, (bool, np.bool_)):
        raise TypeError(f"{what}(closed={value!r}): True where it bounds a body, False where it is a sheet")
    return bool(value)


def say_all_closed(surfaces: list, value) -> None:
    """The author says of an object, whose surfaces' handles these are, whether it bounds a body. Those that may bound one
    together, as the parts of a mesh in several materials, are then one, holes or not, but for those that are one alone."""
    together: dict = {}
    for h in surfaces:
        _guard_closed(h)
        value = _yes(type(h).__name__, value)
        if h.node.skin is not None:
            together.setdefault((id(h.node.parent), id(h.node.skin)), []).append(h)
    for held in together.values():
        n = held[0].node
        if len(held) < len(n.skin.beside(n)):  # a part of them, each for itself
            continue
        rest = [h for h in held if not h.node.alone()]
        if len(rest) < 2 and value:
            continue
        said = Skin(n.skin.turns, value)
        for h in held:
            h.node.skin = said
            if not value:
                h.node.closed = False
        if value and not said.bodies(n):
            _warn_not_closed(f"{', '.join(map(repr, rest[:3]))}{' and more' if len(rest) > 3 else ''}, together closed=True",
                             "together they face inwards or bound no volume, so there is no body where they are cut")
        done = {id(h) for h in (rest if value else held)}
        surfaces = [h for h in surfaces if id(h) not in done]
    for h in surfaces:
        if not (value and h.node.alone()):
            say_closed(h.node, type(h).__name__, value)


def _warn_not_closed(what: str, why: str) -> None:
    from palladion.ir.diagnostics import warn_at

    warn_at(NotClosedWarning(f"{what}: {why}"), *call_site())


def say_closed(node, what: str, value) -> None:
    """The author says whether `node` bounds a body, by itself, and is told where it can't."""
    node.closed, node.skin = _yes(what, value), None
    if not value:
        return
    if node.mesh is not None:
        found = meshes.volume(*node.mesh[:2])
    elif any(c.has_time for c in node.components[:3]):
        return
    else:
        from palladion.core.lighting import _grid

        points, sides = _grid(node)
        if not np.isfinite(points).all():
            return
        found = meshes.volume(points, sides)
    if not found > 0:
        turned = "list the corners of each face the other way round" if node.mesh is not None else "exchange u and v"
        _warn_not_closed(f"{what}(closed=True)",
                         f"it faces inwards, as a room does, so no face would close it where it is cut: {turned}" if found < 0 else
                         "it bounds no volume, so there is no body where it is cut")


def _refuse(message: str):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = call_site()
    raise DiagnosticError("SURFACE_COLOR_INVALID", message, file, line)


def refuse_checkerboard(what: str):
    _refuse(f"{what}: a surface shows its shape by thin lines, `lines=(32, 32)`, and by its colours. Two colours by turns are a picture: "
            "`color=P.ImagePaint([[a, b], [b, a]], repeat=16, pixelated=True)`, with a and b as three bytes")


def refuse_lines(message: str):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = call_site()
    raise DiagnosticError("SURFACE_LINES_INVALID", message, file, line)


def _value(node, color_by, what: str) -> str:
    """`color_by` as a ColorBy's value; `node` gets the numbers it stands for."""
    if isinstance(color_by, str) and color_by in _AXES:
        return _AXES[color_by]
    if callable(color_by) and node.mesh is None:
        number = X.trace(color_by, 2)
        if len(number) != 1:
            _refuse(f"{what}(color_by=<function>): one number for each u and v, and this gives {len(number)}")
        node.components = (*node.components[:3], *number)
        return "formula"
    if node.shape is not None:
        if not isinstance(color_by, str) or color_by not in node.shape.names:
            _refuse(f'{what}(color_by={color_by!r}): write "height", "x" or "y"' + "".join(f", {n!r}" for n in node.shape.names))
        node.shape_value, node.values = color_by, np.zeros(0)
        return "vertex"
    if node.mesh is not None and node.values is not None:
        return "vertex"
    _refuse(f'{what}(color_by={color_by!r}): write "height", "x" or "y", ' +
            ("a function of u and v that gives a number" if node.mesh is None else "or a number for each vertex"))


def _sampled_range(node, value: str) -> tuple[float, float]:
    """What the number that colours a mesh given over time runs over, in all its moments."""
    if value == "vertex":
        low, high = node.shape.value_range(node.shape_value)
    else:
        axis = "xyz".index(value)
        low, high = min(s.low[axis] for s in node.shape.samples), max(s.high[axis] for s in node.shape.samples)
    return (low, high) if low < high else (low - .5, high + .5)


def surface_look(node, what: str, *, material, color, default, color_by=None, palette=None, color_range=None, metalness=0.0,
                 roughness=ROUGHNESS, specular=1.0, normal=None, occlusion=None, emission=None, emission_strength=1, unlit: bool = False,
                 clear=None, lines=None, own_thickness=None, closes=(False, False), **over) -> None:
    """What `node` is made of: a `ShaderMaterial`, or a clear solid, or its colour and how it shines, each a number or an image, and
    what lies over it (`images.OVER`); or a `ShaderMatter`, which says no more than its colour, how it shines and a light of its own."""
    if clear is not None:
        some = lambda value, none: isinstance(value, ImagePaint) or frame.is_live(value) or value != none  # noqa: E731
        refuse_look(what, clear, {
            "material": material is not None, "color": color is not None, "color_by": color_by is not None, "palette": palette is not None,
            "color_range": color_range is not None, "lines": bool(lines), "roughness": roughness is not ROUGHNESS,
            "metalness": some(metalness, 0.0), "specular": some(specular, 1.0), "normal": normal is not None,
            "occlusion": occlusion is not None, "emission": emission is not None, "unlit": unlit, **dict.fromkeys(over, True)})
        make_clear(node, what, clear_of(clear), own=own_thickness,
                   plain=("height" if default == "height" else srgb_to_linear(_color(default)), 0.0, float(ROUGHNESS)))
        return
    if material is None:
        surface_color(node, what, color=color, default=default, color_by=color_by, palette=palette, color_range=color_range, closes=closes)
        finish(node, what, metalness=metalness, roughness=roughness, specular=specular, normal=normal, occlusion=occlusion, emission=emission,
               emission_strength=emission_strength, unlit=unlit, closes=closes, **over)
        return
    polished = getattr(getattr(material, "node", None), "matter", False)
    beside = {"color": isinstance(color, ImagePaint), "color_by": color_by is not None, "palette": palette is not None,
              "color_range": color_range is not None, "metalness": isinstance(metalness, ImagePaint) or not polished and metalness != 0.0,
              "roughness": isinstance(roughness, ImagePaint) or not polished and roughness != 0.5, "normal": normal is not None,
              "specular": isinstance(specular, ImagePaint) or specular != 1.0, "occlusion": occlusion is not None,
              "emission": isinstance(emission, ImagePaint) or not polished and emission is not None, "unlit": unlit, **dict.fromkeys(over, True)}
    if (stated := [name for name, is_stated in beside.items() if is_stated]):
        refuse_beside(what, stated[0], material)
    wear_material(node, what, material, srgb_to_linear(_color(default)) if getattr(material, "_own", False) and default != "height" else (0.5, 0.5, 0.5))
    if polished:
        finish(node, what, metalness=metalness, roughness=roughness, emission=emission, emission_strength=emission_strength, closes=closes)
    if color is not None:
        node.base_color = srgb_to_linear(_color(color))


def surface_color(node, what: str, *, color, default, color_by, palette, color_range, closes=(False, False)) -> None:
    """Colours `node`. With nothing stated `default` colours it: a colour, or "height" by the default palette."""
    if color is not None and (color_by is not None or palette is not None or color_range is not None):
        _refuse(f"{what}(color=..., color_by=...): color= gives the surface one colour, and color_by=, palette= and "
                "color_range= colour it by value: write one of the two")
    if color is None and color_by is None:
        if palette is not None or color_range is not None or default == "height":
            color_by = "height"
        else:
            color = default
    if shaded(color):
        _refuse(f"{what}(color={color!r}): a ShaderPaint is for a flat shape. A surface wears a ShaderMaterial, `material=`")
    if isinstance(color, ImagePaint):
        node.base_color = (1.0, 1.0, 1.0)
        lay(node, what, color, "color", closes=closes)
        return
    if color is not None:
        node.base_color = srgb_to_linear(_color(color))
        return
    value = _value(node, color_by, what)
    if isinstance(palette, ColorScale):
        if color_range is not None:
            _refuse(f"{what}(palette={palette!r}, color_range=...): the scale has the range of its own, one for all that wears it: "
                    "`P.ColorScale(..., range=(0, 40))`")
        node.color_scale, stops = palette.node, palette.node.stops
        node.color_by = ColorBy(value, stops)
        node.base_color = srgb_to_linear(palette.missing or (0.5, 0.5, 0.5))
        return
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
    if span is None and node.shape is not None:
        span = _sampled_range(node, value)
    node.color_by = ColorBy(value, tuple((tuple(c), min(max(p, 0.0), 1.0)) for c, p in stops), span)
    node.base_color = srgb_to_linear(min(stops, key=lambda s: abs(s[1] - 0.5))[0])  # what get_color answers
