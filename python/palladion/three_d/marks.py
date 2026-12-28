"""`P.Mark(what, on=, at=, width=)`: something painted onto things of the 3D scene (C5; docs/doperpowers/specs/2026-12-25-marks.md).

A mark is a function of a place in space: how much of it is there, and of what it is made. The engine asks it at each point of what it
lies on, so it needs no u and v, has no thickness and runs on over the seam between two things."""

from __future__ import annotations

import math

import numpy as np

from palladion.core.nodes import Surface, SurfaceMark
from palladion.expr import call_site
from palladion.mobject import at_line
from palladion.mobject.frame import is_live, standing
from palladion.mobject.handle import Mobject, own_nodes
from palladion.mobject.slots import after
from palladion.mobject.values import as_point
from palladion.paint.images import ImagePaint
from palladion.paint.node import shaded
from palladion.paint.videos import VideoPaint
from palladion.theme import constants as C
from palladion.theme.colors import color as _color
from palladion.theme.colors import srgb_to_linear

from . import laid
from .coloring import SpaceHandle, SurfaceHandle
from .emission import give, renew
from .images import lay, shine

_BLENDS = ("normal", "multiply")


def _refuse(message: str, fix: str | None = None, code: str = "MARK_INVALID"):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError(code, message, *call_site()[:2], fix=fix)


def _later(message: str, fix: str | None = None):
    _refuse(message, fix, "NOT_DRAWN_YET")


def _length(what: str, value, least_open: bool = True):
    if value is None:
        return None
    if isinstance(value, bool) or not isinstance(value, (int, float, np.integer, np.floating)) or not math.isfinite(value) or \
            value < 0 or least_open and value == 0:
        _refuse(f"Mark({what}={value!r}): a length in units, {'above 0' if least_open else '0 or more'}: the mark's own size is a number, "
                "and `mark.animate.scale(2)` changes it.")
    return float(value)


class Mark(SpaceHandle):
    """`Mark(P.ImagePaint("label.png"), on=bottle, at=(0, -1, .4), width=.6)`: a picture or a colour painted onto a thing. It has no
    thickness, follows every form and runs on over the seam between two things: a name on a bottle, a stain, a stripe over a wall and
    its door. `on` is the thing it lies on, or a list of them; without it, every solid of the scene.

    It lies where `at`, a point, is nearest to the thing, and faces out there; `up` is the direction in which its top points, up in the
    scene unless stated. `facing=` says instead which way it faces, as if it were thrown onto the thing from there. `width` and
    `height` are its size: of a picture one gives the other, a colour without either has no edge. It reaches as far before and
    behind its place as it is large, or `depth`, and leaves out what turns away from it by more than 80 degrees.

    It sticks: from the line that made it, or put it somewhere, it goes along with whatever it lies on. With `sticks=False` it stays
    where it is and things pass under it, as they do under light. It is moved, turned, faded and coloured as any object is.

    Fade a group and each thing in it fades with its paint as one. Fade the mark alone and the surface beneath shows through.

    It is paint, and hides what is below: `roughness`, `metalness`, `coat`, `coat_roughness` and `emission` say of what it is made.
    `sheer=True` changes only what it states and lets the rest show: `Mark(P.WHITE, on=wall, at=q, width=2, sheer=True, coat=1)` is varnish
    where it lies if its colour is left out, `Mark(None, ...)`. `blend="multiply"` darkens what is below, as a stain or a drawn shadow does.
    `Copies(P.Mark(sole, on=sand, width=.1), prints)` lays one for each row of a table, which says where by its columns `place` and `turn`:
    the mark faces out along the row's z, its top to the row's y. `Copies(lambda r: P.Mark(spot, width=.1, color=r.tint), P.Rows.on(wall, 500))`
    strews them over a thing and goes along with it, whatever it does; `on=` is that thing unless stated.
    A hundred cost hardly more than one, two thousand about 1.5 ms a frame more on a data centre card.

    `color=` tints a picture. `soft` is how far its edge fades. On an open sheet it lies on the side that it faces, or on `side="back"`, or "both"."""

    def __init__(self, what, *, on=None, at=None, facing=None, up=None, width=None, height=None, depth=None, color=None, opacity=None,
                 roughness=None, metalness=None, coat=None, coat_roughness=None, emission=None, emission_strength=None, sheer: bool = False,
                 sticks: bool = True, blend: str = "normal", soft=0.0, side: str = "front", around=False, key: str | None = None):
        if around:
            _later("Mark(around=...): a mark that is laid round a thing, as a label is round a bottle, is not drawn yet.",
                   "One that is thrown from one side, at= and width=, is.")
        self._refuse_what(what)
        if side not in SurfaceMark.SIDES:
            _refuse(f"Mark(side={side!r}): one of {', '.join(map(repr, SurfaceMark.SIDES))}.")
        things = self._listed(on)
        width, height, depth = _length("width", width), _length("height", height), _length("depth", depth)
        picture = isinstance(what, ImagePaint)
        if picture:
            if width is None and height is None:
                _refuse(f"Mark({what!r}): how large is it?", "Say width= or height=, in units; the other follows from the picture.")
            high, wide = what.pixels.shape[:2]
            width, height = width or height * wide / high, height or width * high / wide
        elif width is not None or height is not None:
            width, height = width or height, height or width
        size = None if width is None else (width, height)
        reach = depth if depth is not None else None if size is None else max(size)
        node = SurfaceMark(key=key, type_name="PaintedMark", on=[n for h in things for n in own_nodes([h], "Mark(on=...)")] if things else None,
                           size=size, sticks=sticks, sheer=sheer, sides=side, soft=_length("soft", soft, False),
                           **({} if reach is None else {"near": -reach, "far": reach}))
        node.mesh = _corners(size)
        if picture:
            if what.alpha_cutoff is not None:
                _refuse(f"Mark({what!r}): a mark cuts no holes: where its picture lets through, what is below shows.", "Leave alpha_cutoff= out.")
            node.base_color = (1.0, 1.0, 1.0) if color is None else srgb_to_linear(_color(color))
            lay(node, "Mark", what, "color")
        elif what is not None or color is not None:
            if what is not None and color is not None:
                _refuse(f"Mark({what!r}, color={color!r}): its colour is said twice.", "color= tints a picture.")
            node.base_color = srgb_to_linear(_color(what if what is not None else color))
        elif not sheer:
            _refuse("Mark(None): paint has a colour.", "sheer=True lets that of the thing show.")
        said = {k: v for k, v in (("roughness", roughness), ("metalness", metalness), ("coat", coat), ("coat_roughness", coat_roughness)) if v is not None}
        for name, v in said.items():
            self._refuse_picture(name, v)
        shine(node, "Mark", **said)
        lit = {k: v for k, v in (("emission", emission), ("emission_strength", emission_strength)) if v is not None}
        self._refuse_picture("emission", emission)
        if lit:
            give(node, "Mark", **lit)
        if opacity is not None:
            node.opacity = opacity
        place, z = self._found(things, at, facing, size)
        if place is None:
            place, node.by_row = np.zeros(3), call_site()
        if is_live(*place) or any(place):
            node.translation = tuple(place)
        node.rotation, node.angle, _, _ = standing(np.stack([*_across(z, up), z], 1))
        super().__init__(node)
        self.set_blend(blend)
        self._lay(things)

    # -- what it is given ------------------------------------------------------------------------------------------------
    @staticmethod
    def _refuse_what(what) -> None:
        if isinstance(what, VideoPaint):
            _later(f"Mark({what!r}): a video is not painted onto things yet.", "A picture is, and a surface wears a video as its color=.")
        if isinstance(what, Mobject):
            _later(f"Mark({what!r}): a drawing or a curve is not painted onto things yet.", "Give a picture, P.ImagePaint(\"file.png\"), or a colour.")
        if callable(what) and not isinstance(what, str):
            _later("Mark(function): a mark that is a rule of the place is not drawn yet.", "Give a picture, or a colour with soft=.")
        if shaded(what) or hasattr(what, "_own") and not isinstance(what, ImagePaint):
            _later(f"Mark({what!r}): a shader is not painted onto things yet.", "Give a picture, or a colour.")

    @staticmethod
    def _refuse_picture(name: str, value) -> None:
        if isinstance(value, ImagePaint):
            _later(f"Mark({name}={value!r}): of a mark's qualities only its colour is a picture yet.", f"Give {name}= {'a colour' if name == 'emission' else 'a number'}.")

    @staticmethod
    def _listed(on) -> list:
        if on is None:
            return []
        things = list(on) if isinstance(on, (list, tuple)) else [on]
        for h in things:
            if not isinstance(h, Mobject):
                _refuse(f"Mark(on={h!r}): the thing it lies on, or a list of them.")
            if isinstance(h, Mark):
                _refuse(f"Mark(on={h!r}): that is a mark itself.", "Lay both on the thing; the one with the higher set_z_index, or that was added later, is on top.")
            if not any(m.node is not None and holds_surface(m.node) for m in h.get_family()):
                _refuse(f"Mark(on={h!r}): it holds no surface, and only solids and surfaces take a mark.")
        if not things:
            _refuse("Mark(on=[]): it names nothing to lie on.", "Leave on= out where it lies on every solid.")
        return things

    def _found(self, things: list, at, facing, size) -> tuple:
        """Where it lies, and the direction it faces."""
        z = None
        if facing is not None:
            z = as_point(facing, "Mark(facing=...)")
            if is_live(*z) or not np.linalg.norm(z.astype(float)):
                _refuse(f"Mark(facing={facing!r}): a direction, `P.LEFT` or three numbers.")
            z = z.astype(float) / np.linalg.norm(z.astype(float))
        if at is None:
            if z is None:
                return None, np.array(C.OUT, float)  # rows say where (`Copies`), or `laid.lie` asks
            if size is None or not things:
                return np.zeros(3), z
            try:
                return np.mean([h.get_center().astype(float) for h in things], 0), z
            except TypeError:
                _refuse("Mark(facing=...): the middle of what it lies on is not known here.", "Say at= too, the middle of the mark.")
        p = as_point(at, "Mark(at=...)")
        if is_live(*p) or not things:
            if z is None:
                _refuse("Mark(at=...): " + ("its place follows a value" if things else "without on= it lies on every solid") + ", so which way it faces is not known here.",
                        "Say facing= too.")
            return p, z
        from .copies import Copies
        from .strewn import in_scene, nearest, parts_of

        if z is not None and any(isinstance(m, Copies) for h in things for m in h.get_family()):
            return p, z  # which copy is nearest isn't asked: it is thrown from there
        corners, normals = in_scene([p for h in things for p in parts_of(h, f"Mark(on={h!r}, at=...)", "marks", 1 << 30, "MARK_INVALID")])
        (t,), (shares,), _ = nearest(p.astype(float)[None], corners)
        if z is None:
            z = shares @ normals[t]
            long = np.linalg.norm(z)
            if not long > 0:
                z = np.cross(corners[t, 1] - corners[t, 0], corners[t, 2] - corners[t, 0])
                long = np.linalg.norm(z)
            z = z / long
        return shares @ corners[t], z

    def _by_rows(self, rows) -> None:
        """It is there once for each of `rows`: on what those are on, unless it says, and going along with that as they do."""
        node = self.node
        if rows.lies_on:
            node.on = node.on or tuple(rows.lies_on)
            node.goes_along = node.sticks
            node.__dict__.pop("laid_as", None)

    # -- as an object ----------------------------------------------------------------------------------------------------
    _points = SurfaceHandle._points
    _shine, _set_shine = SurfaceHandle._shine, SurfaceHandle._set_shine
    roughness, metalness = SurfaceHandle.roughness, SurfaceHandle.metalness
    coat, coat_roughness = SurfaceHandle.coat, SurfaceHandle.coat_roughness

    def set_blend(self, mode: str) -> Mark:
        """Whether it lies over what is below it, "normal", or multiplies it, "multiply", as a stain or a drawn shadow does."""
        if mode not in _BLENDS:
            _refuse(f"{self!r}: blend={mode!r}: a mark lies over what is below it, \"normal\", or multiplies it, \"multiply\".")
        return super().set_blend(mode)

    def _copied(self) -> None:
        super()._copied()
        renew(self.node)

    def _frame_edit(self, L, about, v) -> None:
        node, was = self.node, self.node.__dict__.get("laid_as")
        super()._frame_edit(L, about, v)
        if was is not None:
            self._lay(was.things)
            # Its things may be moved by the same edit.
            after(lambda carriers: setattr(node, "laid_as", laid.again(was, node.laid_as, L, about, v, carriers)))

    def _lay(self, things) -> None:
        """It lies on things as they stand at this line."""
        if self.node.sticks:
            self.node.laid_as = laid.laid(self.node, things)

    def _reveal(self, start, end) -> list:
        _later(f"Create({self!r}): a mark is not drawn on bit by bit yet.", "FadeIn(mark) brings it on.")


def _corners(size) -> tuple:
    """What its object is measured by: the four corners of its picture, or, where it has no edge, its middle."""
    x, y = (0.0, 0.0) if size is None else (size[0] / 2, size[1] / 2)
    points = np.array([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0)] if size else [(0, 0, 0)], float)
    return points.reshape(-1), np.zeros(0, np.uint32), np.zeros(0)


def _across(z: np.ndarray, up) -> tuple:
    """Which way its right and its top point, facing along `z`."""
    if up is None:
        way = np.array(C.OUT if abs(z[2]) < .999 else C.UP, float)
    else:
        way = as_point(up, "Mark(up=...)")
        if is_live(*way):
            _refuse(f"Mark(up={up!r}): a direction, `P.OUT` or three numbers.")
        way = way.astype(float)
    y = way - (way @ z) * z
    if not np.linalg.norm(y) > 1e-9 * max(np.linalg.norm(way), 1e-300):
        _refuse(f"Mark(up={up!r}): that is the way it faces, or none: its top points along the thing.")
    y = y / np.linalg.norm(y)
    return np.cross(y, z), y


def holds_surface(n) -> bool:
    return isinstance(n, Surface) or any(map(holds_surface, n.children))


__all__ = ["Mark"]
