"""Water, milk, honey and what else runs, falls, splashes and comes to rest level: `P.Liquid`.

It is stuff that the engine works out, moment after moment, from where it is as the scene begins and from how the things that hold it
move. Metres and seconds."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.core import Node, Surface, bakes, invocation, shapes
from palladion.mobject.frame import is_live
from palladion.mobject.handle import Mobject
from palladion.mobject.membership import everything
from palladion.mobject.values import fold, is_expr
from palladion.theme.colors import WHITE
from palladion.timeline import whole as whole_scene

from .clear import ROUGHNESS, Clear, clear_of
from .cloth import _nodes
from .coloring import SurfaceHandle, surface_look
from .solids import _refuse
from .tap import Tap


@dataclass(frozen=True)
class _Kind:
    weight: float  # kilograms a cubic metre
    tension: float  # newtons a metre, against air
    clear: tuple[float, str] | None = None  # its index, and what white light has become once through as much of it as there is
    color: str = "#ffffff"  # of one that nothing is seen through
    roughness: float = .12
    thick: float = .001  # pascal seconds
    wets: float = .7  # the cosine of the angle in which it meets what it touches: 1, it creeps over all
    heap: bakes.Stuff | None = None  # of what is no liquid at all, see heap.py


KINDS = {
    "water": _Kind(998, .0728, (1.333, "#f3f9fb")), "tea": _Kind(1000, .070, (1.333, "#c8701c")), "coffee": _Kind(1010, .065, (1.335, "#3a1a08")),
    "wine": _Kind(990, .052, (1.344, "#5c0512")), "white wine": _Kind(990, .052, (1.344, "#f0e2a0")), "beer": _Kind(1010, .045, (1.340, "#e0951e")),
    "whisky": _Kind(940, .035, (1.36, "#e6a748"), wets=.95), "oil": _Kind(915, .032, (1.47, "#e8d256"), thick=.07, wets=.9), "milk": _Kind(1030, .047, None, "#f7f3e8"),
    "juice": _Kind(1040, .050, None, "#f08c1c"), "ink": _Kind(1050, .045, None, "#0c0e16", .06), "blood": _Kind(1060, .056, None, "#6a0508", .08, thick=.004),
    "syrup": _Kind(1330, .075, (1.46, "#b4560e"), thick=1.2, wets=.9), "honey": _Kind(1420, .060, (1.49, "#d98a0b"), thick=8, wets=.9),
    "chocolate": _Kind(1270, .045, None, "#3a1b0c", .2, thick=2.5, wets=.9), "cream": _Kind(1000, .045, None, "#fbf3e0", .2, thick=.1), "paint": _Kind(1300, .035, None, "#d8262c", .15, thick=.8, wets=.9),
}
_THIN = Clear("water", tint="#a9d6cc", after=1.0)  # of a sea
_FINE, _DRAFT = 40, 14  # cells across what it fills
_LEAST = .0008  # metres


class Liquid(SurfaceHandle):
    """What runs, falls, splashes and comes to rest by itself: `P.Liquid(jug, "water", level=.8)` stands in a jug, a glass, a tub, any solid,
    mesh, model or group of them with a hollow that holds it as it stands when the scene begins, and is poured where that is tilted, thrown
    where it is flung. Move the vessel, and the liquid goes by that alone.

    `kind` is "water", "tea", "coffee", "wine", "white wine", "beer", "whisky", "oil", "syrup" or "honey", which are clear, or "milk",
    "cream", "juice", "ink", "blood", "chocolate" or "paint". Thick ones run slowly, fold and coil. `thick=` is another thickness than its kind's, pascal
    seconds: water has .001, oil .07, honey 8. `clear=` is another look of a clear one, a name or a `P.Clear`, `color=` the colour of one that nothing is seen through, and the
    other words of a solid's look work as they do there.

    How much of it there is: `level`, from 0, the hollow's bottom, to 1, its brim, .8 if you say nothing; or `litres`. With `whole=True` it has no
    vessel: all that lies in the skin of the thing is liquid as the scene begins, and falls, `P.Liquid(block, whole=True, touches=floor)`. The
    thing itself is seen only if you add it to the scene. Several things in a list are filled each to that level.

    Or it is a part of a `P.Sea`, for what falls into that, breaks through it or lies in it near the camera: `P.Liquid(sea, touches=ball)` splashes, where a
    sea alone has waves. A box of the sea about the first thing that it touches is worked out, wherever that goes, and beyond it the sea goes on. `size=(along x,
    along y, how deep)` is another box, in metres, `around=` a place (x, y) or a thing that it is about. It looks as its sea does. `finest` is then a hundred-and-twentieth of the box.

    Or it comes out of a `P.Tap`, for as long as that is open: `P.Liquid(tap, "water", touches=basin)`, `P.Liquid([basin, tap], level=.3, touches=floor)`.

    `touches` is what else it meets, one or a list: the glass it is poured into, the table, the floor, moving or not. What isn't named lets it
    through. What is loose in a `P.Loose` is moved by it, and floats, sinks or is washed away: name it here, and there what it falls onto. `finest` is how small the smallest is that it shows, metres; left out, a fortieth of what it fills. Half of that is about
    ten times as much to work out, and `--draft` takes it coarser. `settle` is how many seconds it has been going when it is first seen.

    It lies in the scene: a place, a turn or a size of its own does nothing to it, so a group of a jug and its water may be moved whole. It fades by
    its `opacity`. Two liquids that mix are not worked out yet."""

    _kinds = KINDS

    def __init__(self, fills, kind: str = "water", *, level=None, litres=None, whole: bool = False, touches=None, finest: float | None = None, thick: float | None = None,
                 settle: float = 0, color=None, clear=None, material=None, metalness=0.0, roughness=ROUGHNESS, opacity=None, casts_shadows: bool = True,
                 around=None, size=None, key: str | None = None, **over):
        bakes.made = True
        what = type(self).__name__
        sea = fills if isinstance(fills, SurfaceHandle) and hasattr(type(fills), "_bears") else None
        if sea is None and (around is not None or size is not None):
            _refuse(f"P.{what}(around=, size=): they say which part of a P.Sea is worked out, P.Liquid(sea, touches=...)")
        if kind not in self._kinds:
            _refuse(f"P.{what}(kind={kind!r}): there are {', '.join(self._kinds)}")
        k = self._kinds[kind]
        for name, v, low, high, says in (("level", level, 0, 1, "from 0, the hollow's bottom, to 1, its brim"), ("litres", litres, 0, math.inf, "a number above 0"),
                                         ("finest", finest, 0, math.inf, "metres, a number above 0"), ("thick", thick, 0, math.inf, "pascal seconds, a number above 0")):
            if v is not None and (is_expr(v) or isinstance(v, bool) or not (math.isfinite(v) and (low < v <= high or v == 0 == low and name == "level"))):
                _refuse(f"P.{what}({name}={v!r}): {says}")
        if is_expr(settle) or not (math.isfinite(settle) and settle >= 0):
            _refuse(f"P.{what}(settle={settle!r}): seconds, a number not below 0")
        if (level is not None) + (litres is not None) + bool(whole) > 1:
            _refuse(f"P.{what}: level=, litres= and whole=True each say how much of it there is. Give one of them")
        if sea is not None:
            said = dict(level=level, litres=litres, whole=whole, thick=thick, settle=settle, color=color, clear=clear, material=material, **over)
            if given := [name for name, v in said.items() if v not in (None, False, 0)] + (["kind"] if kind != "water" else []):
                _refuse(f"P.{what}(sea, {given[0]}=...): a part of a sea is that sea's water, as deep and of its look: say it of the P.Sea")
            return self._begins_in(sea, touches, around, size, finest, opacity, key)
        things, touched = list(fills) if isinstance(fills, (list, tuple)) else [fills], _nodes(touches) or ()
        if not things or not all(isinstance(t, (Mobject, Node)) for t in things):
            _refuse(f"P.{what}({fills!r}): what it fills, a solid, a mesh, a model or a group of them, one or a list")
        if not all(isinstance(t, Node) for t in touched):
            _refuse(f"P.{what}(touches={touches!r}): solids and meshes of the scene, one or a list")
        if clear is not None:
            clear = clear_of(clear)
        elif color is None and material is None and k.clear is not None:
            clear = Clear(ior=k.clear[0], tint=k.clear[1])
        deep = clear is not None and clear.after is None and not clear.thin
        size = _size(what, things) if finest is None or deep else 0.
        if deep:  # of a tap by what it runs into, or a basin of it would be as dark as if its stream were one
            into = [d for t in (touches if isinstance(touches, (list, tuple)) else [touches]) if (d := _side(t))] if all(isinstance(t, Tap) for t in things) else []
            clear = Clear(clear, after=.6 * max(size, min(into, default=0)))
        first, taps, fine = things[0], [t for t in things if isinstance(t, Tap)], _FINE
        if len(taps) == len(things):
            if whole or level is not None or litres is not None:
                _refuse(f"P.{what}: level=, litres= and whole= say how much of it there is as the scene begins, and all of this comes out of a tap. Name what holds the rest too: [basin, tap]")
            fine = 4  # across the stream
        if level == 0:  # the vessel alone, for what comes to it
            if not taps:
                _refuse(f"P.{what}(level=0): there is nothing of it, and no P.Tap that it comes out of")
            touched, things = (*touched, *(n for t in things if not isinstance(t, Tap) for n in _nodes(t))), taps
        each = tuple(bakes.Fill(tuple(_nodes(t)), bool(whole), float(litres or 0), 0. if whole or litres else float(.8 if level is None else level)) for t in things if not isinstance(t, Tap))

        node = _drawn_by_run(what, casts_shadows, key)
        cell = max(size / (fine * _DRAFT / _FINE if invocation.draft() else fine), _LEAST) if finest is None else float(finest)
        node.liquid = bakes.Liquid(cell=cell, fills=each, weight=k.weight, tension=k.tension, wets=k.wets, thick=k.thick if thick is None else float(thick), settle=float(settle), touches=tuple(touched), taps=tuple(t._vent for t in taps), draft=invocation.draft() and finest is None, heap=k.heap)
        if clear is None and material is None and roughness is ROUGHNESS:
            roughness = k.roughness
        surface_look(node, what, material=material, clear=clear, color=color, default=k.color if k.clear is None else WHITE, metalness=metalness, roughness=roughness, **over)
        node.closed = True
        if opacity is not None:
            node.opacity = opacity
        super().__init__(node)
        self._filled, self._stuff = first, [t for t in things if isinstance(t, Mobject)] if whole else []

    def _begins_in(self, sea, touches, around, size, finest, opacity, key) -> None:
        """As a part of a sea."""
        from palladion.water.splash import Part

        what = type(self).__name__
        things = list(touches) if isinstance(touches, (list, tuple)) else [] if touches is None else [touches]
        touched = _nodes(touches) or ()
        if not all(isinstance(t, Node) for t in touched) or not all(isinstance(t, Mobject) for t in things):
            _refuse(f"P.{what}(touches={touches!r}): solids and meshes of the scene, one or a list")
        if not things and around is None:
            _refuse(f"P.{what}(sea): touches= names what falls into it or lies in it, or around= the place that it is about")
        if around is not None and not isinstance(around, Mobject):
            around = tuple(around) if isinstance(around, (tuple, list, np.ndarray)) else (around,)
            if len(around) not in (2, 3):
                _refuse(f"P.{what}(around={around!r}): a place of the sea, (x, y), or a thing")
        size = () if size is None else tuple(size) if isinstance(size, (list, tuple)) else (size,)
        if len(size) > 3 or any(is_expr(v) or not (math.isfinite(v) and v > 0) for v in size):
            _refuse(f"P.{what}(size={size!r}): metres along x, along y and downwards, numbers above 0")
        for thing in things:
            if thing.__dict__.get("_rides") is None and all(f[0] is not thing for f in sea._story.felt):
                sea.feels(thing)
        node = _drawn_by_run(what, False, key)
        k = KINDS["water"]
        node.liquid = bakes.Liquid(cell=float(finest or 1.), fills=(), weight=k.weight, tension=k.tension, wets=k.wets, thick=k.thick, touches=tuple(touched), draft=invocation.draft() and finest is None)
        surface_look(node, what, material=None, color=None, default=WHITE)
        thin = _drawn_by_run(what, False, None)  # what of it is thin is seen through
        thin._of_liquid = True
        surface_look(thin, what, clear=_THIN, material=None, color=None, default=WHITE)
        thin.closed = True
        node.add(thin)
        if opacity is not None:
            node.opacity = opacity
        super().__init__(node)
        self.__dict__.update(_of_sea=sea, _part=Part(things, around, size, None if finest is None else float(finest), invocation.draft(), thin))
        self._filled, self._stuff = around if isinstance(around, Mobject) else things[0] if things else sea, []

    def get_critical_point(self, direction):
        """Of what it fills, the first of several, wherever that goes: nobody knows where the liquid itself will be."""
        return self._filled.get_critical_point(direction) if isinstance(self._filled, Mobject) else super().get_critical_point(direction)

    def length_over_dim(self, dim: int):
        return self._filled.length_over_dim(dim) if isinstance(self._filled, Mobject) else super().length_over_dim(dim)

    def _has_own_points(self) -> bool:
        return False  # it is where what it fills is

    def _points(self) -> np.ndarray:
        return np.zeros((0, 3))


class _Stuff:
    """What is liquid as a scene begins is said by a thing that a script needn't add: it is there, and not seen."""

    @staticmethod
    def begin(scene) -> None:
        def missing(thing):
            if id(thing) in there or thing.node is not None and thing.node.parent is not None:
                return []
            return [thing] if thing.node is not None else [m for member in thing._placed_members() for m in missing(member)]

        there = {id(m): m for m in everything([*scene._handles, *scene._timeline_handles()])}  # asked before the equations' pages are bound
        for liquid in [m for m in there.values() if isinstance(m, Liquid)]:
            for thing in [m for stuff in liquid._stuff for m in missing(stuff)]:  # of a group only what the script hasn't added
                for n in _nodes(thing):
                    n.visible = 0.
                there[id(thing)] = thing
                scene._handles.append(thing)

    @staticmethod
    def place(scene) -> None: ...

    settle = done = place


whole_scene.MAKERS.append(_Stuff)


def _drawn_by_run(what: str, casts_shadows: bool, key) -> Surface:
    """The surface of what a run will give, nothing until then."""
    node = Surface(mesh=(np.zeros(9), np.arange(3, dtype=np.uint32), np.zeros(0)), double_sided=True, casts_shadows=casts_shadows, key=key, type_name=what)
    node.shape = shapes.Shape(None, shapes.write_own([shapes.NOTHING], normals="smooth", crease=None, exact=False), 1, False, ())
    node.sample_time = X.time()
    return node


def _side(thing) -> float | None:
    """The side between the longest and the shortest, or None where that follows a value."""
    if not isinstance(thing, Mobject):
        return None
    sides = [fold(v) for v in (thing.width, thing.depth, thing.height)]
    return None if is_live(*sides) else sorted(map(float, sides))[1]


def _size(what: str, things) -> float:
    """That side of the first thing, or how wide a tap is where there is nothing else."""
    first = next((t for t in things if not isinstance(t, Tap)), things[0])
    if isinstance(first, Tap):
        return 2 * first._radius
    if (d := _side(first)) is not None:
        if d > 0:
            return d
        _refuse(f"P.{what}({first!r}): it has no size")
    _refuse(f"P.{what}({first!r}): how large that is follows a value, so say how small the smallest is that the liquid shows, finest=, in metres, and clear=P.Clear(\"water\", after=...)")
