"""Nodes of the composition and their properties (C1 FD4, FD5).

A node is one of the IR's node kinds (`Group`, `Path`, `Text`, ...). Authoring
vocabulary (`MathTex`, `Axes`, ...) is built on these by K9 and C3: it passes its
own `type_name`, which with the node's ordinal among unkeyed same-typed siblings is
the node's identity unless the author gives `key=` (FD5). Ids themselves are
computed at build, never in Python (FD3).

Animatable properties are attributes (`node.opacity = 0.5`); a value is a number or
tuple of numbers (a constant), or Exprs (a traced expression, on any property). A
Python callable is never stored: trace it into an Expr, or sample it at build time.
"""

from __future__ import annotations

import contextlib
import functools
import inspect
import itertools
import math
import operator
import re
import weakref
from collections.abc import Callable, Iterable, Mapping, Sequence
from contextvars import ContextVar
from dataclasses import dataclass, replace
from types import FunctionType, MappingProxyType
from typing import ClassVar

import numpy as np

from palladion.core import meshes
from palladion.core.pictures import Unread
from palladion.core.properties import UNSET
from palladion.core.timing import site_of
from palladion.expr import Expr, Op, SampledTable, call_site, lift, maximum, param, read, reads_in, time, trace
from palladion.ir import schema_fb as fb

P = fb.PropertyId

# The join of each `Scene.compiling()` running now, called with (parent, child) before
# `Node.add` links them: a transaction saves a child that enters a tree it holds.
_JOINS: list[Callable] = []

_ANY = 0  # how many stepped bake calls are active in any thread: a hint read before `_STEPPING`
_STEPPING: ContextVar = ContextVar("palladion_node_stepping", default=None)
"""The stepped bake's call in progress, set only by the bake, by a token, beside
`mobject.stepping.CALL` (C3's M1, section 4.1); None outside one. Inside it a node's properties are reached through
`Node.current`: a property read or write, and `Node.base`, reach the node behind the frame
and are refused by name (`call.reached(node, name, verb)`). Outside, each reads `_ANY` (the
bake's count of active calls, kept under a lock) first: zero is one global load; above zero, a
hint only, so an access in a thread outside the call still takes the full `_STEPPING` check."""


# Each node class's animatable properties by id. Properties are written in the class body, so a class's are fixed.
_PROP_NAMES: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()
_PROPS: dict[tuple[type, str], Prop] = {}  # `Node._prop`'s answers
_LINEAR = P.Rotation, P.Angle, P.Skew, P.Scale
_NUMBERS = frozenset((float, int))
_FLOAT = frozenset((float,))
_PLACED = P.Translation, *_LINEAR


class FromCurrent:
    """The value of the property's latest writer that ends at or before the clip
    starts, resolved at build (root I3)."""

    def __repr__(self) -> str:
        return "FROM_CURRENT"


FROM_CURRENT = FromCurrent()


def coerce(value, components: int, what: str):
    """A property value: a tuple of floats (a constant) or of Exprs (an expression)."""
    if isinstance(value, FromCurrent):
        return value
    if callable(value) and not isinstance(value, Expr):
        raise TypeError(f"{what}: a Python callable cannot be stored in a package; pass an Expr "
                        "(trace the function) or sample it at build time")
    if isinstance(value, (str, bytes)):
        raise TypeError(f"{what}: expected {components} number(s), got {type(value).__name__}")
    items = list(value) if isinstance(value, (tuple, list, np.ndarray)) else [value]
    if components == 3 and len(items) == 1 and what.endswith("scale"):
        items = items * 3
    if len(items) != components:
        raise ValueError(f"{what}: expected {components} component(s), got {len(items)}")
    if all(type(v) is float or (type(v) is int) for v in items):  # the common case, without Exprs
        return tuple([float(v) for v in items])
    exprs = [lift(v) for v in items]
    # Constant components stay numbers, so a component reads as what was written.
    return tuple(e.value if e.op == fb.ExprOp.Const else e for e in exprs)


class Prop:
    """An animatable property: a PropertyId, its component count, and the offset an
    additive clip starts from by default, which changes nothing (zero; the identity
    quaternion for rotation, whose offsets compose)."""

    def __init__(self, pid: int, components: int, neutral: tuple[float, ...] | None = None):
        self.pid, self.components = pid, components
        self.neutral = neutral if neutral is not None else (0.0,) * components

    def __set_name__(self, owner, name):
        self.name = name

    def __get__(self, node, owner=None):
        if node is None:
            return self
        if _ANY and (call := _STEPPING.get()) is not None:
            call.reached(node, self.name, "reads")
        if node._clips and any(c.prop is self for c in node._clips):
            return Tracked(node, self)
        # An unset property reads as the value the evaluator gives it (UNSET);
        # node._props keeps only what was authored, which is what is serialized.
        v = node._props.get(self.pid, UNSET[self.pid])
        if isinstance(v, FromCurrent):
            return v
        return v[0] if self.components == 1 else Components(v)

    def __set__(self, node, value):
        if _ANY and (call := _STEPPING.get()) is not None:
            call.reached(node, self.name, "writes")
        kind = type(value)  # the usual ones here, as `coerce` has them
        if kind is float and self.components == 1:
            node._props[self.pid] = (value,)
        elif isinstance(value, tuple) and len(value) == self.components and _NUMBERS.issuperset(map(type, value)):
            node._props[self.pid] = tuple([float(v) for v in value])
        else:
            node._props[self.pid] = coerce(value, self.components, f"{type(node).__name__}.{self.name}")

    def taken(self, value, what: str):
        """`value`, as an author writes it, as it is stored."""
        return coerce(value, self.components, what)

    def traced(self, fn: Callable) -> Callable:
        """`fn`, which gives an author's values, giving stored ones."""
        return fn


class _Later:
    """What a package can state (package.fbs) and nothing draws yet: refused by name, for a word that is taken and shows
    nothing misleads. Whoever draws it puts its Prop here instead."""

    def __set_name__(self, owner, name):
        self.name = name

    def __get__(self, node, owner=None):
        if node is None:
            return self
        raise AttributeError(self._says(node))

    def __set__(self, node, value):
        raise TypeError(self._says(node))

    def _says(self, node) -> str:
        return f"{type(node).__name__}.{self.name}: nothing draws this yet"


class LightColor(Prop):
    """A light's colour, stored linear. A colour as the rest of the SDK takes one (`P.BLUE`, "#58C4DD", a mix of
    two) is converted; three plain numbers are linear already, and may go beyond 1."""

    @staticmethod
    def _linear(value):
        from palladion.expr import where
        from palladion.theme.colors import Color, LiveColor, color, srgb_to_linear

        if (light := getattr(value, "light", None)) is not None:  # `P.color_of`: as it is, past white and what a screen has
            return light
        if isinstance(value, LiveColor):
            return tuple(where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4) if isinstance(c, Expr) else
                         srgb_to_linear((c,))[0] for c in value)
        return tuple(srgb_to_linear(color(value))) if isinstance(value, (str, Color)) else value

    def __set__(self, node, value):
        super().__set__(node, self._linear(value))

    def taken(self, value, what: str):
        return super().taken(self._linear(value), what)

    def traced(self, fn: Callable) -> Callable:
        return functools.wraps(fn)(lambda *a: self._linear(fn(*a)))


class SkySide(LightColor):
    """The horizon's or the ground's colour of a sky: the one stated, else the one `of` makes of the colour overhead,
    which it follows."""

    def __init__(self, pid: int, of: Callable):
        super().__init__(pid, 3)
        self.of = of

    def __get__(self, node, owner=None):
        if node is None or node.light_kind != fb.LightKind.Sky or self.pid in node._props or any(
                c.prop is self for c in node._clips):
            return super().__get__(node, owner)
        return Components(self.followed(node))

    def followed(self, node) -> tuple:
        over = node.color
        return coerce(tuple(self.of(over if isinstance(over, Components) else [node.read("color", k) for k in range(3)])),
                      3, f"Light.{self.name}")


class Components(tuple):
    """A multi-component property value. Components read freely; a concrete read
    of the whole (bool(), float(), int()) obeys root I1's escape rule when a
    component varies. Comparison stays tuple's."""

    def _guard(self, what: str) -> None:
        for c in self:
            if isinstance(c, Expr) and c.has_time:
                c._concrete(what)  # raises TIME_VARYING_READ

    def __bool__(self) -> bool:
        self._guard("bool()")
        return len(self) > 0

    def __float__(self) -> float:
        self._guard("float()")
        raise TypeError(f"float() of a {len(self)}-component value: read a component")

    def __int__(self) -> int:
        self._guard("int()")
        raise TypeError(f"int() of a {len(self)}-component value: read a component")


class Tracked:
    """A property with clips: its value varies with time, so reading it as a
    number raises TIME_VARYING_READ through the guard of root I1."""

    def __init__(self, node, prop):
        self.node, self.prop = node, prop

    def _raise(self, what):
        from palladion.ir.diagnostics import DiagnosticError
        file, line = call_site()
        raise DiagnosticError("TIME_VARYING_READ", f"{what} of {type(self.node).__name__}.{self.prop.name}, "
                              "which is animated.", file, line)

    def __float__(self): self._raise("float()")
    def __bool__(self): self._raise("bool()")
    def __int__(self): self._raise("int()")


SAID_PLACES = [False]  # whether this process has made a live read of a place in the scene (`mobject.inside`)


@dataclass(frozen=True, eq=False)
class ReadTarget:
    """What a Read leaf reads (C3 AD6; package.fbs Read): `node` by identity, a
    channel ("property", "world", "anchor_box", "points_box", "seen"), the property id for
    the property channel, a component, whether it is captured at the start of
    the clip whose expression holds it, and the node whose coordinates a world or box
    read answers in (Read.frame: `node` or an ancestor, by identity; None, the world). `drawing`: a box over the outline
    that this value of the node's Choice shows, whatever it holds, and of the node alone (Read.drawing)."""

    node: object
    channel: str
    property: int
    component: int
    captured: bool
    frame: object = None
    drawing: int | None = None

    def _key(self) -> tuple:
        return (id(self.node), self.channel, self.property, self.component, self.captured,
                None if self.frame is None else id(self.frame), self.drawing)

    def __eq__(self, other) -> bool:
        return (isinstance(other, ReadTarget) and other.node is self.node and other.frame is self.frame
                and other._key() == self._key())

    def __hash__(self) -> int:
        return hash(self._key())

    def __repr__(self) -> str:
        what = self.channel if self.channel != "property" else f"property {self.property}"
        return (f"{type(self.node).__name__}.{what}[{self.component}]" + (" captured" if self.captured else "")
                + ("" if self.frame is None else f" in {type(self.frame).__name__}"))


READ_CHANNELS = {"property": fb.ReadChannel.Property, "world": fb.ReadChannel.World,
                 "anchor_box": fb.ReadChannel.AnchorBox, "points_box": fb.ReadChannel.PointsBox,
                 "seen": fb.ReadChannel.Seen, "place_in": fb.ReadChannel.PlaceIn,
                 "rig_number": fb.ReadChannel.RigNumber}


STANDS = {"world": fb.Stands.World, "flat": fb.Stands.Flat, "fixed": fb.Stands.Fixed}
PLANES = {"upright": fb.LayerPlane.Upright, "as_seen": fb.LayerPlane.AsSeen, "in_plan": fb.LayerPlane.InPlan}


@dataclass(frozen=True)
class WorldLayer:
    """One way a layer stands before the camera (package.fbs WorldLayer), laid out at `moment`, a point of the timing. It
    holds while its node's `world_choice` is its place in `Node.world`, counted from 1."""

    moment: object  # timing.TimePoint
    stands: str = "world"
    as_seen: bool = False
    blurred: bool = True
    anchor: tuple[float, float] = (0.0, 0.0)
    plane: str = "upright"  # a card that faces the camera; or a plane, with the drawing "as_seen" or "in_plan"
    on: Node | None = None  # the node of its ground, another layer in the world
    lies: bool = False  # on its ground's plane; else it stands on it

    def __post_init__(self):
        if self.stands not in STANDS:
            raise ValueError(f"a layer stands in the {', '.join(STANDS)}: not {self.stands!r}")
        if self.plane not in PLANES:
            raise ValueError(f"a layer in the world is {', '.join(PLANES)}: not {self.plane!r}")
        if self.lies and self.on is None:
            raise ValueError("a layer that lies on a ground (lies=True) names it: on=...")


def _takes_one_more(fn: Callable, n: int) -> bool:
    """Whether `fn` is called with n + 1 positional arguments rather than n: only
    when n do not bind its signature and n + 1 do. A function that n bind (a default
    argument after them, *args) keeps the n it was given before."""
    if type(fn) is FunctionType and not fn.__dict__:  # a scene's clips by the hundred: what inspect would read
        code = fn.__code__
        least, most = code.co_argcount - len(fn.__defaults__ or ()), code.co_argcount
        if code.co_flags & inspect.CO_VARARGS:
            most = math.inf
        if code.co_kwonlyargcount > len(fn.__kwdefaults__ or ()):
            return False
        return not least <= n <= most and least <= n + 1 <= most
    try:
        sig = inspect.signature(fn)
    except (TypeError, ValueError):
        return False

    def binds(k: int) -> bool:
        try:
            sig.bind(*range(k))
            return True
        except TypeError:
            return False

    return not binds(n) and binds(n + 1)


@dataclass(frozen=True)
class StepState:
    """What a step function reads (C3 AD13; `Node.step`): `value` the property at the
    previous frame, always indexable (`Components`, one component included: `s.value[0]`),
    `dt` the frame period in seconds,
    `elapsed` the seconds since the clip's start at the frame being stepped, and
    `progress` the clip's linear progress there. Expressions, traced."""

    value: object
    dt: Expr
    elapsed: Expr
    progress: Expr


class Updater:
    """Whose step clips write in one place of a frame's order (C3 AD13). Updaters stand in the
    order they were made; with `key` (a number or a tuple of numbers), by key instead, for an
    order that is not the order of writing. A scene's updaters are all keyed or none, and two
    with one key are refused when the scene is written. Step clips that name one updater are
    its writes, which tie: each reads the others at the previous frame (the mutual update).
    `Node.step(..., updater=None)` makes a new one."""

    _made = itertools.count()

    def __init__(self, key=None):
        if key is not None:
            parts = key if isinstance(key, tuple) else (key,)
            if not parts or not all(isinstance(k, (int, float, np.integer, np.floating)) and not isinstance(k, bool)
                                    and math.isfinite(k) for k in parts):
                raise TypeError(f"Updater(key=...) is a finite number or a tuple of them, not {key!r}")
            key = tuple(float(k) for k in parts)
        self.key = key
        self.seq = next(Updater._made)

    def __repr__(self) -> str:
        return f"Updater(key={self.key!r})" if self.key is not None else f"Updater(#{self.seq})"


@dataclass(eq=False)
class Clip:
    prop: Prop
    interval: object  # timing.Interval
    kind: str  # "tween" | "expr" | "spring" | "progress" | "warp" | "step"
    start: object = None
    end: object = None
    rate: Expr | None = None
    expr: tuple = ()
    spring: tuple = ()
    smooth_handles: bool = False  # warp
    additive: bool = False
    release: bool = False  # absent from its end: the property returns to what it would be without it
    site: tuple = ("<unknown>", 0)
    updater: object = None  # step: its Updater, which orders it among a frame's step clips
    hold: bool = False  # step: each sample is the value for its whole frame


_DEFER = [False]  # whether a clip's functions wait to be traced (`deferring`)


@contextlib.contextmanager
def deferring():
    """Inside it, a clip written by `tween`, `progress` or `warp` keeps its function and traces
    it when its `expr` or `rate` is first read (`DeferredClip`): for a compile that writes one
    frame, which needs few of the clips it decides over (`timeline/oneframe.py`)."""
    before, _DEFER[0] = _DEFER[0], True
    try:
        yield
    finally:
        _DEFER[0] = before


def one_frame() -> bool:
    """Whether the compile under way is one frame's (`deferring`), which leaves what only refuses to the whole one."""
    return _DEFER[0]


class DeferredClip(Clip):
    """A clip whose `expr` (`rate`, for a tween) is traced at its first read. `made(first)`
    traces it, with `first` in the progress's place when given."""

    def __init__(self, *args, made: Callable | None = None, **kw):
        self._made, self._own = made, {}
        super().__init__(*args, **kw)  # sets `rate` and `expr` to what is empty, which leaves `made`

    def _read(self, field: str, empty):
        if field not in self._own:
            self._own[field] = empty if self._made is None else self._made()
        return self._own[field]

    def _write(self, field: str, value, empty) -> None:
        if value is not empty and value != empty:
            self._own[field], self._made = value, None  # what a pass wrote is no longer the function's

    expr = property(lambda s: s._read("expr", ()) if s.kind != "tween" else (), lambda s, v: s._write("expr", v, ()))
    rate = property(lambda s: s._read("rate", None) if s.kind == "tween" else None,
                    lambda s, v: s._write("rate", v, None))

    def ended(self) -> Clip:
        """The clip as it holds after its end: its function at progress 1, with nothing left
        of the time it took. Itself where only the whole is known, or the function takes no
        plain number."""
        if self._made is None:
            return self
        try:
            end = self._made(1.0)
        except TypeError:
            return self
        if self.kind == "tween":
            fields = {"rate": None if end.op == Op.Const and end.value == 1.0 else end}
        else:
            fields = {"expr": end}
        return Clip(self.prop, self.interval, self.kind, self.start, self.end, smooth_handles=self.smooth_handles,
                    additive=self.additive, release=self.release, site=self.site, **fields)


class OwnTime:
    """`Node.shown_frame` or `Node.own_time`: one expression of the time around the node, or None. It is kept among the
    node's own attributes by its name, so that what passes over the expressions a node holds meets it there."""

    def __init__(self, of: Callable, what: str):
        self.of, self.what = of, what  # what a function is given, and what that is

    def __set_name__(self, owner, name):
        self.name = name

    def __get__(self, node, owner=None):
        return self if node is None else vars(node).get(self.name)

    def __set__(self, node, value):
        what = f"{node.type_name}.{self.name}"
        if value is None:
            vars(node).pop(self.name, None)
            return
        if callable(value) and not isinstance(value, Expr):
            value = value(self.of())
        if isinstance(value, bool) or not isinstance(value, (int, float, np.integer, np.floating, Expr)):
            raise TypeError(f"{what} is a number, an expression, or a function of {self.what} that gives one, not "
                            f"{type(value).__name__}")
        e = lift(value)
        if e.type != fb.ExprType.F64:
            raise TypeError(f"{what} is a number, not a condition: `where(condition, 1, 0)` makes one of it")
        if e.op == Op.Const and not math.isfinite(e.value):
            raise ValueError(f"{what} is a finite number, not {e.value}")
        for r in reads_in([e]):
            if r.captured:
                raise ValueError(f"{what} reads {r!r}, which is taken once, at the start of a clip: this is worked out at "
                                 "every frame and no clip holds it. Read it as it is, without `captured=True`")
        vars(node)[self.name] = e


_SHARED = frozenset((float, int, str, bool, type(None), Expr))


def _copied_value(v):
    """`v` with its containers and arrays new, nested ones included, and its captured outlines; anything else
    (an Expr, a number, a frozen style, a node it names) shared."""
    if type(v) in _SHARED:
        return v
    if isinstance(v, np.ndarray):
        return v.copy() if v.flags.writeable else v  # one nobody writes (a picture's pixels) is shared
    if isinstance(v, list):
        return [_copied_value(x) for x in v]
    if isinstance(v, dict):
        return {k: _copied_value(x) for k, x in v.items()}
    if isinstance(v, set):
        return set(v)
    if isinstance(v, tuple) and type(v) is tuple:
        return tuple([_copied_value(x) for x in v])
    return replace(v) if isinstance(v, Captured) else v


class Node:
    """A composition node. Subclasses set `KIND`; `type_name` defaults to the class name."""

    KIND = fb.NodeKind.Group
    EMBEDDINGS = {"inherit": 0, "screen": 1, "planar_in_world": 2, "curve_3d": 3}
    DOMAINS = {"inherit": 0, "display": 1, "scene": 2}

    translation = Prop(P.Translation, 3)
    rotation = Prop(P.Rotation, 4, (0.0, 0.0, 0.0, 1.0))
    angle = Prop(P.Angle, 1)
    # xy, xz, yz of the upper triangular map between the size and the turn (package.fbs Skew): the transform is
    # T * R * Rz(angle) * K * S, and with the six numbers of size and skew, every map that flattens nothing.
    skew = Prop(P.Skew, 3)
    scale = Prop(P.Scale, 3)
    opacity = Prop(P.Opacity, 1)
    visible = Prop(P.Visible, 1)
    z_index = Prop(P.ZIndex, 1)  # 2D paint order among siblings; ties go by paint_rank, then node order
    # Paint order among siblings of equal z_index, ties in node order: written by the timeline's
    # presence pass (Manim's place in the scene list), not an authoring name.
    paint_rank = Prop(P.PaintRank, 1)
    paint_order = Prop(P.Order, 1)  # beside a node (a value `beside` gives), or 0, its own place among its siblings
    stroke_scale = Prop(P.StrokeScale, 1)
    layer_opacity = Prop(P.LayerOpacity, 1)  # of the picture the node and its subtree make, as one
    # How the node stands before the camera with all it holds: one of `world`, by its place there from 1; 0, plain flat.
    world_choice = Prop(P.WorldChoice, 1)
    distance = Prop(P.Distance, 1)  # from the camera, while it stands in the world
    # How its plane is turned about the anchor, a quaternion in the axes of its layout's camera: right, up, back.
    plane_turn = Prop(P.PlaneTurn, 4, (0.0, 0.0, 0.0, 1.0))
    brightness = Prop(P.Brightness, 1)  # multiplies the light of the node and its subtree
    world: tuple[WorldLayer, ...] = ()
    in_space = False  # draws nothing and has a place in the world (a lamp): it moves and turns as a solid does

    # How that picture meets what lies below it, what the node is to its parent, whether what it draws blends
    # among itself alone, and what of its mask counts (package.fbs Node). A node that states none writes none.
    blend = fb.BlendMode.Normal
    group_part = fb.Part.Content
    isolate = False
    mask_kind = fb.MaskKind.Alpha
    # The attributes that name other nodes by a PaintUse or by themselves; a copy names the copies of those it copied.
    NAMES: tuple[str, ...] = ()
    # Whether it holds expressions of its own that read nodes: it has `copied(made)`, which a copy is told what was copied by.
    READS = False
    # Whether what brings its owner on leaves it off until something brings it on by itself (what an imported picture
    # hides). Its `visible` is 0 till then: the timeline's presence reads that as presence and not as the author's mask.
    waits = False
    # Of a picture of another object laid beside it (`mobject/effects.py`): "shadow", "glow" or "blur".
    casts: str | None = None
    smears = 0  # of what is drawn as an open shutter sees it, and nothing else with it: how many degrees that is open (`mobject.own_time`)
    settled = False  # whether a layout itself says where it goes when all of the layout is moved (`LabelColumn`)
    # What is stated of where its numbers or its picture are from, each with a column of a Table (`palladion/claims.py`).
    claims: tuple = ()

    def __init__(self, *children: Node, key: str | None = None, type_name: str | None = None,
                 label: str = "", embedding: str = "inherit", domain: str = "inherit"):
        if key is not None and (not isinstance(key, str) or not key):
            raise ValueError("key= is a non-empty string")
        self.key = key
        self.type_name = type_name or type(self).__name__
        self.label = label
        self.embedding = self.EMBEDDINGS[embedding]
        self.domain = self.DOMAINS[domain]
        self.site = call_site()
        self.parent: Node | None = None
        self.children: list[Node] = []
        self._props: dict[int, object] = {}
        self._clips: list[Clip] = []
        self.add(*children)

    @property
    def __deepcopy__(self):
        """An owner's node is part of its handle copy, even if reached first. Bare
        nodes keep Python's default graph copy (including parents, keys and clips).
        Node.copy() itself always copies the detached subtree below."""
        owner = getattr(self, "_palladion_owner", None)
        if owner is None or owner.node is not self:
            return None
        from copy import deepcopy

        return lambda memo: deepcopy(owner, memo).node

    def copy(self, *, keep_clip: Callable[[Clip], bool] | None = None) -> Node:
        """A new, detached node of the same class (Manim's `mob.copy()`): every authored
        property base and what the node owns (path verbs and points, a typeset request, a
        mesh) copied, containers and arrays new and Exprs shared; its children copied the
        same way, in order. A copy is a new entity: it has no key (every node of it has
        `key=None`), no parent and by default no clips. Its site is where `copy()` was called.
        For a capture in the same scene, `keep_clip` selects clips to copy throughout
        the subtree. They keep their intervals and reads but have new clip records.
        Nodes it only names (a change of shape's ends) are shared, not copied, and a
        base that reads another node still reads that node; but a node drawn beside one that
        is copied with it (`beside`) is drawn beside that copy.

        Identity (FD5): with no key, each node of the copy takes its `NodeId` where it is
        attached, from its parent's id, its `type_name` (kept from the original) and its
        ordinal among unkeyed siblings of that type, like any unkeyed node; key it (or
        its subtree's roots) when it must keep its identity across edits. A copy
        registers nothing with a scene: it enters a package only once added, so a
        `compiling()` block that raises detaches it with whatever else the block attached,
        and a scene that copies nothing emits what it did before."""
        site = call_site()
        stack, out = [(self, None)], None
        made, naming, readers, simulated = {}, [], [], []
        while stack:  # iterative: a deep tree copies without a frame per level
            n, parent = stack.pop()
            c = object.__new__(type(n))
            for k, v in vars(n).items():
                if k not in ("parent", "children", "_clips", "_tracked", "loose"):  # its reads (`ValueTracker`) are of this one, and it alone is loose
                    setattr(c, k, _copied_value(v))
            c.key, c.site, c.parent, c.children, c._clips = None, site, parent, [], []
            if keep_clip is not None:
                c._clips = [replace(clip) for clip in n._clips if keep_clip(clip)]
            if parent is None:
                out = c
            else:
                parent.children.append(c)
            made[id(n)] = c
            if c.NAMES or c.order_by or c.cut_by or isinstance(c, WideLight) or any(entry.on is not None for entry in c.world):
                naming.append(c)
            if c.READS:
                readers.append(c)
            simulated += [(c, name) for name in ("cloth", "smoke", "liquid", "piece") if vars(c).get(name) is not None]
            stack.extend((ch, c) for ch in reversed(n.children))
        for c in naming:
            for name in c.NAMES:
                named = getattr(c, name)
                if isinstance(named, PaintUse):
                    if (new := made.get(id(named.node))) is not None:
                        setattr(c, name, replace(named, node=new))
                elif isinstance(named, tuple):  # a surface's images, or the things a lamp lights
                    setattr(c, name, tuple(made.get(id(m), m) if isinstance(m, Node) else
                                           replace(m, paint=replace(m.paint, node=made.get(id(m.paint.node), m.paint.node)))
                                           for m in named))
                elif named is not None and (new := made.get(id(named))) is not None:
                    setattr(c, name, new)
            if isinstance(c, FormPaint):
                c.casters = tuple(replace(by, node=made.get(id(by.node), by.node), form=made.get(id(by.form), by.form), picture=made.get(id(by.picture), by.picture),
                                                  lamp=made.get(id(by.lamp), by.lamp), stands=made.get(id(by.stands), by.stands),
                                                  softer=tuple(made.get(id(p), p) for p in by.softer)) for by in c.casters)
            if isinstance(c, WideLight):
                its = lambda them: tuple(made.get(id(m), m) for m in them)  # noqa: E731
                c.gives = tuple(replace(by, nodes=its(by.nodes), within=its(by.within), stands=made.get(id(by.stands), by.stands)) for by in c.gives)
                c.stoppers = tuple(replace(by, nodes=its(by.nodes), stands=made.get(id(by.stands), by.stands)) for by in c.stoppers)
            if c.order_by:  # beside the copy of a node copied with it
                c.order_by = tuple((made.get(id(o), o), behind) for o, behind in c.order_by)
            if c.cut_by:  # by the copy of a cutter copied with it
                c.cut_by = tuple(made.get(id(o), o) for o in c.cut_by)
            if any(id(entry.on) in made for entry in c.world):  # on the copy of its ground
                c.world = tuple(replace(entry, on=made.get(id(entry.on), entry.on)) for entry in c.world)
        for c in readers:
            c.copied(made)
        for c, name in simulated:
            from .bakes import among
            setattr(c, name, among(vars(c)[name], made))
        return out

    def written(self, stated: dict) -> dict:
        """What a package holds of the properties that are `stated` of it."""
        return stated

    def named(self) -> list[Node]:
        """The nodes this one names in `NAMES`."""
        held = [getattr(self, name) for name in self.NAMES]
        uses = [u for h in held for u in ([m if isinstance(m, Node) else m.paint for m in h] if isinstance(h, tuple) else [h])]
        return [h.node if isinstance(h, PaintUse) else h for h in uses if h is not None]

    def add(self, *children: Node) -> Node:
        """Appends children (in paint order); returns self. While a scene's `compiling()`
        runs, a child about to enter a tree its transaction holds joins the transaction first
        (`_JOINS`), as it is before the link."""
        for c in children:
            if not isinstance(c, Node):
                raise TypeError(f"{type(c).__name__} is not a Node")
            if c.parent is not None:
                raise ValueError(f"{c.type_name} already has a parent")
            a = self
            while a is not None:  # a node cannot contain its own ancestor
                if a is c:
                    raise ValueError(f"adding {c.type_name} under {self.type_name} would make a cycle")
                a = a.parent
            if _JOINS:  # one check outside a transaction
                for join in tuple(_JOINS):  # another thread's transaction may end meanwhile
                    join(self, c)
            c.parent = self
            self.children.append(c)
        return self

    # -- in the paint order beside another node (package.fbs Node.order_by) ------------
    # The nodes this one can be drawn beside, each with whether behind it: entry k - 1 is what a
    # value k of `paint_order` picks. Empty (the class's) for one that has only its own place.
    order_by: tuple[tuple[Node, bool], ...] = ()
    # The Cutters that take part of it and of all below it away (package.fbs Node.cut_by).
    cut_by: tuple[Node, ...] = ()

    def beside(self, node: Node, *, behind: bool = False) -> int:
        """The value of `paint_order` that places the node beside `node`: drawn, with all it holds,
        directly after the whole of `node`, or with `behind` directly before it, wherever that is
        drawn then and whatever either's `z_index`. It keeps its own parents' transform and
        opacity, and is hidden where a parent of `node` is; several beside one node on one side
        are drawn by their own `z_index`. As the base value it holds from the first frame; an
        instant tween changes it at a time, and to 0 puts it back in its own place.

        It is then in every picture `node`'s place is in: faded, clipped, masked and blurred with it, and shown by what
        paints with one. Of the groups it leaves it keeps the fade (`layer_opacity`)::

            sword.paint_order = sword.beside(hand)
            sword.tween("paint_order", to=sword.beside(hand, behind=True), during=instant)

        What it may not stand beside (itself, a node it holds or that holds it, one that is
        ordered by it in turn, 3D content, a clip, a mask) the build refuses by name (`ORDER_INVALID`), and a
        group it would leave that has a clip, a mask or a blend mode, or that only pictures show."""
        if not isinstance(node, Node):
            raise TypeError(f"a node is drawn beside a Node, not {type(node).__name__}")
        entry = node, bool(behind)
        for k, (o, side) in enumerate(self.order_by, 1):
            if o is node and side is entry[1]:
                return k
        self.order_by = (*self.order_by, entry)
        return len(self.order_by)

    # -- time of its own (package.fbs Node.shown_frame, Node.own_time) ----------------------
    # The frame at whose moment the node and all it holds are worked out, of the number of the frame: a drawing on twos is
    # `n.shown_frame = lambda k: 2 * floor(k / 2)`. It holds still through a shutter, and the camera moves past it.
    shown_frame = OwnTime(param, "the number of the frame")
    # The seconds at which they are, of the time around the node: `n.own_time = lambda t: t - .4` is .4 s late.
    # It shows then what it would show at that time: its own place, turn, size, paint and presence too, its clips, and what
    # it reads. What reads it from outside gets what is drawn. With both, the frame is taken first. In one another, the
    # innermost `shown_frame` counts, and the `own_time`s go one through the other. A time that depends on itself the
    # build refuses (`EXPR_READ_CYCLE`), and one that is no number (`OWN_TIME_INVALID`).
    own_time = OwnTime(time, "the time in seconds")

    # Whether the node and all it holds are worked out once for each frame of the film, at the frame's opening, whatever
    # time is around them (package.fbs): one thing in a frame of a film with motion blur. A frame's still is the same with
    # it, so nothing that is worked out here for a frame asks for it. It is for trackers, and for groups that hold nothing
    # but trackers: the build refuses it anywhere else (`PACKAGE_INVALID`).
    at_opening = False

    def keeps_time(self) -> bool:
        """Whether it has time of its own."""
        own = vars(self)
        return "own_time" in own or "shown_frame" in own

    # -- as an item of a layout container (C3 V8) ------------------------------------
    # What the node states as an item of its parent flex or grid container (package.fbs
    # LayoutItem): member name -> value, as `layout_members` coerces them. None (the class's)
    # when it states nothing, so a node that never states any writes none.
    layout_item: dict | None = None

    def set_layout_item(self, **members) -> Node:
        """Sets members of what the node states as an item of its parent container
        (package.fbs LayoutItem; read only when the parent is a flex or grid container):
        `in_flow`, `order`, `grow`, `shrink`, `basis`, `align_self`, `justify_self`, `area`,
        `column`, `row`, `column_span`, `row_span`, `width`, `height`, as `layout_members`
        takes them. None makes a member absent again (`basis`, `area`, `width`, `height`);
        the others keep their last value. Returns self."""
        item = dict(self.layout_item or {})
        for name, v in layout_members("LayoutItem", members, self).items():
            if v is None:
                item.pop(name, None)
            else:
                item[name] = v
        self.layout_item = item or None
        return self

    # -- placed by avoidance (C3 V8, package.fbs Avoid) -------------------------------
    # Where the build may place the node and what it keeps clear of; None (the class's) when
    # it states none, so a node that never avoids writes none.
    avoid: Avoid | None = None

    def set_avoid(self, candidates, obstacles=(), *, clearance=None) -> Node:
        """States where the build places the node by avoidance (package.fbs Avoid): at frame
        0 and at each re-choice pose (`Scene.rechoice`), the first of `candidates`, layout
        origins `(x, y)` in its parent's coordinates in order of preference, that the build
        proves keeps `clearance` (frame units, finite and positive) from every node of
        `obstacles` over the time that choice determines. `set_avoid(None)` states none again.
        A flex or grid container cannot avoid; an item of one avoids only out of its flow
        (`in_flow=False`, set by no pose), and no obstacle may hold the node or be held by it,
        which the engine refuses when it validates the package. Returns self."""
        if candidates is None:
            self.avoid = None
            AVOIDS[0] += 1
            return self
        if isinstance(self, _Container):
            raise TypeError(f"a Flex or a Grid cannot avoid: its size is solved by the layout, and avoidance "
                            f"places a node of one extent ({self.type_name})")
        cands = []
        for c in candidates:
            if not isinstance(c, (tuple, list)) or len(c) != 2:
                raise ValueError(f"an avoidance candidate is an (x, y) pair, not {c!r}")
            xy = []
            for v in c:
                if isinstance(v, bool) or not isinstance(v, (int, float, np.integer, np.floating)):
                    raise TypeError(f"an avoidance candidate's coordinate is a number, not {type(v).__name__}")
                if not math.isfinite(v):
                    raise ValueError(f"an avoidance candidate's coordinate is finite, not {v}")
                xy.append(float(v))
            cands.append(tuple(xy))
        if not cands:
            raise ValueError("avoidance takes at least one candidate")
        obs = tuple(obstacles)
        for o in obs:
            if not isinstance(o, Node):
                raise TypeError(f"an obstacle is a Node, not {type(o).__name__}")
            if o is self:
                raise ValueError(f"{self.type_name} names the node itself as an obstacle")
        if isinstance(clearance, bool) or not isinstance(clearance, (int, float, np.integer, np.floating)):
            raise TypeError(f"avoidance's clearance is a number, not {type(clearance).__name__}")
        if not (math.isfinite(clearance) and clearance > 0):
            raise ValueError(f"avoidance's clearance is finite and positive, not {clearance}")
        self.avoid = Avoid(tuple(cands), obs, float(clearance))
        AVOIDS[0] += 1
        return self

    def _prop(self, name: str) -> Prop:
        cls = type(self)
        try:
            return _PROPS[cls, name]
        except KeyError:
            p = getattr(cls, name, None)
        if not isinstance(p, Prop):
            raise AttributeError(f"{cls.__name__} has no animatable property {name!r}")
        _PROPS[cls, name] = p
        return p

    def _as_stored(self, p: Prop, value):
        """`value` as the property `p` stores it (`Prop.taken`); nearly every end of a tween is stored as it comes."""
        if type(value) is float and p.components == 1:
            return (value,)
        if value is FROM_CURRENT or type(value) is tuple and len(value) == p.components and _FLOAT.issuperset(map(type, value)):
            return value
        return p.taken(value, f"{type(self).__name__}.{p.name}")

    def tween(self, prop: str, *, to, during, start=None, rate: Callable | None = None,
              additive: bool = False, release: bool = False, site=None) -> Clip:
        """Tweens `prop` from `start` to `to` over the solved span of `during`. An
        absolute tween starts by default from the current value (`FROM_CURRENT`: the
        end value of the latest clip before it, resolved at build); an additive one
        tweens an offset, from the neutral offset by default (zero; the identity for
        rotation, whose additive offsets compose onto the value beneath). `rate` maps
        progress in [0, 1] to progress, and is traced (a Python function of one Expr),
        never stored.

        `release=True`, on this method and every clip method: the clip holds nothing.
        From its end the property is what it would be without it (an earlier clip's
        hold or the base value, an expression among them; on the additive layer,
        nothing added), and no later clip starts from it. Manim's suspended updaters
        are an absolute clip with `release`: the expression resumes at its end. A
        released clip that solves to zero length is refused at build."""
        p = self._prop(prop)
        if start is None:
            start = p.neutral if additive else FROM_CURRENT
        elif additive and isinstance(start, FromCurrent):
            raise ValueError(f"{type(self).__name__}.{prop}: an additive tween starts from an offset, not FROM_CURRENT")
        ends = self._as_stored(p, start), self._as_stored(p, to)
        kw = {"additive": additive, "release": bool(release), "site": site_of(site)}
        if _DEFER[0] and rate is not None:
            clip = DeferredClip(p, during, "tween", *ends, made=lambda first=None: trace(rate, first=first)[0], **kw)
        else:
            clip = Clip(p, during, "tween", *ends, rate=None if rate is None else trace(rate)[0], **kw)
        self._clips.append(clip)
        return clip

    def follow(self, prop: str, fn: Callable, *, during, additive: bool = False, release: bool = False,
               site=None) -> Clip:
        """Drives `prop` over `during` by `fn(t)`, t being clip-local seconds, traced."""
        p = self._prop(prop)
        out = trace(p.traced(fn))
        if len(out) != p.components:
            raise ValueError(f"{prop}: expected {p.components} component(s), got {len(out)}")
        clip = Clip(p, during, "expr", expr=out, additive=additive, release=bool(release), site=site_of(site))
        self._clips.append(clip)
        return clip

    def base(self, prop: str):
        """The value authored for `prop` (a constant, an Expr, FROM_CURRENT), or its unset
        value when none was: never evaluated, whatever clips animate it. Inside a stepped
        bake's call (`_STEPPING`), refused by name: the frame's value is `current`'s."""
        if _ANY and (call := _STEPPING.get()) is not None:
            call.reached(self, prop, "reads the base of")
        p = _PROPS.get((type(self), prop)) or self._prop(prop)
        v = self._props.get(p.pid)
        if v is None:
            v = UNSET[p.pid]
        if isinstance(v, FromCurrent):
            return v
        return v[0] if p.components == 1 else Components(v)

    def current(self, prop: str):
        """`prop` as the object has it now: inside a stepped bake's call (`_STEPPING`), the
        frame's value as the call serves it, the call's own edits aside; outside one, `base`.
        Read only by the SDK's state primitives and the lowering's checks (C3's M1 section
        4.1)."""
        call = _STEPPING.get() if _ANY else None
        if call is None:
            return self.base(prop)
        return call.current(self, prop)

    def is_unplaced(self) -> bool:
        """Whether the node states no translation, rotation, angle, skew or scale, outside a stepped bake's call (whose
        frame's values `current` gives): its transform is the identity."""
        return self._props.keys().isdisjoint(_PLACED) and not (_ANY and _STEPPING.get() is not None)

    def is_unturned(self) -> bool:
        """Whether `current` gives the identity for the rotation, the angle, the skew and the scale."""
        if _ANY and _STEPPING.get() is not None:
            return all(not isinstance(a, Expr) and a == b
                       for a, b in zip((*self.current("rotation"), self.current("angle"), *self.current("skew"),
                                        *self.current("scale")),
                                       itertools.chain(*(UNSET[pid] for pid in _LINEAR)), strict=True))
        held = self._props
        for pid in _LINEAR:
            v = held.get(pid)
            if v is not None and (isinstance(v, FromCurrent) or any([isinstance(c, Expr) for c in v]) or v != UNSET[pid]):
                return False
        return True

    # -- what was authored, as stored (for the SDK: C3 reads the core through these) ----
    def stored(self, prop: str):
        """The object the node stores for `prop`, beneath any clips, or None when the node
        does not state it: the same object until the next write, which replaces it, so a
        later write of equal numbers is told apart from it by identity. `base` gives the
        value as a new object, and the unset value where this gives None."""
        return self._props.get((_PROPS.get((type(self), prop)) or self._prop(prop)).pid)

    def stored_place(self) -> list:
        """`stored` of each property that says where the node stands and how it is turned and sized."""
        return [self._props.get(pid) for pid in _PLACED]

    def stated_properties(self) -> dict[str, object]:
        """The properties the node states (authored on it), by name, each as `stored` gives it: a new
        dict, which `replace_stated_properties` takes back. Unset properties are absent."""
        names = self.property_names()
        return {names[pid]: v for pid, v in self._props.items()}

    def replace_stated_properties(self, values: Mapping[str, object]) -> None:
        """Makes `values` (as `stated_properties` gave them, of this node or of another node
        with the same properties) exactly the node's authored properties: a property not
        named becomes unset, and each object is stored as given, so its identity is kept.
        Every name is checked before anything changes."""
        props = {self._prop(name).pid: v for name, v in values.items()}
        self._props.clear()
        self._props.update(props)

    def clips(self, prop: str | None = None) -> tuple[Clip, ...]:
        """The clips written on the node, in the order they were written; with `prop`,
        those of that property only. A tuple: writing a clip is `tween`'s and the others'."""
        if prop is None:
            return tuple(self._clips)
        p = self._prop(prop)
        return tuple(c for c in self._clips if c.prop is p)

    def give(self, other: Node, names) -> None:
        """Moves what the node holds of the properties `names`, their base and their clips, to `other`."""
        for name in names:
            prop = self._prop(name)
            if prop.pid in self._props:
                other._props[prop.pid] = self._props.pop(prop.pid)
            other._clips += self.clips(name)
            self._clips = [c for c in self._clips if c.prop is not prop]

    def drop_clip(self, clip: Clip) -> None:
        """Takes off `clip`, one of the node's own."""
        self._clips = [c for c in self._clips if c is not clip]

    def put_clip_for(self, clip: Clip) -> None:
        """Puts the clip that was written last where `clip`, one of the node's own, was, and takes that off."""
        self._clips = [self._clips[-1] if c is clip else c for c in self._clips[:-1]]

    @classmethod
    def property_names(cls) -> Mapping[int, str]:
        """Property ids to their spelling on this node, including inherited properties."""
        names = _PROP_NAMES.get(cls)
        if names is None:
            names = _PROP_NAMES[cls] = MappingProxyType(
                {v.pid: name for klass in reversed(cls.__mro__) for name, v in vars(klass).items() if isinstance(v, Prop)})
        return names

    def authored_exprs(self) -> list[tuple[str, list[Expr]]]:
        """Each property the node states with an expression in it, by name in alphabetical order,
        with its expressions: what `base` gives of them, without a look at the properties that
        hold numbers or nothing. Refused inside a stepped bake's call, as `base` is."""
        names = self.property_names()
        if _ANY and (call := _STEPPING.get()) is not None and names:
            call.reached(self, min(names.values()), "reads the base of")
        out = []
        for pid, v in self._props.items():
            if type(v) is tuple and (es := [x for x in v if isinstance(x, Expr)]):
                out.append((names[pid], es))
        out.sort(key=operator.itemgetter(0))
        return out

    # -- reads (C3 AD6) ----------------------------------------------------------
    def read(self, prop: str, component: int = 0, *, captured: bool = False) -> Expr:
        """Component `component` of `prop` as the engine evaluates it, every track
        applied; captured, at the start of the clip whose expression holds it."""
        p = self._prop(prop)
        if not 0 <= component < p.components:
            raise ValueError(f"{prop} has {p.components} component(s)")
        return read(ReadTarget(self, "property", p.pid, int(component), bool(captured)))

    def read_world(self, element: int, *, captured: bool = False, frame: Node | None = None) -> Expr:
        """Element `element` (0-15, column-major) of the node's world transform; with
        `frame` (this node or an ancestor), of its transform in that node's coordinates:
        the local transforms below `frame` down to this node (package.fbs Read.frame)."""
        if not 0 <= element < 16:
            raise ValueError("a world transform has 16 elements")
        SAID_PLACES[0] |= frame is None and not captured
        return read(ReadTarget(self, "world", P.Translation, int(element), bool(captured), frame))

    def read_box(self, which: str, component: int, *, captured: bool = False, frame: Node | None = None,
                 drawing: int | None = None) -> Expr:
        """Component (0-2 min x, y, z; 3-5 max) of the box over the anchors
        (`which="anchor"`) or every control point (`"points"`) of the node and its
        descendants, in world coordinates, or in `frame`'s (this node or an ancestor). `drawing`: of the outline that
        value of its `choice` shows, and of the node alone."""
        if which not in ("anchor", "points") or not 0 <= component < 6:
            raise ValueError('read_box("anchor" | "points", component 0-5)')
        SAID_PLACES[0] |= frame is None and not captured
        return read(ReadTarget(self, f"{which}_box", P.Translation, int(component), bool(captured), frame, drawing))

    def read_seen(self, component: int, *, captured: bool = False, through: Node | None = None) -> Expr:
        """Where the camera sees the node: components 0-5 its map from the layout to the frame, 6 how far ahead of the eye
        it stands, 7-9 the third row of that map, by which the first two are divided: 0, 0, 1 off a plane (package.fbs
        ReadChannel.Seen). `through`, a Footage of a view: where that view's camera does, in its frame."""
        if not 0 <= component < 10:
            raise ValueError("where a node is seen has 10 components")
        return read(ReadTarget(self, "seen", P.Translation, int(component), bool(captured), through))

    def read_place(self, component: int, part: Node, *, captured: bool = False) -> Expr:
        """Where the node's origin lies for `part`, in the part's own space: across (0, 1) and towards the viewer (2),
        whether they lie in one layer or in two (package.fbs ReadChannel.PlaceIn)."""
        if not 0 <= component < 3:
            raise ValueError("a place has 3 components")
        return read(ReadTarget(self, "place_in", P.Translation, int(component), bool(captured), part))

    # -- clips of progress and of the state at the start (C3 AD7) ---------------
    def progress(self, prop: str, fn: Callable, *, during, release: bool = False, site=None) -> Clip:
        """Drives `prop` over `during` by `fn(p, *current)`, or `fn(p, *current,
        elapsed)` when fn cannot be called without it: p the clip's linear progress in
        [0, 1], `current` the components of the property's current value on the
        absolute layer (what FROM_CURRENT gives), `elapsed` the seconds since the
        clip's start (C3 AD13: `current + elapsed` is Manim's `increment_value(dt)`).
        Reads in it marked captured are taken at the clip's start. Traced, never
        stored."""
        p = self._prop(prop)
        arity = 1 + p.components + (1 if _takes_one_more(fn, 1 + p.components) else 0)

        def made(first=None):
            out = trace(p.traced(fn), arity, first=first)
            if len(out) != p.components:
                raise ValueError(f"{prop}: expected {p.components} component(s), got {len(out)}")
            return out

        kw = {"release": bool(release), "site": site_of(site)}
        clip = DeferredClip(p, during, "progress", made=made, **kw) if _DEFER[0] else \
            Clip(p, during, "progress", expr=made(), **kw)
        self._clips.append(clip)
        return clip

    # -- a recurrence, iterated once per frame and baked (C3 AD13) -------------------
    def step(self, prop: str, fn, *, during, updater: Updater | None = None, release: bool = False,
             hold: bool = False, site=None) -> Clip:
        """Steps `prop` once per frame over `during` by `fn(s)`, which returns the
        property's components from a `StepState`: `s.value` the value at the previous
        frame (the current value on the absolute layer at the clip's start), `s.dt` the
        frame period in seconds, `s.elapsed` the seconds since the clip's start and
        `s.progress` the clip's progress, both at the frame being stepped. The build
        iterates it and bakes one sample per frame; playback is that sample at a frame,
        held for the whole frame on a discrete property (visible, choice) or with `hold`,
        and between frames on any other mixed as a tween mixes (a rotation by the shorter
        arc). Reads in it (`node.read(...)`) are the scene's; marked captured, taken at the
        clip's start.

        `fn` may be a sequence of such functions: they run in order on one state (each
        one's `s.value` the one before's result) and trace to one step, which is how two
        updaters of one property compose. Two step clips of one property over the same
        interval are refused here; pass their functions as one sequence.

        Step clips that advance at the same frame run in their updaters' order (`Updater`):
        with `updater=None` the call makes a new one, after every one made before it, so two
        never tie by accident; naming one `Updater` in several calls makes them one
        updater's writes, which tie: each reads the others at the previous frame. The
        package numbers updaters densely per scene. Traced, never stored.

        One updater's two writes, each from the other's old value (a rotation by a small
        step: a += b*dt, b -= a*dt)::

            u = Updater()
            a.step("value", lambda s: (s.value[0] + b.read("value") * s.dt, 0.0), during=span, updater=u)
            b.step("value", lambda s: (s.value[0] - a.read("value") * s.dt, 0.0), during=span, updater=u)
        """
        p = self._prop(prop)
        what = f"{type(self).__name__}.{prop}"
        if p.components == 0:
            raise ValueError(f"{what} has no components to step")
        fns = tuple(fn) if isinstance(fn, (list, tuple)) else (fn,)
        if not fns or not all(callable(f) for f in fns):
            raise TypeError(f"{what}: step() takes a function of a StepState, or a sequence of them")
        for c in self._clips:
            if c.kind == "step" and c.prop is p and c.interval is during:
                raise ValueError(f"{what} is already stepped over this interval: pass both functions as one "
                                 "sequence, step(prop, [f, g], during=...), which runs them in order on one state")
        n = p.components
        value = tuple(param(1 + j) for j in range(n))
        progress, elapsed, dt = param(0), param(n + 1), param(n + 2)
        for f in fns:
            out = p.traced(f)(StepState(Components(value), dt, elapsed, progress))
            out = tuple(lift(o) for o in out) if isinstance(out, (tuple, list, np.ndarray)) else (lift(out),)
            if len(out) != n:
                raise ValueError(f"{prop}: expected {n} component(s), got {len(out)}")
            value = out
        if updater is not None and not isinstance(updater, Updater):
            raise TypeError(f"{what}: updater is an Updater or None, not {type(updater).__name__}")
        clip = Clip(p, during, "step", expr=value, release=bool(release), site=site_of(site),
                    updater=Updater() if updater is None else updater, hold=bool(hold))
        self._clips.append(clip)
        return clip

    def spring(self, prop: str, *, target, during, stiffness: float, damping: float, mass: float = 1.0,
               release: bool = False, site=None) -> Clip:
        """Follows `target` with spring dynamics over `during`: a stateful domain,
        baked at build. `target` may vary with time."""
        p = self._prop(prop)
        clip = Clip(p, during, "spring", end=p.taken(target, f"{type(self).__name__}.{prop}"),
                    spring=(float(stiffness), float(damping), float(mass)), release=bool(release),
                    site=site_of(site))
        self._clips.append(clip)
        return clip


class Group(Node):
    KIND = fb.NodeKind.Group
    # Of a place beside the scene, which only views show (package.fbs Space): `Space`. None for any other group.
    space = None


class Space:
    """What makes a group a place beside the scene. `background`: what lies behind it, sRGB, or None for the scene's.
    `camera`: the node that it is first seen by, where there is one: the default lamps stand by it."""

    def __init__(self, background=None, camera=None):
        self.background, self.camera = background, camera


class _Shape(Node):
    fill_color = Prop(P.FillColor, 3)
    fill_opacity = Prop(P.FillOpacity, 1)
    stroke_color = Prop(P.StrokeColor, 3)
    stroke_opacity = Prop(P.StrokeOpacity, 1)
    stroke_width = Prop(P.StrokeWidth, 1)
    geometry = Prop(P.Geometry, 0)

    def warp(self, fn: Callable, *, during, smooth_handles: bool = False, release: bool = False,
             site=None) -> Clip:
        """Maps the node's geometry over `during` by `fn(p, x, y) -> (x', y')`, anchors
        through the map and handles carried with them (C3 AD8): p the clip's linear
        progress, (x, y) the point captured at the clip's start in the coordinates of the
        node's embedding. Traced, never stored."""
        def made(first=None):
            out = trace(fn, 3, first=first)
            if len(out) != 2:
                raise ValueError(f"a warp maps a point to 2 components, got {len(out)}")
            return out

        kw = {"smooth_handles": bool(smooth_handles), "release": bool(release), "site": site_of(site)}
        clip = DeferredClip(type(self).geometry, during, "warp", made=made, **kw) if _DEFER[0] else \
            Clip(type(self).geometry, during, "warp", expr=made(), **kw)
        self._clips.append(clip)
        return clip


FILL_RULES = {"nonzero": fb.FillRule.NonZero, "evenodd": fb.FillRule.EvenOdd}
JOINS = {"miter": fb.LineJoin.Miter, "round": fb.LineJoin.Round, "bevel": fb.LineJoin.Bevel}
CAPS = {"butt": fb.LineCap.Butt, "round": fb.LineCap.Round, "square": fb.LineCap.Square}
TRIM_MODES = {"proportion": fb.TrimMode.Proportion, "arc_length": fb.TrimMode.ArcLength}


@dataclass(frozen=True)
class Dash:
    """A dash pattern (package.fbs Dash): with `pattern` empty, Manim's
    DashedVMobject (`count` dashes, `ratio` of each period dashed, equal arc lengths
    when `equal_lengths`); else on and off lengths in turn, in local units. With
    `pattern` empty and `dash_length` > 0, Manim's DashedLine: the count is taken
    again at each instant from the distance between the path's first and last points,
    max(2, ceil(distance / dash_length * ratio)), and `count` is not read."""

    count: int = 15
    ratio: float = 0.5
    equal_lengths: bool = True
    pattern: tuple[float, ...] = ()
    dash_length: float = 0.0

    def __post_init__(self):
        # Held as a tuple, so a Dash is immutable whatever sequence was given and a
        # copied node (Node.copy) can share it.
        object.__setattr__(self, "pattern", tuple(float(x) for x in self.pattern))


SPREADS = {"pad": fb.Spread.Pad, "reflect": fb.Spread.Reflect, "repeat": fb.Spread.Repeat}
MIXES = {"oklab": fb.Interpolation.OkLab, "srgb": fb.Interpolation.Encoded, "linear": fb.Interpolation.Linear}
UNITS = {"user": fb.PaintUnit.User, "box": fb.PaintUnit.Box, "rest": fb.PaintUnit.Rest}


@dataclass(frozen=True)
class PaintUse:
    """A use of a gradient, a SoftPicture, an ImagePaint or a Shader that is a paint as a path's fill or stroke (package.fbs PaintUse): `node`
    lies in the user's box (`unit="box"`: (0, 0) to (1, 1), from its lowest x and y), in its own coordinates, or in those of its
    drawing at rest, bent with it (`unit="rest"`, by its `rest`), after `place`, six numbers as `Affine2d` has them, or a function
    of the user that gives them as the package is written."""

    node: Node
    place: tuple[float, ...] | Callable | None = None
    unit: str = "user"

    def __post_init__(self):
        if not isinstance(self.node, _Paint) and not getattr(self.node, "paint", False):
            raise TypeError(f"a paint is a gradient, a SoftPicture, an ImagePaint, a FormPaint or a Shader that is one, not {type(self.node).__name__}")
        if self.unit not in UNITS:
            raise ValueError(f'unit is "user", "box" or "rest", not {self.unit!r}')
        if not (self.place is None or callable(self.place)):
            object.__setattr__(self, "place", self._six(self.place))

    @staticmethod
    def _six(given) -> tuple[float, ...]:
        place = tuple(float(v) for v in given)
        if len(place) != 6 or not all(map(math.isfinite, place)):
            raise ValueError(f"place is six finite numbers, not {given!r}")
        return place

    def placed(self, user: Node) -> tuple[float, ...] | None:
        """`place` for the node it paints."""
        return self._six(self.place(user)) if callable(self.place) else self.place


SURFACE_MAPS = {"color": fb.SurfaceMapKind.Color, "metal_rough": fb.SurfaceMapKind.MetalRoughness,
                "normal": fb.SurfaceMapKind.Normal, "occlusion": fb.SurfaceMapKind.Occlusion,
                "emission": fb.SurfaceMapKind.Emission, "cut": fb.SurfaceMapKind.Cut, "specular": fb.SurfaceMapKind.Specular,
                "coat": fb.SurfaceMapKind.Coat, "coat_normal": fb.SurfaceMapKind.CoatNormal,
                "anisotropy": fb.SurfaceMapKind.Anisotropy, "sheen": fb.SurfaceMapKind.Sheen}
LEANING = ("normal", "coat_normal", "anisotropy")  # those that lie by the tangents of a mesh


@dataclass(frozen=True)
class SurfaceMap:
    """An image on a surface (package.fbs SurfaceMap): `kind` one of SURFACE_MAPS, `paint` the use of an ImagePaint in
    the plane of the surface's own (u, v), `uv_set` a mesh's `uvs` (0) or `uvs2` (1)."""

    kind: str
    paint: PaintUse
    uv_set: int = 0
    strength: float = 1.0
    alpha: bool = False

    def __post_init__(self):
        if self.kind not in SURFACE_MAPS:
            raise ValueError(f"an image on a surface is one of {', '.join(SURFACE_MAPS)}, not {self.kind!r}")


class _Paint(Node):
    """A definition: what paths are painted with. It paints nothing by itself, wherever it stands."""


class GradientStop(Node):
    """A colour at a place of a gradient, under a StopList: `offset`, `fill_color` (encoded sRGB) and `opacity`."""

    KIND = fb.NodeKind.GradientStop
    offset = Prop(P.StopOffset, 1)
    fill_color = Prop(P.FillColor, 3)


class StopList(Node):
    """The colours of gradients: its GradientStop children, in order."""

    KIND = fb.NodeKind.StopList


class _Gradient(_Paint):
    """Its colours are its StopList child's, or those of `stops`, another's. `ends`: x, y and radius of coordinate 0
    and of coordinate 1."""

    NAMES = ("stops", "grain")
    start = Prop(P.GradientFrom, 3)
    end = Prop(P.GradientTo, 3)
    strength = Prop(P.Grain, 1)
    grain: PaintUse | None = None  # of an ImagePaint that breaks up the ways between its colours, as far as `strength`

    def __init__(self, *children: Node, stops: StopList | None = None, spread: str = "pad", mix: str = "oklab",
                 premultiplied: bool = False, **kw):
        super().__init__(*children, **kw)
        self.stops = stops
        self.spread, self.mix, self.premultiplied = SPREADS[spread], MIXES[mix], bool(premultiplied)

    def stop_list(self) -> StopList | None:
        return self.stops if self.stops is not None else next(
            (c for c in self.children if isinstance(c, StopList)), None)

    def named(self) -> list[Node]:
        stops = self.stop_list()
        return [*(() if stops is None else (stops, *stops.children)), *(() if self.grain is None else (self.grain.node,))]


class LinearGradient(_Gradient):
    KIND = fb.NodeKind.LinearGradient


class RadialGradient(_Gradient):
    KIND = fb.NodeKind.RadialGradient


class SoftPicture(_Paint):
    """The picture of what `source` and its subtree draw, blurred by `blur_sigma`, as a paint (package.fbs SoftPicture).
    Its translation, angle and scale move it from where its source lies, in the coordinates of what it paints.
    `blur_growth` (a, gx, gy) and `blur_horizon` (hx, hy) make the blur grow: at a place of the source's own space it is
    `blur_sigma` times (a + gx x + gy y) / (1 + hx x + hy y)."""

    KIND = fb.NodeKind.SoftPicture
    NAMES = ("source",)
    blur_sigma = Prop(P.BlurSigma, 2)
    blur_growth = Prop(P.BlurGrowth, 3)
    blur_horizon = Prop(P.BlurHorizon, 2)

    def __init__(self, source: Node, *children: Node, tinted: bool = False, inverse: bool = False, mix: str = "srgb",
                 **kw):
        super().__init__(*children, **kw)
        if mix not in ("srgb", "linear"):
            raise ValueError(f'a blur mixes in "srgb" or "linear", not {mix!r}')
        self.source, self.tinted, self.inverse, self.mix = source, bool(tinted), bool(inverse), MIXES[mix]


class ImagePaint(_Paint):
    """An image as a paint, from (0, 0) to (1, 1) of its own space, upright: `pixels` is height by width by 4, 8 bits
    of encoded sRGB and straight alpha, the first row the top one; or an `Unread` of them (`core/pictures.py`), whose file is
    read when they are asked for. `wrap`: what lies past its edges across and along, two of SPREADS; its translation, angle
    and scale move it before a use's place. `trims`: the package has it without its empty margin (`core/pictures.py`), and its uses
    lie by what is left. `footage` (`core/footage.py`): the video whose frame it shows instead of
    `pixels`, which are None then."""

    KIND = fb.NodeKind.ImagePaint
    NAMES = ("footage",)

    def __init__(self, pixels, *children: Node, pixelated: bool = False, tinted: bool = False,
                 wrap: tuple[str, str] = ("pad", "pad"), footage: Node | None = None, trims: bool = False, **kw):
        super().__init__(*children, **kw)
        self.wrap, self.footage, self.trims = tuple(SPREADS[w] for w in wrap), footage, bool(trims) and footage is None
        if footage is not None:
            if pixels is not None:
                raise ValueError("a paint shows an image or a video, one of the two")
            self.pixels, self.pixelated, self.tinted = None, bool(pixelated), bool(tinted)
            return
        if not isinstance(pixels, Unread):
            pixels = np.asarray(pixels)
            if pixels.dtype != np.uint8 or pixels.ndim != 3 or pixels.shape[2] != 4 or not pixels.size:
                raise ValueError(f"an image is height by width by 4 bytes, not {pixels.shape} of {pixels.dtype}")
            pixels = np.ascontiguousarray(pixels)
        self.pixels, self.pixelated, self.tinted = pixels, bool(pixelated), bool(tinted)

    @property
    def pixels(self) -> np.ndarray | None:
        return self.unread.pixels if self.unread is not None else self._pixels

    @pixels.setter
    def pixels(self, pixels) -> None:
        self.unread, self._pixels = (pixels, None) if isinstance(pixels, Unread) else (None, pixels)


class FormPiece:
    """A piece of a Form (package.fbs FormPiece): `shape` one of FORM_SHAPES, `ends` the places of its marks in the form's
    list. A picture: `heights`, rows of whole numbers from 0 to 65535, the first row along the picture's upper side, which
    stand for `low` to `high`; it fills (0, 0) to `size`, which `place` takes to the form's own space."""

    __slots__ = ("shape", "ends", "flat", "heights", "size", "place", "low", "high")

    def __init__(self, shape: str, ends: tuple[int, int], *, flat: float = 1.0, heights=None, size=(1.0, 1.0), place=None,
                 low: float = 0.0, high: float = 1.0):
        self.shape, self.ends, self.flat = FORM_SHAPES[shape], ends, float(flat)
        self.heights = None if heights is None else np.ascontiguousarray(heights, np.uint16)
        self.size, self.place, self.low, self.high = size, place, float(low), float(high)


FORM_SHAPES = {"capsule": fb.FormShape.Capsule, "swell": fb.FormShape.Swell, "picture": fb.FormShape.Picture, "plane": fb.FormShape.Plane}


class Form(_Paint):
    """The form of a shape, for light (package.fbs Form): `pieces` between marks, `components` the marks' x, y, z and r, each a
    number or an Expr, in the coordinates of what is painted with it. It paints nothing itself."""

    KIND = fb.NodeKind.Form
    melt = Prop(P.FormMelt, 1)

    def __init__(self, pieces, marks, *children: Node, **kw):
        super().__init__(*children, **kw)
        self.pieces = tuple(pieces)
        self.components = tuple(lift(v) for m in marks for v in m)
        if not self.pieces or len(self.components) != 4 * len(marks):
            raise ValueError("a form is pieces between marks of four numbers")


class FormLamp(_Paint):
    """Where light on forms comes from (package.fbs FormLamp): from the node's place, or where it is `far` from the direction
    that its translation is. `fill_color` is its colour, for the lights that take theirs from what they lie on."""

    KIND = fb.NodeKind.FormLamp
    fill_color = Prop(P.FillColor, 3)
    reach = Prop(P.LampReach, 1)
    gain = Prop(P.LightGain, 1)

    def __init__(self, *children: Node, far: bool = False, **kw):
        super().__init__(*children, **kw)
        self.far = bool(far)


@dataclass(frozen=True)
class FormCaster:
    """What takes the lamps from a FormPaint (package.fbs FormCaster): the capsules of `form`, in `node`'s coordinates, or without
    one those of the form that `node`'s fill is lit by; `up` is added to their heights, which are over what they lie on where
    it `lies`. `filled`: it is there as far as its fill is. Or a `picture` of `node`, tinted: a flat thing that takes them by what it
    covers, `height` over `node`'s plane, or over whatever it is moved before where it `lies`, with a shadow no longer than `far` where that
    isn't 0, both in the units of what `node` stands in, whatever its own scale is; as an `inverse` it takes what the picture leaves. Its
    `node` may be what is painted, or hold it. With a `lamp` it takes that one alone, and wholly unless it is a `shadow`.
    `stands` is its sheet (a Plane), `softer` its further pictures in order of increasing blur."""

    node: Node
    form: Form | None = None
    up: float = 0.0
    filled: bool = False
    lies: bool = False
    picture: SoftPicture | None = None
    height: float = 0.0
    far: float = 0.0
    inverse: bool = False
    lamp: FormLamp | None = None
    stands: Form | None = None
    softer: tuple[SoftPicture, ...] = ()
    shadow: bool = False


class FormPaint(_Paint):
    """`fill_color` under the lights of `form`, its FormLight children in order (package.fbs FormPaint). `strokes`: the use of
    an ImagePaint whose colours are numbers, `reach` how far they lead, `share` how much of the light is a stroke's, `torn`, 0 to 1, how
    far its borders run along strokes, each on one side. `base`: the
    use of a gradient, an ImagePaint or a FieldPaint that lies there in place of `fill_color`. Where no light is, `shade` and a
    sheen of `shade_sheen` are what is left of its colour. `casters` take of its lights what each has `shadowed`; `shadow`: how
    far that reaches (0: without an end), how soft its edge is, and how far above the form it is read, lengths of the form's, and
    what its softness gains by each unit it has gone; `ground`: a Form that a caster lies on, None for `form`. `wide`: the light that comes to it from
    what is drawn, which its shade is made of."""

    KIND = fb.NodeKind.FormPaint
    NAMES = ("form", "strokes", "base_paint", "ground", "stands", "wide")
    fill_color = Prop(P.FillColor, 3)
    shade = Prop(P.Shade, 3)
    gain = Prop(P.LightGain, 1)  # how much of what `wide` brings reaches it

    def __init__(self, form: Form, *children: Node, strokes: PaintUse | None = None, reach: float = 0.0, share: float = 0.0,
                 base: PaintUse | None = None, shade_sheen: float = 0.0, casters: Iterable[FormCaster] = (),
                 shadow: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 0.0), ground: Form | None = None, torn: float = 0.0,
                 stands: Form | None = None, wide: WideLight | None = None, **kw):
        super().__init__(*children, **kw)
        self.casters, self.shadow, self.ground, self.stands, self.wide = tuple(casters), shadow, ground, stands, wide
        self.form, self.strokes, self.reach, self.share, self.torn = form, strokes, float(reach), float(share), float(torn)
        self.base_paint, self.shade_sheen = base, float(shade_sheen)

    def named(self) -> list[Node]:
        return super().named() + [n for c in self.casters for n in (c.node, c.form, c.picture, c.lamp, c.stands, *c.softer) if n is not None]


class FormLight(Node):
    """A light of the FormPaint it lies under (package.fbs FormLight), its colours those of its StopList child or of `stops`, another's,
    or with `on_base`, (strength, power, sheen), the lamp's on what it lies on, the stops saying how much it covers."""

    KIND = fb.NodeKind.FormLight
    NAMES = ("lamp",)
    gain = Prop(P.LightGain, 1)
    at = Prop(P.LightAt, 1)
    softness = Prop(P.LightSoftness, 1)
    shadowed = Prop(P.LightShadowed, 1)
    stops: StopList | None = None

    def __init__(self, lamp: FormLamp, stops: StopList, *, ends: tuple[float, float] = (-.5, .5), cut: float = 0.0,
                 rim: tuple[float, float] = (0.0, 0.0), grain: float = 0.0, add: bool = False, mix: str = "srgb",
                 on_base: tuple[float, float, float] | None = None, **kw):
        super().__init__(stops, **kw)
        self.on_base = on_base
        self.lamp, self.ends, self.cut, self.rim, self.grain, self.add_, self.mix = lamp, ends, cut, rim, grain, add, MIXES[mix]

    def named(self) -> list[Node]:
        """Its lamp and all its stops: one of no opacity is where the light ends."""
        return [self.lamp, *(n for c in [self.stop_list()] for n in (c, *c.children))]

    def stop_list(self) -> StopList:
        return self.stops if self.stops is not None else next(c for c in self.children if isinstance(c, StopList))


@dataclass(frozen=True)
class WideGiver:
    """What gives light in a WideLight (package.fbs WideGiver): a "surface", a "picture" that shines or a "sky", its `kind`. The `nodes` that draw it, as one
    drawing, lie in the sheet `stands`, a Form of one Plane; a sky has neither. `at`: where the light's numbers have what is said of it, for each node of
    a surface how much it gives, for a picture its strength, and for each way of a sky the first of six, the way and its colour. `within`: of a surface, the
    nodes of it that are drawn only in pictures that some of `nodes` are painted with, and `within_at` how much each of these gives."""

    kind: str
    at: tuple[int, ...]
    nodes: tuple[Node, ...] = ()
    stands: Form | None = None
    within: tuple[Node, ...] = ()
    within_at: tuple[int, ...] = ()


@dataclass(frozen=True)
class WideStopper:
    """What stands in the way of a WideLight (package.fbs WideStopper): the `nodes` that draw it, in the sheet `stands`."""

    nodes: tuple[Node, ...]
    stands: Form


class WideLight(_Paint):
    """The light in a room that comes from what is drawn there and from the sky, for the FormPaints that name it as `wide` (package.fbs WideLight).
    `components`: its numbers, each a number or an Expr, which `gives` and `factor`, how many times the light drawn on a surface that is given back,
    count in. `closed`: how much of the ways where nothing stands is walls that aren't drawn."""

    KIND = fb.NodeKind.WideLight

    def __init__(self, numbers, gives: Iterable[WideGiver], stoppers: Iterable[WideStopper] = (), *children: Node, factor: int = 0, closed: float = 0.0, **kw):
        super().__init__(*children, **kw)
        self.components, self.gives, self.stoppers = tuple(map(lift, numbers)), tuple(gives), tuple(stoppers)
        self.factor, self.closed = factor, float(closed)

    def named(self) -> list[Node]:
        return [n for by in (*self.gives, *self.stoppers) for n in (*by.nodes, *getattr(by, "within", ()), by.stands) if n is not None]


class Edge(_Paint):
    """How a path's fill ends at its outline (package.fbs Edge): `soft` wide, by its EdgePlace children, its colours those of its
    StopList child. `grain`: the use of an ImagePaint that breaks it up, as far as `strength`."""

    KIND = fb.NodeKind.Edge
    NAMES = ("grain",)
    soft = Prop(P.EdgeSoftness, 1)
    strength = Prop(P.Grain, 1)

    def __init__(self, *children: Node, grain: PaintUse | None = None, ends: tuple[float, float] = (-.5, .5), mix: str = "srgb", **kw):
        super().__init__(*children, **kw)
        self.grain, self.ends, self.mix = grain, ends, MIXES[mix]

    def named(self) -> list[Node]:
        """Its places, its colours, one of which may let all through, and its grain."""
        return [*(m for c in self.children for m in (c, *c.children)), *super().named()]


class EdgePlace(Node):
    """A place of the Edge it lies under: its translation, in the coordinates of the path, and `soft`, a share of the edge's."""

    KIND = fb.NodeKind.EdgePlace
    soft = Prop(P.EdgeSoftness, 1)


def _term(k: int, rows: int, matrix, values, whose: str = "path", what: str = "points") -> tuple[np.ndarray, tuple[Expr, ...]]:
    """One term of a sum (package.fbs LinearTerm): its matrix, a row for each of the `rows` points, and its values."""
    m = np.asarray(matrix)
    m = _array(m, np.float32 if m.dtype == np.float32 else np.float64, f"term {k}'s matrix")
    if m.ndim != 2 or m.shape[0] != rows:
        raise ValueError(f"term {k}'s matrix has shape {m.shape}; it has one row for each of the {whose}'s {rows} {what}")
    if not np.all(np.isfinite(m)):
        raise ValueError(f"term {k}'s matrix holds a number that is not finite")
    pairs = [tuple(v) for v in values]
    if len(pairs) != m.shape[1] or any(len(v) != 2 for v in pairs):
        raise ValueError(f"term {k} has {m.shape[1]} columns: give it one (x, y) for each, not {len(pairs)}")
    return m, tuple(lift(c) for v in pairs for c in v)


class RestMesh(_Paint):
    """Where a drawing's points lie at rest (package.fbs RestMesh), for paints whose unit is "rest": `places` the corners at rest
    (n x 2) and `triangles`, three corners each, of which the later counts where two lie over one another; `terms` give the corners
    now, in the coordinates of the paths that name it (`_Path2D.rest`), as a LinearPath's give its points."""

    KIND = fb.NodeKind.RestMesh

    def __init__(self, places, triangles, terms, *children: Node, **kw):
        super().__init__(*children, **kw)
        self.places = _array(places, np.float32, "places").reshape(-1, 2)
        self.triangles = _array(triangles, np.uint32, "triangles").reshape(-1, 3)
        if not len(self.triangles) or not np.all(np.isfinite(self.places)) or self.triangles.max() >= len(self.places):
            raise ValueError("a net at rest is finite places and triangles between them, one at least")
        self.terms = tuple(_term(k, len(self.places), *t, "net", "corners") for k, t in enumerate(terms))
        if not self.terms:
            raise ValueError("a net's corners are somewhere now: give the terms that say where")

    @property
    def points(self) -> tuple[Expr, ...]:
        """The expressions its corners are computed from."""
        return tuple(v for _, values in self.terms for v in values)


class _Path2D(_Shape):
    """What every Path2D source shares: the stroke's join, cap and miter limit, the
    visible range (TrimStart, TrimEnd, measured by `trim_mode`), a dash pattern,
    and warps of its geometry (C3 AD6, AD8)."""

    KIND = fb.NodeKind.Path2D
    trim_start = Prop(P.TrimStart, 1)
    trim_end = Prop(P.TrimEnd, 1)
    dash_offset = Prop(P.DashOffset, 1)
    choice = Prop(P.Choice, 1)  # of a node with several drawings (`PathSwitch`, `draw`): which it shows, from 1
    drawings: tuple = ()  # outlines captured in the build, after its own (`draw`)
    switched = False  # whether its `choice` says when it draws its own one (1) and when nothing (0), though it has no other
    NAMES = ("fill_paint", "stroke_paint", "rest", "edge")
    # What paints it in place of its fill_color and its stroke_color.
    fill_paint: PaintUse | None = None
    stroke_paint: PaintUse | None = None
    bare = False  # written as a group, for it draws nothing (`draws_nothing`)
    # Where its points lay before they were bent, for paints whose unit is "rest".
    rest: RestMesh | None = None
    edge: Edge | None = None  # of its fill

    def __init__(self, *children: Node, fill_rule: str = "nonzero", join: str = "miter", cap: str = "butt",
                 miter_limit: float = 4.0, trim_mode: str = "proportion", dash: Dash | None = None, **kw):
        super().__init__(*children, **kw)
        self.fill_rule = FILL_RULES[fill_rule]
        self.join, self.cap = JOINS[join], CAPS[cap]
        self.miter_limit = float(miter_limit)
        # Cairo's and SVG's range: a limit below 1 means nothing there.
        if not (math.isfinite(self.miter_limit) and self.miter_limit >= 1):
            raise ValueError(f"miter_limit is {self.miter_limit!r}; it must be finite and >= 1")
        self.trim_mode = TRIM_MODES[trim_mode]
        if dash is not None and not isinstance(dash, Dash):
            raise TypeError("dash= is a Dash")
        self.dash = dash

    def draws_nothing(self, keep=()) -> None:
        """Makes it, in what is written, a place that others stand by: a group with its transform, its opacity and its clips, and
        without what is of a drawing, but the properties `keep` (their ids), which something reads."""
        kept = keep | {p.pid for name in dir(Group) if isinstance(p := getattr(Group, name), Prop)}
        self.bare = True
        self._props = {pid: v for pid, v in self._props.items() if pid in kept}
        self._clips = [c for c in self._clips if c.prop.pid in kept]


class Path(_Path2D):
    """A static 2D path: verbs (PathVerb values) and points (n x 2, local units).
    The arrays travel as a resource of the package, not inside the IR. `widths` has
    the stroke's width at each point, control points included, as a share of
    stroke_width; between them it goes as the curve does."""

    widths: np.ndarray | None = None

    def __init__(self, verbs, points, *children: Node, widths=None, **kw):
        super().__init__(*children, **kw)
        self.widths = None if widths is None else _array(widths, np.float32, "widths")
        self.verbs = _array(verbs, np.uint8, "verbs")
        self.points = _array(points, np.float64, "points").reshape(-1)
        if self.points.size % 2:
            raise ValueError("points are (x, y) pairs")


POINTS_TAKEN = {fb.PathVerb.MoveTo: 1, fb.PathVerb.LineTo: 1, fb.PathVerb.QuadTo: 2, fb.PathVerb.CubicTo: 3,
             fb.PathVerb.Close: 0}


def _path_verbs(verbs) -> np.ndarray:
    """Verbs as bytes. Each entry as given, compared in its own type before the narrowing (256 is not MoveTo, 1.99 not
    LineTo): real integral values only, no bool; and the first of them a MoveTo."""
    if type(verbs) is list and not verbs:
        return np.zeros(0, np.uint8)
    items = verbs if isinstance(verbs, np.ndarray) or np.ndim(verbs) == 0 else list(verbs)
    raw = np.asarray(items)
    if raw.dtype.kind not in "iuf" or (
            isinstance(items, list) and any(isinstance(v, (bool, np.bool_)) for v in items)):
        raise ValueError("verbs are PathVerb values")
    flat = raw.reshape(-1)
    if raw.dtype.kind == "f" and not bool(np.all(np.isfinite(flat) & (flat == np.floor(flat)))):
        raise ValueError("verbs are PathVerb values")
    if any(int(v) not in POINTS_TAKEN for v in flat):
        raise ValueError("verbs are PathVerb values")
    out = _array(raw, np.uint8, "verbs").reshape(-1)  # a scalar is a stream of one
    if out.size and out[0] != fb.PathVerb.MoveTo:
        raise ValueError("the verbs start with MoveTo: a segment has no point to start from")
    return out


def _points_used(verbs: np.ndarray) -> int:
    return sum(POINTS_TAKEN[int(v)] for v in verbs)


class WholePicture(_Path2D):
    """A SoftPicture painted whole, as far as it reaches: a path without a source of its own."""

    def __init__(self, picture: SoftPicture, *children: Node, **kw):
        super().__init__(*children, **kw)
        self.fill_paint = PaintUse(picture)


def object_of(node: Node) -> Node:
    """`node`, or the object's of which it is a shadow, a glow or a blur (`Node.casts`)."""
    if node.casts is None:
        return node
    draw = node.children[0] if type(node) is Group else node
    return draw.fill_paint.node.source if isinstance(draw, WholePicture) and draw.fill_paint is not None else node


class ExprPath(_Path2D):
    """A 2D path whose control points are expressions (C3 AD6): verbs (PathVerb
    values, a resource) and points, (x, y) per point, each a number or an Expr.
    Evaluated per frame; realized once when nothing in it varies. The verbs start
    with MoveTo (when there are any) and consume one point each (MoveTo, LineTo),
    two (QuadTo), three (CubicTo) or none (Close)."""

    def __init__(self, verbs, points, *children: Node, **kw):
        super().__init__(*children, **kw)
        self.verbs = _path_verbs(verbs)
        pts = [tuple(p) for p in points]
        if any(len(p) != 2 for p in pts):
            raise ValueError("points are (x, y) pairs")
        used = _points_used(self.verbs)
        if used != len(pts):
            raise ValueError(f"the verbs consume {used} points, and {len(pts)} are given")
        self.points = tuple(lift(c) for p in pts for c in p)


class LinearPath(_Path2D):
    """A 2D path that is a sum (package.fbs LinearPath): `terms` are pairs of a constant matrix, one row per point and any
    number of columns, and one (x, y) value per column, each a number or an Expr; a point is its row times the values.
    A matrix of float32 is stored as such, any other as float64. The sum begins with the first column whose value's
    coordinate isn't 0, so an outline under (1, 0), (0, 1) (`linear.outline_columns`) is that outline to the last bit.

    `pieces`, where the outline's curves were cut into shorter ones: how many each became, in drawing order, the pieces
    equal parts of the curve's parameter; what counts curves (a trim or a dash by proportion) counts the ones before."""

    widths: np.ndarray | None = None  # as a `Path`'s

    def __init__(self, verbs, terms, *children: Node, pieces: Sequence[int] | None = None, widths=None, **kw):
        super().__init__(*children, **kw)
        self.widths = None if widths is None else _array(widths, np.float32, "widths")
        self.verbs = _path_verbs(verbs)
        rows = _points_used(self.verbs)
        self.terms = tuple(_term(k, rows, *t) for k, t in enumerate(terms))
        if rows and not self.terms:
            raise ValueError(f"the verbs consume {rows} points, and no term gives them")
        self.pieces = None if pieces is None else self._cuts(pieces)

    def _cuts(self, pieces) -> np.ndarray:
        out = _array(pieces, np.uint32, "pieces").reshape(-1)
        want = iter(out)
        left = 0
        for v in self.verbs:
            if v in (fb.PathVerb.MoveTo, fb.PathVerb.Close):
                if left:
                    raise ValueError("a curve's pieces run over the end of its subpath")
                continue
            if not left:
                left = int(next(want, 0))
                if not left:
                    raise ValueError("the pieces do not add up to the path's segments, each at least 1")
            left -= 1
        if left or next(want, None) is not None:
            raise ValueError("the pieces do not add up to the path's segments")
        return out

    @property
    def points(self) -> tuple[Expr, ...]:
        """The expressions its points are computed from: every term's values."""
        return tuple(v for _, values in self.terms for v in values)


class MappedPath(_Path2D):
    """A 2D path whose points go through one formula (package.fbs MappedPath): `data` has a row for each point the verbs
    take and any number of columns, and `map(*columns)` gives the point from them, `(x, y)` or `(x, y, share)`, share
    the stroke's width there. It is traced once, on numbers that stand for a row: `lambda u, v: (u, X.sin(u + a.value))`.
    A tuple of expressions of `param(0)`, `param(1)`, ... does too. A float32 `data` is stored as such.

    `keep(*columns)`, one number likewise, says which rows are there at each moment: those where it is above 0. The
    others are left out of the outline, which is then of lines alone, and cost nothing."""

    def __init__(self, verbs, data, map, *children: Node, keep=None, **kw):
        if keep is not None:
            kw.setdefault("trim_mode", "arc_length")  # what a proportion would count comes and goes
        super().__init__(*children, **kw)
        self.verbs = _path_verbs(verbs)
        rows = _points_used(self.verbs)
        m = np.asarray(data)
        self.data = m = _array(m, np.float32 if m.dtype == np.float32 else np.float64, "data")
        if m.ndim != 2 or m.shape[0] != rows:
            raise ValueError(f"data has shape {m.shape}; it has one row for each of the path's {rows} points")
        if not np.all(np.isfinite(m)):
            raise ValueError("data holds a number that is not finite")
        columns = tuple(param(i) for i in range(m.shape[1]))
        out = tuple(map(*columns)) if callable(map) else tuple(map)
        if len(out) not in (2, 3):
            raise ValueError(f"the map gives {len(out)} numbers: it gives x and y, or x, y and the stroke's width there")
        self.map = tuple(lift(c) for c in out)
        self.keep = None if keep is None else lift(keep(*columns) if callable(keep) else keep)
        if self.keep is not None and np.isin(self.verbs, (fb.PathVerb.QuadTo, fb.PathVerb.CubicTo)).any():
            raise ValueError("keep leaves points out, and between those that stay the path is straight: give it lines alone")

    @property
    def points(self) -> tuple[Expr, ...]:
        """The expressions its points are computed from."""
        return self.map if self.keep is None else (*self.map, self.keep)


class PathSwitch(_Path2D):
    """One of several drawings in one node (package.fbs PathSwitch): `choice` k from 1 draws `alternates[k - 1]` as if its
    outline were this node's own, under this node's place, paint, trim and dash; 0, the base, draws nothing. Each
    alternate is a Path, ExprPath, LinearPath, ParametricCurve or SampledCurve that stands in no tree: only its outline
    counts. A choice holds for whole frames: set it at instants, or step it (`Node.step`)."""

    def __init__(self, alternates: Sequence[_Path2D], *children: Node, **kw):
        super().__init__(*children, **kw)
        self.alternates = tuple(alternates)
        for k, a in enumerate(self.alternates):
            if not isinstance(a, (Path, ExprPath, LinearPath, MappedPath, ParametricCurve, SampledCurve)):
                raise TypeError(f"alternate {k + 1} is a {type(a).__name__}: give a Path, ExprPath, LinearPath, "
                                "MappedPath, ParametricCurve or SampledCurve")
            if a.children or a._clips or a.parent is not None:
                raise ValueError(f"alternate {k + 1} has children, clips or a parent of its own: only its outline is used")

    _HELD = ("a switch's choice is held for whole frames, and a {} gives it at any instant: set it at instants, or "
             "step it (`Node.step`), which gives it once a frame")

    def spring(self, prop: str, **kw) -> Clip:
        if prop == "choice":
            raise ValueError(self._HELD.format("spring"))
        return super().spring(prop, **kw)

    def follow(self, prop: str, *args, **kw) -> Clip:
        if prop == "choice":
            raise ValueError(self._HELD.format("follow()"))
        return super().follow(prop, *args, **kw)

    @property
    def points(self) -> tuple[Expr, ...]:
        """The expressions any alternate's outline is computed from."""
        return tuple(x for a in self.alternates for v in (getattr(a, "points", None), getattr(a, "components", None))
                     if isinstance(v, tuple) for x in v)


@dataclass(frozen=True, eq=False)
class OutlineEnd:
    """An outline a change of shape goes from or to (package.fbs OutlineEnd): what `node` draws, by the drawing `choice`
    picks whatever its Choice holds then (None: the one it holds), at the start of the capture's interval, or with
    `at_end` where it ends. `point`: the middle of its anchor box; the scene's origin where `node` is None. `move`, two
    expressions read at the start: it is taken that much less, in the scene, since the drawing node's own place goes there."""

    node: Node | None
    choice: int | None = None
    at_end: bool = False
    point: bool = False
    move: tuple = ()


@dataclass(eq=False)
class Captured:
    """An outline the build captures and pairs from two others, which a node draws by its Choice (package.fbs
    OutlineCapture; `Node.draw`): c0 of the one and c1 of the other, two complex numbers given as four
    expressions `(re c0, im c0, re c1, im c1)`, in the coordinates of the node that draws it. `turned` where the imaginary
    parts are not 0 (an arc). `look`, how the outline is drawn, (fill_rule, join, cap, miter_limit); None: as the node's own.
    `place`: a node that stands where the one that draws it stood when the outline was taken; None: that one itself."""

    source: OutlineEnd
    target: OutlineEnd
    during: object
    mix: tuple
    turned: bool = False
    rule: int = fb.MorphRule.Manim
    look: tuple | None = None
    site: tuple | None = None
    place: Node | None = None


def own_drawing(node: Node) -> int | None:
    """The value of `choice` that shows what the node draws before it is given any other: 1 for a path, 0 for a glyph (its
    own item); None for one that has several of its own (a `PathSwitch`, a glyph with alternates)."""
    if isinstance(node, Glyph):
        return None if node.alternates else 1 if _as_path(node) else 0
    return None if isinstance(node, PathSwitch) else 1


def _as_path(glyph: Glyph) -> bool:
    """Whether the glyph is written as a path: its equation is a locked page of TeX's, whose ink Python has."""
    return "_tex_page" in vars(glyph.parent or glyph)


DRAWS: tuple = ()  # the kinds of node that draw captured outlines beside their own (`draw`)


def draw(node: Node, captured: Captured) -> int:
    """Gives `node` one more drawing, and the value of its `choice` that shows it. A node of one drawing shows that by
    `own_drawing` from then on."""
    if not isinstance(node, DRAWS):
        raise TypeError(f"a {type(node).__name__} draws no other outline than its own")
    if own_drawing(node) == 1 and not node.drawings and node.stored("choice") is None:
        node.choice = 1.0
    node.drawings = (*node.drawings, captured)
    return _drawings_of_its_own(node) + len(node.drawings)


def choice_of(node: Node, k: int) -> int:
    """The value of `choice` that shows the `k`th of `node.drawings`."""
    return _drawings_of_its_own(node) + k + 1


def _drawings_of_its_own(node: Node) -> int:
    return len(node.alternates) if isinstance(node, (Glyph, PathSwitch)) and not own_drawing(node) else 1


def undraw(node: Node) -> None:
    """Takes the last of the outlines that were given to `node` (`draw`)."""
    node.drawings = node.drawings[:-1]
    if not node.drawings and own_drawing(node) == 1:
        node._props.pop(P.Choice, None)


def redrawn(node: Node) -> bool:
    """Whether the node ends the film with another outline than the one it was made with."""
    if not getattr(node, "drawings", ()):
        return False
    steps = [c.end for c in node._clips if c.prop.pid == P.Choice]
    return bool(steps) and steps[-1] not in (own_drawing(node), (own_drawing(node),))


def outline_exprs(node: Node, drawing: int | None = None) -> tuple:
    """The expressions the node's outline is computed from, whichever of its drawings they are for; `drawing`: those of the
    outline that this value of its `choice` shows."""
    out = [x for v in (getattr(node, "points", None), getattr(node, "components", None)) if isinstance(v, tuple) for x in v]
    captured = getattr(node, "drawings", ())
    if drawing is not None:
        captured = captured[max(k := drawing - _drawings_of_its_own(node) - 1, 0):max(k + 1, 0)]
    for d in captured:
        out += (*d.mix, *d.source.move, *d.target.move)
    return tuple(x for x in out if isinstance(x, Expr))


def replace_outline_exprs(node: Node, new: Callable) -> None:
    """Puts `new(values)` in the place of each tuple of values the node's outline is computed from. Every expression and
    number stays where it was in its tuple."""
    if isinstance(node, (LinearPath, RestMesh)):
        node.terms = tuple((m, new(values)) for m, values in node.terms)
    elif isinstance(node, MappedPath):
        node.map = new(node.map)
        node.keep = None if node.keep is None else new((node.keep,))[0]
    elif isinstance(node, PathSwitch):
        for a in node.alternates:
            replace_outline_exprs(a, new)
    else:
        for name in ("points", "components"):
            if isinstance(v := getattr(node, name, None), tuple):
                setattr(node, name, new(v))
    if getattr(node, "drawings", ()):
        for d in node.drawings:
            d.mix, d.source, d.target = new(d.mix), *(replace(e, move=new(e.move)) for e in (d.source, d.target))


class StepTrail(_Path2D):
    """The path a stepped property has taken (C3 V7; package.fbs StepTrail): components 0 and 1
    of the samples `holder`'s `prop` takes over its step clips (`Node.step`), one segment a frame,
    in this node's local units, joined across the clips (a gap between them is one straight
    segment). The build writes them as one polyline; a frame draws its segments up to the frame's
    time. `keep` above 0 draws only the last `keep` segments (a dissipating trail); 0 draws all.
    `resolver`, when given, is called with the scene's frame rate (a Fraction) as the scene is
    written and gives `keep` in its place: a count in frames from a duration in seconds.

    The holder's `prop` has 2 or more components and only step clips; the holder may be a child
    of the trail (a hidden Tracker, as `TracedPath` makes: `timeline/trails.py`). Not built for a trail yet,
    and refused at build: a trim, a dash or a warp of it, a morph from or to it, and a step or
    spring that reads its geometry or box."""

    def __init__(self, holder: Node, *children: Node, prop: str = "value", keep: int = 0,
                 resolver: Callable | None = None, **kw):
        super().__init__(*children, **kw)
        if not isinstance(holder, Node):
            raise TypeError(f"a trail's holder is a node, not {type(holder).__name__}")
        p = holder._prop(prop)
        if p.components < 2:
            raise ValueError(f"{type(holder).__name__}.{prop} has {p.components} component(s); a trail draws "
                             "components 0 and 1 of its samples")
        if isinstance(keep, bool) or not isinstance(keep, (int, np.integer)) or not 0 <= keep < 2**32:
            raise ValueError(f"keep is a whole number of segments from 0 (all) to 2**32 - 1, not {keep!r}")
        if resolver is not None and not callable(resolver):
            raise TypeError("resolver is a function of the scene's frame rate, or None")
        self.holder, self.prop = holder, prop  # by name: its Prop is the holder's class's
        self.keep, self.resolver = int(keep), resolver


class ParametricCurve(_Path2D):
    """A curve traced to ExprIR over `t_range`. The optional flat `cuts` sequence
    gives ascending endpoint pairs of open holes, strictly inside the domain."""

    def __init__(self, fn: Callable, t_range: tuple[float, float], *children: Node, cuts=(), **kw):
        super().__init__(*children, **kw)
        self.components = trace(fn)
        if len(self.components) not in (2, 3):
            raise ValueError("a curve has 2 or 3 components")
        self.t_range = (float(t_range[0]), float(t_range[1]))
        self.cuts = tuple(map(float, cuts))


class LatticeLines(_Path2D):
    """A NumberPlane's lines generated for the view (C3 V7; package.fbs LatticeLines, whose
    comment is the contract): constants only. `part` is "grid", "x_axis" or "y_axis";
    `first`/`last` are each family's outermost line index at level 0 (x then y), `domain_min`
    /`domain_max` the declared ranges about `origin` in units of `step`, `ratios` the ladder."""

    PARTS = {"grid": fb.LatticePart.Grid, "x_axis": fb.LatticePart.XAxis, "y_axis": fb.LatticePart.YAxis}

    def __init__(self, *children: Node, origin=(0.0, 0.0), step=(1.0, 1.0), first=(0, 0), last=(0, 0),
                 domain_min=(0.0, 0.0), domain_max=(0.0, 0.0), follows_view: bool = False, part: str = "grid",
                 ratios=(), **kw):
        super().__init__(*children, **kw)
        pair = lambda v, what: tuple(float(x) for x in v) if len(v) == 2 else _bad(what)  # noqa: E731
        self.origin, self.step = pair(origin, "origin"), pair(step, "step")
        self.domain_min, self.domain_max = pair(domain_min, "domain_min"), pair(domain_max, "domain_max")
        self.first, self.last = tuple(int(x) for x in first), tuple(int(x) for x in last)
        if len(self.first) != 2 or len(self.last) != 2:
            raise ValueError("first and last are an index per family (x, y)")
        if not all(s > 0 and math.isfinite(s) for s in self.step):
            raise ValueError("a lattice's step is finite and above 0")
        if not all(f <= 0 <= l for f, l in zip(self.first, self.last, strict=True)):
            raise ValueError("a lattice's span holds line 0 (first <= 0 <= last)")
        if not all(math.isfinite(a) and math.isfinite(b) and a <= 0 <= b
                   for a, b in zip(self.domain_min, self.domain_max, strict=True)):
            raise ValueError("a lattice's domain is finite and holds 0")
        self.follows_view = bool(follows_view)
        self.part = self.PARTS[part]
        self.ratios = tuple(int(r) for r in ratios)
        if any(r < 2 for r in self.ratios):
            raise ValueError("each of a lattice's ratios is at least 2")


def _bad(what: str):
    raise ValueError(f"a lattice's {what} is a pair (x, y)")


class SampledCurve(_Path2D):
    """y = fn(x) for a function that cannot be traced: sampled here, in Python, at
    build time, into a resource (root I2 closure); `fn` itself is not kept."""

    def __init__(self, fn: Callable, x_range: tuple[float, float], samples: int, *children: Node, **kw):
        super().__init__(*children, **kw)
        xs = np.linspace(float(x_range[0]), float(x_range[1]), int(samples))
        self.x_range = (float(x_range[0]), float(x_range[1]))
        self.values = _array([fn(float(x)) for x in xs], np.float64, "samples")


@dataclass(frozen=True)
class TextStyle:
    font_family: str = ""
    font_size: float = 1.0
    weight: int = 400
    italic: bool = False


class Text(_Shape):
    KIND = fb.NodeKind.Text

    def __init__(self, source: str, *children: Node, style: TextStyle = TextStyle(), **kw):
        super().__init__(*children, **kw)
        self.source, self.style = _text(source), style


class Equation(_Shape):
    """A LaTeX-syntax equation; engine "typst" (default) or "tex" (root I1's opt-in).

    `mode` is how the source is set (package.fbs EquationMode): "math" (default), a math
    body as Manim's MathTex sets it; or "paragraph", a Manim Tex's string set as LaTeX's
    paragraph in `environment` ("center", "" for tex_environment=None, ...), broken at
    `markers`, the sorted byte offsets in the source of Manim's group markers. The four
    are the request every measure and the build make of it."""

    KIND = fb.NodeKind.Equation
    MODES = {"math": fb.EquationMode.Math, "paragraph": fb.EquationMode.TexParagraph}

    def __init__(self, source: str, *children: Node, style: TextStyle = TextStyle(), engine: str = "typst",
                 mode: str = "math", environment: str = "", markers=(), **kw):
        super().__init__(*children, **kw)
        self.source, self.style = _text(source), style
        self.engine = {"typst": fb.TexEngine.Typst, "tex": fb.TexEngine.Tex}[engine]
        if mode not in self.MODES:
            raise ValueError(f"an Equation's mode is one of {sorted(self.MODES)}, not {mode!r}")
        self.mode = self.MODES[mode]
        self.environment = _text(environment)
        self.markers = _markers(markers)
        if self.mode == fb.EquationMode.Math and (self.environment or self.markers):
            raise ValueError("an Equation in math mode has no environment or markers: they are a paragraph's")


class _Varying:
    """Glyph.VARYING: a glyph's base choice that is an expression, so no one key."""

    def __repr__(self) -> str:
        return "Glyph.VARYING"


class Glyph(_Shape):
    """A typeset item of its parent Text or Equation as a node (C3 AD9), declared by
    the item's key: its source byte range in the parent's source (None: unknown)
    and its ordinal among items sharing that range.

    `alternates` declares further items the node may draw, each a `(source_range,
    ordinal)` key: the node's own key is choice 0 and `alternates[i]` choice i + 1.
    `choice` selects which one it draws at each instant; a value that is not an
    integer from 0 to len(alternates) draws nothing (package.fbs PropertyId.Choice).
    `trim_start` and `trim_end` reveal the chosen outline by curve count
    (trim_mode="proportion") or distance ("arc_length"). At [0, 1] it is drawn whole, by its
    resource, as it is with no trim (C3 AD8)."""

    KIND = fb.NodeKind.Glyph
    UNKNOWN = 0xFFFFFFFF
    VARYING = _Varying()
    choice = Prop(P.Choice, 1)
    trim_start = Prop(P.TrimStart, 1)
    trim_end = Prop(P.TrimEnd, 1)
    drawings: tuple = ()  # outlines captured in the build, chosen past the items (`draw`)

    def __init__(self, source_range: tuple[int, int] | None, ordinal: int = 0, *children: Node,
                 alternates=(), trim_mode: str = "proportion", **kw):
        super().__init__(*children, **kw)
        self.trim_mode = TRIM_MODES[trim_mode]
        self.source_range = self._range(source_range)
        self.ordinal = int(ordinal)
        alts = []
        for alt in alternates:
            if not (isinstance(alt, (tuple, list)) and len(alt) == 2):
                raise TypeError("an alternate is a (source_range, ordinal) key")
            alts.append((*self._range(alt[0]), int(alt[1])))
        self.alternates = tuple(alts)  # (source_start, source_end, ordinal) per alternate

    @classmethod
    def _range(cls, source_range: tuple[int, int] | None) -> tuple[int, int]:
        return ((cls.UNKNOWN, cls.UNKNOWN) if source_range is None
                else (int(source_range[0]), int(source_range[1])))

    def _key(self, start: int, end: int, ordinal: int) -> tuple[tuple[int, int] | None, int]:
        return (None if (start, end) == (self.UNKNOWN, self.UNKNOWN) else (start, end)), ordinal

    def base_key(self):
        """The key the base choice selects, whatever clips animate the choice: a
        `(source_range, ordinal)` key as the constructor takes it (source_range None
        when unknown) when the base is a constant integer from 0 to len(alternates)
        (unset is 0, the node's own key; k is alternates[k - 1]); None when it is a
        constant that selects nothing (the empty choice, which draws nothing);
        Glyph.VARYING when it is not a number (an expression, whose key the build or
        the instant decides)."""
        v = self.base("choice")
        if not isinstance(v, float):  # an Expr (a constant one is stored as its number)
            return self.VARYING
        if not (math.isfinite(v) and 0 <= v <= len(self.alternates) and v == math.floor(v)):
            return None
        k = int(v)
        return (self._key(*self.source_range, self.ordinal) if k == 0
                else self._key(*self.alternates[k - 1]))

    _STEPPED = ("a Glyph's choice selects an item by an integer, and a {} passes through the values "
                "between two choices, which draw nothing: set it, or step it with follow() (an "
                "expression that gives an integer from the clip's start)")

    def tween(self, prop: str, **kw) -> Clip:
        if prop == "choice" and not (isinstance(to := kw.get("to"), float) and kw.get("start") == to):
            raise ValueError(self._STEPPED.format("tween"))
        return super().tween(prop, **kw)

    def spring(self, prop: str, **kw) -> Clip:
        if prop == "choice":
            raise ValueError(self._STEPPED.format("spring"))
        return super().spring(prop, **kw)


DRAWS = (Path, ExprPath, LinearPath, MappedPath, PathSwitch, ParametricCurve, SampledCurve, Glyph)


class Tracker(Node):
    """A value tracker (C3 AD6): no geometry, one property `value` (the second
    component a complex value's imaginary part), which other expressions read."""

    KIND = fb.NodeKind.Tracker
    value = Prop(P.Value, 2)
    # Whether an animation of one that goes by something ends that; else it goes by it again after, as a paint does.
    takes_over = True

    def planned(self, *, site=None) -> None:
        """The build's plan of names gives its two numbers, over the whole scene (package.fbs Names): a `Name` or a
        `NamePlace` handed to `Scene.place_names` has to hold it."""
        if self._clips:
            raise ValueError("a planned tracker takes nothing else on its timeline")
        self._clips.append(Clip(type(self).value, None, "planned", site=site_of(site)))

    # True of one that holds a constant which only the compile can find, and that nothing
    # moves: what reads it is not bound to it, and an animation of that stays where it ends.
    found_at_build = False


@dataclass(frozen=True)
class NamePlace:
    """What a name leads to (package.fbs NamePlace): a point of `node` in the node's own space, or `node` alone, on whose
    surfaces the build finds one; or `at`, a tracker of x and y in the frame, with `there`, a tracker above 0 where that
    can be seen. `copy`: of a `Copies` node the row whose copy is meant, else all of them. The build writes the trackers
    `end` and `seen`."""

    end: Tracker
    seen: Tracker
    node: Node | None = None
    point: tuple | None = None
    at: Tracker | None = None
    there: Tracker | None = None
    copy: int | None = None


@dataclass(frozen=True)
class Name:
    """A name (package.fbs Name): the node that draws its words, where the build puts the middle of them (`at`), which
    side they run to and how much they show (`show`), and what it leads to."""

    words: Node
    at: Tracker
    show: Tracker
    places: tuple


@dataclass(frozen=True)
class Names:
    """Names that the build places clear of each other and of `around` (package.fbs Names). `stand`: "margins", "beside"
    or "on"; `area`: x and y of its lowest and highest corner."""

    names: tuple
    area: tuple
    around: tuple = ()
    stand: str = "margins"
    keeps_hidden: bool = False
    gap: float = .14
    buff: float = .35
    fade: float = .3
    site: tuple = ("<unknown>", 0)

    STANDS = {"margins": fb.NameStand.Margins, "beside": fb.NameStand.Beside, "on": fb.NameStand.On}

    def trackers(self):
        """Those that the build writes."""
        return [t for n in self.names for t in (n.at, n.show, *(x for p in n.places for x in (p.end, p.seen)))]


class _Container(Node):
    """What a flex and a grid container share: their members as `layout_members` names
    them, the base set at construction or by `set_layout`."""

    TABLE = ""

    def set_layout(self, **members) -> _Container:
        """Sets base members of the container (package.fbs FlexContainer or
        GridContainer), each as `layout_members` takes it; None makes an optional member
        absent. Returns self."""
        for name, v in layout_members(self.TABLE, members, self).items():
            setattr(self, name, v)
        return self


class Flex(_Container):
    """A flex container: its children are its items, laid out at build. `width` and
    `height` are its own border box in frame units (None: sized to its items)."""

    KIND = fb.NodeKind.FlexContainer
    TABLE = "FlexContainer"
    DIRECTIONS = {"row": fb.FlexDirection.Row, "column": fb.FlexDirection.Column}
    ALIGN = {"start": 0, "center": 1, "end": 2, "stretch": 3, "baseline": 4}
    JUSTIFY = {"start": 0, "center": 1, "end": 2, "space_between": 3, "space_around": 4, "space_evenly": 5}

    def __init__(self, *children: Node, direction: str = "row", wrap: bool = False, align: str = "start",
                 justify: str = "start", gap=0.0, padding=0.0, width=None, height=None, **kw):
        # Checked before the children are adopted, so a refused keyword leaves them free.
        members = layout_members(self.TABLE, dict(direction=direction, wrap=wrap, align=align, justify=justify,
                                                  gap=gap, padding=padding, width=width, height=height), self)
        super().__init__(*children, **kw)
        for name, v in members.items():
            setattr(self, name, v)


TRACK_SIZING = {"auto": 0, "fixed": 1, "fraction": 2, "min_content": 3, "max_content": 4}


@dataclass(frozen=True)
class GridTrack:
    """A grid track (package.fbs GridTrack): `sizing` "auto", "fixed" (`value` in frame
    units), "fraction" (`value` in fr), "min_content" or "max_content" (`value` unread)."""

    sizing: str = "auto"
    value: float = 0.0

    def __post_init__(self):
        if self.sizing not in TRACK_SIZING:
            raise ValueError(f"GridTrack.sizing is one of {', '.join(TRACK_SIZING)}, not {self.sizing!r}")
        v = float(self.value)  # bounded only where the sizing reads it
        if self.sizing == "fixed" and not (math.isfinite(v) and v >= 0):
            raise ValueError(f"GridTrack.value of a fixed track is a length, finite and >= 0, not {v}")
        if self.sizing == "fraction" and not (math.isfinite(v) and v > 0):
            raise ValueError(f"GridTrack.value of a fraction track is finite and > 0, not {v}")
        object.__setattr__(self, "value", v)


class Grid(_Container):
    """A grid container, children placed row-major unless they state a place. `width`,
    `height` and `padding` are frame units (None: absent); `column_tracks` and
    `row_tracks` are GridTracks (None: `columns`, `rows` tracks of auto); `areas` one
    string per row, CSS's grid-template-areas; `align` and `justify_items` as Flex's
    align (None: the schema's default, stretch, which is CSS's `normal`)."""

    KIND = fb.NodeKind.GridContainer
    TABLE = "GridContainer"

    def __init__(self, *children: Node, columns: int, rows: int = 0, column_gap=0.0, row_gap=0.0, width=None,
                 height=None, padding=None, column_tracks=None, row_tracks=None, areas=None, align=None,
                 justify_items=None, **kw):
        # Checked before the children are adopted, so a refused keyword leaves them free.
        aligned = {k: v for k, v in (("align", align), ("justify_items", justify_items)) if v is not None}
        members = layout_members(self.TABLE, dict(columns=columns, rows=rows, column_gap=column_gap,
                                                  row_gap=row_gap, width=width, height=height, padding=padding,
                                                  column_tracks=column_tracks, row_tracks=row_tracks, areas=areas,
                                                  **aligned), self)
        super().__init__(*children, **kw)
        self.align = self.justify_items = None  # unwritten: the schema's default, stretch (CSS's `normal`)
        for name, v in members.items():
            setattr(self, name, v)


ITEM_ALIGN = {"auto": 0, "start": 1, "center": 2, "end": 3, "stretch": 4, "baseline": 5}


def _named(table: dict):
    def to(v, what):
        if v not in table:
            raise ValueError(f"{what} is one of {', '.join(table)}, not {v!r}")
        return table[v]
    return to


def _integer(lo: int, hi: int):
    def to(v, what):
        if isinstance(v, Expr) and v.type != fb.ExprType.Bool:
            # A number expression's guarded conversion: a whole constant reads, a varying one raises
            # TIME_VARYING_READ at the author's line.
            try:
                v = operator.index(v)
            except TypeError as e:
                raise TypeError(f"{what} is a whole number: {e}") from None
        elif isinstance(v, bool) or not isinstance(v, (int, np.integer)):
            raise TypeError(f"{what} is a whole number, not {type(v).__name__}")
        if not lo <= int(v) <= hi:
            raise ValueError(f"{what} is in [{lo}, {hi}], not {v}")
        return int(v)
    return to


def _length(v, what):
    """A Value of one component, as Flex.gap: a number or an Expr. Never FROM_CURRENT, which is a
    clip's start (valid only as Tween.from)."""
    if isinstance(v, FromCurrent):
        raise TypeError(f"{what}: FROM_CURRENT is a clip's start, never a layout value")
    return coerce(v, 1, what)


def _string(v, what):
    if not isinstance(v, str):
        raise TypeError(f"{what} is a str, not {type(v).__name__}")
    return v


def _strings(v, what):
    if isinstance(v, (str, bytes)):
        raise TypeError(f"{what} is a sequence of str, one per row, not one str")
    return tuple(_string(x, f"{what}[{i}]") for i, x in enumerate(v))


def _tracks(v, what):
    if isinstance(v, GridTrack):
        raise TypeError(f"{what} is a sequence of GridTrack, not one")
    out = tuple(v)
    for i, t in enumerate(out):
        if not isinstance(t, GridTrack):
            raise TypeError(f"{what}[{i}] is a GridTrack, not {type(t).__name__}")
    return out


_U32, _I32 = (0, 2**32 - 1), (-(2**31), 2**31 - 1)


def _BOOL(v, what):
    if isinstance(v, Expr) and v.type == fb.ExprType.Bool:
        return bool(v)  # the guarded conversion: TIME_VARYING_READ for a varying one, at the author's line
    if not isinstance(v, (bool, np.bool_)):
        raise TypeError(f"{what} is a bool, not {type(v).__name__}")
    return bool(v)


_AREA_NAME = re.compile(r"[A-Za-z_][A-Za-z0-9_-]*")


def _area(v, what):
    """A grid area's name (package.fbs LayoutItem.area): a letter or `_`, then letters, digits,
    `_` and `-` (ASCII). Never empty, which the package could not tell from absent."""
    v = _string(v, what)
    if not _AREA_NAME.fullmatch(v):
        raise ValueError(f"{what} is a name: a letter or _, then letters, digits, _ and - (ASCII), not {v!r}")
    return v


def _share(v, what):
    """An item's growth or shrink (CSS flex-grow, flex-shrink): finite and >= 0, as the build bounds it."""
    v = float(v)
    if not (math.isfinite(v) and v >= 0):
        raise ValueError(f"{what} is finite and >= 0, not {v}")
    return v


# Each state table's members, in field order: name -> (what the package holds: "scalar", "value"
# (a Value union), "tracks", "strings" or "string"; the coercion; whether None makes it absent).
# The names are the schema's fields; `field_id` takes each one's id from schema_fb.
LAYOUT_TABLES: dict[str, dict[str, tuple]] = {
    "FlexContainer": {
        "direction": ("scalar", _named(Flex.DIRECTIONS), False), "wrap": ("scalar", _BOOL, False),
        "align": ("scalar", _named(Flex.ALIGN), False), "justify": ("scalar", _named(Flex.JUSTIFY), False),
        "gap": ("value", _length, False), "padding": ("value", _length, False),
        "width": ("value", _length, True), "height": ("value", _length, True),
    },
    "GridContainer": {
        "columns": ("scalar", _integer(*_U32), False), "rows": ("scalar", _integer(*_U32), False),
        "column_gap": ("value", _length, False), "row_gap": ("value", _length, False),
        "width": ("value", _length, True), "height": ("value", _length, True), "padding": ("value", _length, True),
        "column_tracks": ("tracks", _tracks, True), "row_tracks": ("tracks", _tracks, True),
        "areas": ("strings", _strings, True),
        "align": ("scalar", _named(Flex.ALIGN), False), "justify_items": ("scalar", _named(Flex.ALIGN), False),
    },
    "LayoutItem": {
        "in_flow": ("scalar", _BOOL, False), "order": ("scalar", _integer(*_I32), False),
        "grow": ("scalar", _share, False), "shrink": ("scalar", _share, False), "basis": ("value", _length, True),
        "align_self": ("scalar", _named(ITEM_ALIGN), False), "justify_self": ("scalar", _named(ITEM_ALIGN), False),
        "area": ("string", _area, True), "column": ("scalar", _integer(*_U32), False),
        "row": ("scalar", _integer(*_U32), False), "column_span": ("scalar", _integer(1, _U32[1]), False),
        "row_span": ("scalar", _integer(1, _U32[1]), False),
        "width": ("value", _length, True), "height": ("value", _length, True),
    },
}


def layout_members(table: str, members: dict, node: Node, *, pose: bool = False) -> dict:
    """`members` of `table` ("FlexContainer", "GridContainer" or "LayoutItem") as a package
    stores them, for `node`: enums by their names as the constructors take them
    (`direction="column"`, `align_self="center"`), lengths as Flex.gap (a number or an
    Expr), whole numbers, strings, GridTracks; None for a member that may be absent
    (`width`, `basis`, `area`, the tracks, ...), and in a pose's set (`pose`) for any Value
    member (`gap=None` too). An unknown member, a value of the wrong kind, FROM_CURRENT,
    and a LayoutItem width or height on a container (which has its own) raise."""
    spec = LAYOUT_TABLES[table]
    kind = type(node).__name__
    out = {}
    for name, v in members.items():
        if name not in spec:
            raise ValueError(f"{kind}: {table} has no member {name!r} (its members: {', '.join(spec)})")
        kind_of, to, optional = spec[name]
        optional = optional or (pose and kind_of == "value")
        what = f"{kind} {table}.{name}"
        if v is None and not optional:
            raise ValueError(f"{what} cannot be absent")
        if table == "LayoutItem" and name in ("width", "height") and v is not None and isinstance(node, _Container):
            raise ValueError(f"{what}: {kind} is a container, whose own {name} is {kind}.{name}")
        out[name] = None if v is None else to(v, what)
    return out


class _SlotRecorder:
    """A stand-in builder: any method records its first argument, the slot (the field id)
    a generated Add<Field> passes."""

    slot: int

    def __getattr__(self, name):
        def record(slot, *_):
            self.slot = slot
        return record


def _camel(member: str) -> str:
    """A schema field's name as the generated module spells it (`column_tracks`: ColumnTracks)."""
    return "".join(w.capitalize() for w in member.split("_"))


@functools.cache
def field_id(table: str, member: str) -> int:
    """The schema's field id of `table`'s `member`, from the generated module: the slot
    `<table>Add<Member>` writes (a union member's is its value's id, as LayoutSet.fields
    names it). Nothing parses the schema."""
    add = getattr(fb, f"{table}Add{_camel(member)}")
    r = _SlotRecorder()
    add(r, 0)
    return r.slot


# Counts the avoidance statements `Node.set_avoid` has made on any node: a read kept while it is
# the same (the play form's script state, `ScriptState.answer`) knows which objects the build places.
AVOIDS = [0]


@dataclass(frozen=True, eq=False)
class Avoid:
    """What a node states of its placement by avoidance (package.fbs Avoid; C3 V8), as
    `Node.set_avoid` makes it: `candidates`, ((x, y), ...) floats in order of preference;
    `obstacles`, the nodes it keeps clear of; `clearance`, the margin in frame units."""

    candidates: tuple
    obstacles: tuple
    clearance: float


@dataclass(frozen=True, eq=False)
class LayoutPose:
    """A declared key pose of a container and its span (package.fbs LayoutPose; C3 Z6), as
    `Scene.layout_pose` makes it: from the solved end of `during` on, each node of `sets`
    (the container, or one of its children) has the members given set; with positive
    length `during` is the span the moved nodes travel over, shaped by `rate` (None:
    linear). `sets` is ((node, table, ((member, value), ...)), ...), the members in field
    order. A re-choice (`Scene.rechoice`) has no sets, and its `container` is the node
    that avoids, which the build places again at the pose."""

    container: Node
    during: object  # timing.Interval
    rate: Expr | None
    sets: tuple
    site: tuple


@dataclass(frozen=True)
class ColorBy:
    """A surface's colour by the number at each of its points (package.fbs `ColorBy`), in place of `base_color`."""

    # "x", "y", "z" (its own, before its transform); "vertex", a mesh's `values`; "formula", the fourth component of a function's
    value: str
    stops: tuple[tuple[tuple[float, float, float], float], ...]  # (sRGB-encoded colour, place 0 to 1), places rising
    range: tuple[float, float] | None = None  # what places 0 and 1 mean; None: the build's, one for the scene


@dataclass(frozen=True)
class SurfaceLines:
    """Thin lines on a function's surface (package.fbs `SurfaceLines`): `u` lines of constant u and `v` of constant v,
    evenly spaced with the ends of the range among them."""

    u: int
    v: int
    color: tuple[float, float, float] = (1.0, 1.0, 1.0)  # sRGB-encoded
    opacity: float = 1.0
    width: float = 0.01  # frame units, as a stroke's


@dataclass(frozen=True)
class ClearBody:
    """The inside of a clear solid, which light goes through, bent (package.fbs `ClearBody`): its surface's `base_color` is what white
    light has become after `depth`, and `roughness` that of its faces."""

    ior: float = 1.5     # glass; air is 1, a bubble in another
    depth: float = 0.0   # in the scene's units; 0: a mesh's own mean thickness
    thin: bool = False   # one sheet stands for a wall with two faces
    own: bool = False    # `depth` is a function's own mean thickness, by its own numbers: the package has it as large as its node makes it


class Surface(Node):
    """A lit surface: `fn(u, v) -> (x, y, z)` traced to ExprIR over a grid of `samples`
    (grid vertices along u and along v, at least 2 each way: `samples - 1` faces, which is
    what Manim's `Surface(resolution=)` and the SDK's `ParametricSurface(resolution=)`
    count), or a mesh (positions n x 3, indices m x 3) as a resource. `resolution=` is
    taken as `samples=` with a warning (SURFACE_RESOLUTION_KEYWORD): that name counts faces
    everywhere else. `samples="auto"`: triangles by the picture, as many in each frame as it shows of the surface, none of
    whose edges is over a quarter of a pixel off it as far as triangles of 4 pixels go, or with "fast" of 8. A mesh keeps the
    triangles it has.

    A function's surface is shaded by the derivatives of its function, `fn(u, v) -> (x, y, z)`, which returns a fourth number
    where a `color_by` of "formula" colours it by that. A mesh is shaded flat, a
    normal for each triangle, unless it brings `normals=` (one for each position, as an imported
    model has them) or `normals="smooth"`, which has them computed: an edge is shaded as round where its
    two sides turn by at most `crease` radians, 30 degrees unless stated, and stays sharp beyond
    ("flat" is what a mesh without any is). A mesh keeps its shape: what should bend or grow over time is a
    function that reads time() or a tracker.

    `double_sided`: both its sides are drawn, else the front of its triangles alone. `shuts`: they shut a space in, facing
    out, so where that isn't set, a frame whose camera is in the box round it draws both sides. A surface that is a side of
    something has `closed_box`, the box round the whole in its own space: the lowest corner's numbers, then the highest's.

    `casts_shadows` False: it keeps no light out, a lamp's or the sky's. It is seen, and lit, as any other, and what falls
    on it it sends on to what stands about it.
    `lights_others`: how much its emission lights other things, over what is seen of it. 0 (or False): it is only seen. So it is
    too in a scene whose lights all throw no shadows (GLOW_LIGHTS_NOTHING): where one of them throws some, or none is stated, it lights others.

    `maps`: the images on it (SurfaceMap), in the order of SURFACE_MAPS, each on an ImagePaint that is in the scene, as a
    child of the surface is. A mesh lies them by `uvs`, two numbers for each position, v upwards, or by `uvs2`; a normal's
    image needs `tangents`, four numbers each (resources.fbs), which are worked out from the coordinates where none come.
    `cut`: beside a map "cut", the alpha under which there is a hole.

    `colors`: of a mesh, linear r, g, b, or r, g, b and opacity, for each position, between which the triangles mix. They
    multiply `base_color`, and the opacity the surface's own, unless that is 1. `values`: a number for each position, which
    a `color_by` of "vertex" colours it by.

    `color_scale`: the `ColorScale` (core/scales.py) that gives the colours of the numbers of `color_by`, in place of its own.
    With `holes` some of a mesh's `values` may be none (nan), for a scale that has a colour for that.

    `trim_start` and `trim_end`: of a function's surface with `lines`, which share of the u range that the lines are counted
    over its own `u_range` is. Create sets them as it uncovers the surface, so that the lines stay where they are.

    `clear`: it is a clear solid, seen through its bending faces (ClearBody); it then has one colour and nothing on it.

    `shader`: a `Shader` of a surface's material (`core/shaders.py`), which many surfaces may share. It gives the surface
    all of its look; `base_color` is then the one colour that the light sent back onto its neighbours has."""

    KIND = fb.NodeKind.Surface
    NAMES = ("maps", "shader", "color_scale", "inside")
    maps: tuple[SurfaceMap, ...] = ()
    shader: Node | None = None
    color_scale: Node | None = None
    cut = 0.0
    by_picture = ""  # "auto" or "fast": a function's surface has its triangles by the picture, and `samples` is for who can't draw such
    closed_box: tuple = ()
    sides_stated = False  # the author said how many sides it has: no look of it changes that
    # Where what its source puts at x, y, z goes, in its own space (package.fbs Surface.bend): three expressions of param(0) to
    # param(2). A mesh has it where its points are a `shape`'s.
    bend: tuple = ()
    rounder = None  # of a round thing: how it is cut finer where the camera comes near it (three_d/roundness.py)
    whole = None  # a function's components from before it was drawn on bit by bit: what the default lamps are fitted to
    uvs = uvs2 = tangents = values = colors = None  # of a mesh, flat arrays
    mathematics = None  # "formula", drawn from a function, or "body", one of the SDK's plain ones: a ball, an axis, an arrow (`lighting.clean_mathematics`)
    # Of a mesh whose points are data over time (`core/shapes.py`): its record, and which of its values `color_by` "vertex" is.
    # `mesh` and the rest then are its first moment's.
    shape = shape_value = None
    bent = None  # of one that a rig bends (`core/rigs.py`)
    sample_time = Prop(P.SampleTime, 1)  # and the seconds along its samples
    base_color = Prop(P.BaseColor, 3)
    metalness = Prop(P.Metalness, 1)
    roughness = Prop(P.Roughness, 1)
    emission = Prop(P.Emission, 3)
    cut_color = Prop(P.CutColor, 3)  # linear, of its cut faces where it is a `body`
    body = False  # it bounds a body, whose cut faces are filled (package.fbs Surface.body)
    # Whether it does, for one of which the package says so only where something cuts it (`says_body`): True, False, or what
    # is asked then (`meshes.BoundsBody`).
    closed: bool | Callable = False
    skin = None  # what it bounds a body together with (`bodies.Skin`)
    inside: Node | None = None  # what the body is made of below it (`core/shaders.py` Inside)
    # How its points lie in the body as it was made, in metres (`bodies.at_rest`): a solid's `made`, its place, turn and size by its
    # constructor, of which one that is part of another (`inner`) counts all and any other the size alone; or `rest`, a matrix.
    made: tuple | None = None
    inner = False
    rest = None
    color_by_share = Prop(P.ColorByShare, 1)  # of its colour, what `color_by` gives; the rest is `base_color`
    trim_start = Prop(P.TrimStart, 1)
    trim_end = Prop(P.TrimEnd, 1)
    specular = Prop(P.Specular, 1)  # how much white gloss it has: 1 that of paint, glass or skin; a metal has its own
    coat = Prop(P.Coat, 1)  # how much of it lies under a clear coat
    coat_roughness = Prop(P.CoatRoughness, 1)
    anisotropy = Prop(P.Anisotropy, 1)  # how far its gloss is drawn out one way: along the way u grows, or
    anisotropy_turn = Prop(P.AnisotropyTurn, 1)  # turned by so much from there towards v
    sheen = Prop(P.Sheen, 3)  # the soft rim of fibres that stand off it, linear
    sheen_roughness = Prop(P.SheenRoughness, 1)
    strand, scale_tilt = _Later(), _Later()

    def __init__(self, fn: Callable | None = None, *children: Node, u_range=(0.0, 1.0), v_range=(0.0, 1.0),
                 samples=None, positions=None, indices=None, normals=None, crease: float | None = None,
                 mesh: tuple | None = None, double_sided: bool = False, shuts: bool = False, color_by: ColorBy | None = None,
                 lines: SurfaceLines | None = None, casts_shadows: bool = True, lights_others: float = 1, resolution=None, uvs=None, uvs2=None,
                 tangents=None, values=None, colors=None, holes: bool = False, clear: ClearBody | None = None, **kw):
        if resolution is not None:
            if samples is not None:
                raise TypeError("Surface: give samples= (grid vertices along u and v) alone; resolution= is its "
                                "old name")
            samples = resolution
            _warn_resolution_keyword(f"Surface(resolution={resolution!r})")
        super().__init__(*children, **kw)
        self.double_sided, self.shuts = bool(double_sided), bool(shuts)
        self.color_by = color_by
        self.lines = lines
        self.casts_shadows = bool(casts_shadows)
        self.lights_others = thrown(lights_others)
        self.clear = clear
        if mesh is not None:  # checked by its maker, and shared: many surfaces hold the same three arrays
            self.mesh, self.uvs, self.uvs2, self.tangents = mesh, uvs, uvs2, tangents
        elif fn is not None:
            if any(v is not None for v in (uvs, uvs2, tangents)):
                raise TypeError("Surface: uvs= and tangents= belong to a mesh; a function's surface has its own u and v")
            if values is not None or colors is not None:
                raise TypeError("Surface: values= and colors= belong to a mesh; a function's surface is coloured by color_by=")
            if normals is not None or crease is not None or positions is not None or indices is not None:
                raise TypeError("Surface: normals= and crease= belong to a mesh (positions=, indices=); a function's "
                                "surface is shaded by its derivatives, and is one or the other")
            self.components, self.mathematics = trace(fn, 2), "formula"
            if len(self.components) != (4 if color_by is not None and color_by.value == "formula" else 3):
                raise ValueError("a surface has 3 components, and a fourth, the number its colour follows, with a color_by of \"formula\"")
            self.u_range = (float(u_range[0]), float(u_range[1]))
            self.v_range = (float(v_range[0]), float(v_range[1]))
            self.by_picture = _by_picture(samples)
            self.samples = BY_PICTURE if self.by_picture else surface_counts((32, 32) if samples is None else samples, 2, "samples")
            self.mesh = None
        else:
            if positions is None or indices is None:
                raise TypeError("Surface: a function fn(u, v), or a mesh as positions= and indices=")
            if isinstance(normals, str) and normals not in ("smooth", "flat"):
                raise ValueError(f'Surface(normals={normals!r}): "smooth", "flat", or one normal for each position')
            smooth = isinstance(normals, str) and normals == "smooth"
            if crease is not None and not smooth:
                raise TypeError('Surface: crease= is how sharp an edge normals="smooth" still shades as round: write both')
            points = meshes.numbers(positions, "positions", 3, "x, y, z for each position")
            corners = meshes.triangles(indices, len(points))
            n = np.zeros(0)  # none: flat
            skin = [None if a is None else meshes.per_vertex(a, what, each, len(points), holes and what == "values")
                    for a, what, each in ((uvs, "uvs", 2), (uvs2, "uvs2", 2), (tangents, "tangents", 4),
                                          (None if values is None else np.reshape(values, (-1, 1)), "values", 1),
                                          (colors, "colors", 4 if np.shape(colors)[-1:] == (4,) else 3))]
            if normals is not None and not isinstance(normals, str):
                n = meshes.author_normals(normals, points, corners)
            elif smooth:
                points, corners, n, source = meshes.smoothed(points, corners, meshes.crease_angle(crease))
                skin = [None if a is None else a[source] for a in skin]
            self.mesh = (points.reshape(-1), corners.reshape(-1), n.reshape(-1))
            self.uvs, self.uvs2, self.tangents, self.values, self.colors = (None if a is None else a.reshape(-1) for a in skin)
            for a in (*self.mesh, self.uvs, self.uvs2, self.tangents, self.values, self.colors):
                for of in (a, getattr(a, "base", None)):  # so that a compile and a copy share it (`Scene._copied`)
                    if isinstance(of, np.ndarray):
                        of.flags.writeable = False

    def alone(self) -> bool:
        """Whether it bounds a body by itself."""
        return self.body or bool(self.closed() if callable(self.closed) else self.closed)

    def bounds_body(self) -> bool:
        """Whether it bounds a body, by itself or with those beside it: the face where it is cut is filled."""
        if self.skin is None or self.alone():
            return self.alone()
        from . import bodies

        return bodies.of(self) is not None

    def made_inside(self, of) -> None:
        """Says what its body is made of inside, an `Inside`, in the place of a colour stated for its cut faces."""
        self.inside = of
        self._props.pop(P.CutColor, None)

    def says_body(self) -> bool:
        """Whether the package says so: of what a Cutter acts on, and of what says what it is made of inside. The bytes of
        a scene without either stay what they are, and nothing is asked of its meshes."""
        if self.body:
            return True
        if not self.closed:
            return False
        n = self
        while n is not None and not n.cut_by:
            n = n.parent
        return (n is not None or P.CutColor in self._props or self.inside is not None) and self.alone()

    @property
    def resolution(self) -> tuple[int, int]:
        """The old name of `samples`, read and written as it, with the warning on a write."""
        return self.samples

    @resolution.setter
    def resolution(self, value) -> None:
        written = f"surface.resolution = {value!r}"
        _warn_resolution_keyword(written)
        self.by_picture = _by_picture(value)
        self.samples = BY_PICTURE if self.by_picture else surface_counts(value, 2, "samples", written=written)


# The grid of a surface with triangles by the picture where a picture is drawn without them.
BY_PICTURE = (129, 129)


def _by_picture(samples) -> str:
    return samples if isinstance(samples, str) and samples in ("auto", "fast") else ""


class SurfaceKeywordWarning(UserWarning):
    """SURFACE_RESOLUTION_KEYWORD (a registered warning code, cpp/ir/diagnostics/), at the
    author's line."""

    def __init__(self, message: str):
        self.code, self.text = "SURFACE_RESOLUTION_KEYWORD", message
        super().__init__(message)  # the args rebuild it (`type(w)(*w.args)`, as pytest-xdist does)

    def __str__(self) -> str:
        return f"{self.code}: {self.text}"


def _warn_resolution_keyword(written: str) -> None:
    from palladion.ir.diagnostics import registry, warn_at

    file, line = call_site()
    fix = registry()["SURFACE_RESOLUTION_KEYWORD"].fix
    warn_at(SurfaceKeywordWarning(
        f"{written} on the core node counts samples (grid vertices), not Manim's faces. "
        f"Fix: {fix}"), file, line)


def surface_counts(value, least: int, keyword: str, *, written: str | None = None) -> tuple[int, int]:
    """`value` (a whole number, or a pair of them: along u, along v) as two counts of at least
    `least`, else SURFACE_RESOLUTION_INVALID at the author's line, naming `keyword` as
    `written` (the call as the author wrote it) has it."""
    from palladion.ir.diagnostics import DiagnosticError

    written = written or f"Surface({keyword}={value!r})"
    unit = "faces" if least == 1 else "samples"
    pair = (value, value) if isinstance(value, (int, np.integer)) and not isinstance(value, bool) else value
    try:
        nu, nv = pair
    except (TypeError, ValueError):
        nu = nv = None
    for n in (nu, nv):
        if isinstance(n, bool) or not isinstance(n, (int, np.integer)):
            file, line = call_site()
            raise DiagnosticError("SURFACE_RESOLUTION_INVALID", f"{written}: {keyword} is a whole number of {unit}, "
                                  f"a pair of them along u and v, or \"auto\" or \"fast\", not {value!r}.", file, line)
    short = [(name, int(n)) for name, n in (("u", nu), ("v", nv)) if n < least]
    if short:  # the count it names raises every short one, so it builds as written
        file, line = call_site()
        fixed = tuple(max(int(n), least) for n in (nu, nv))
        where = " and ".join(f"{n} {unit} along {name}" for name, n in short)
        manim = (" Manim's Surface draws nothing with no face along a direction, and here a surface has at "
                 "least one each way: give it one, or leave the surface out of the scene."
                 if least == 1 and any(n == 0 for _, n in short) else "")
        raise DiagnosticError("SURFACE_RESOLUTION_INVALID", f"{written}: {where}, and a surface has at least "
                              f"{least} each way: write {keyword}=({fixed[0]}, {fixed[1]}).{manim}", file, line)
    return int(nu), int(nv)


@dataclass(frozen=True)
class Upright:
    """What the build finds which way is up by, in the picture of a camera near straight above or below what it looks at
    (package.fbs Upright): the trackers of its azimuth and elevation, of the azimuth its author stated last and of whether
    its angles are the author's own, the one that holds the roll that follows, and what stands in for the table that this
    is read from."""
    azimuth: Tracker
    elevation: Tracker
    home: Tracker
    said: Tracker
    lean: Tracker
    table: SampledTable
    roll: Tracker | None = None  # what its author rolls it by

    def nodes(self) -> tuple:
        return tuple(n for n in (self.azimuth, self.elevation, self.home, self.said, self.roll, self.lean) if n is not None)


class Camera(Node):
    KIND = fb.NodeKind.Camera
    vertical_fov = Prop(P.VerticalFov, 1)
    ortho_height = Prop(P.OrthoHeight, 1)
    near = Prop(P.NearClip, 1)
    far = Prop(P.FarClip, 1)
    exposure = Prop(P.ExposureEv100, 1)
    # The lens, for layers in the world: what is `focus_distance` ahead is sharp, `aperture` how wide it opens, `lens_shift`
    # how far it slides the picture. The frame's units are true `frame_distance` ahead.
    focus_distance = Prop(P.FocusDistance, 1)
    aperture = Prop(P.Aperture, 1)
    lens_shift = Prop(P.LensShift, 2)
    frame_distance = 20.0
    upright: Upright | None = None

    # How far a camera in perspective sees that is not told: to its depths, which are kept as ratios, no more than any end is
    # (n / far is lost beside 1), and a sky's picture stands beyond it, at four times that. An orthographic one keeps them evenly.
    UNENDING = 0.25e12

    def __init__(self, *children: Node, orthographic: bool = False, **kw):
        super().__init__(*children, **kw)
        if not orthographic and "far" not in self.stated_properties():
            self.far = self.UNENDING
        self.projection = fb.Projection.Orthographic if orthographic else fb.Projection.Perspective


@dataclass(frozen=True, eq=False)
class LaidOn:
    """How `on`, a surface, stood as a mark was laid on it, in the space of what holds both: `way` has the columns of its map, three
    numbers each, the last its place (package.fbs LaidOn)."""

    on: Node
    way: tuple[float, ...]


@dataclass(frozen=True, eq=False)
class TakenAlong:
    """From `start` to `end`, points of the timing, a mark goes with the surfaces `on`, by what moves them all: as it moves itself, or as
    `by` does, a mark, or by `way` where that is at one moment (package.fbs TakenAlong)."""

    start: object
    end: object
    on: tuple[Node, ...]
    way: object = None  # a 4 x 4 matrix
    by: Node | None = None


class SurfaceMark(Node):
    """Something painted onto surfaces, which draws nothing itself (package.fbs SurfaceMark). Its picture lies in x and y of its node,
    `size` wide and high about the origin, and what it is painted on faces +z; without a size it has no edge and no picture. It counts
    where z lies from `near` to `far`, whole on what leans by up to `full` radians from +z and not at all from `none` on.

    `on`: the nodes whose surfaces it lies on, with what is below them; None: every surface. `laid_at`: the moment (`timing.TimePoint`)
    from which on it goes along with them; None: the scene's start. `maps` has the image of its colour. What of its look isn't stated
    is plain paint's, or, of one that is `sheer`, that of what is below. `goes_along`: it sticks, and what places it, the rows of a
    Copies, goes along with what it lies on by itself, so nothing is remembered of when it was laid."""

    KIND = fb.NodeKind.SurfaceMark
    NAMES = ("maps", "on")
    SIDES = {"front": fb.MarkSides.Front, "back": fb.MarkSides.Back, "both": fb.MarkSides.Both}
    in_space = True
    base_color = Prop(P.BaseColor, 3)
    metalness = Prop(P.Metalness, 1)
    roughness = Prop(P.Roughness, 1)
    emission = Prop(P.Emission, 3)
    coat = Prop(P.Coat, 1)
    coat_roughness = Prop(P.CoatRoughness, 1)
    maps: tuple[SurfaceMap, ...] = ()
    shader: Node | None = None
    goes_along: bool = False
    by_row: tuple | None = None  # of one that says no place of its own: the line that made it (three_d/marks.py)
    laid_at: object = None
    laid_on: tuple[LaidOn, ...] = ()  # of those that the moment doesn't say
    taken: tuple[TakenAlong, ...] = ()
    # What the words on images and qualities (three_d/images.py) ask of a surface: its picture's places are the mark's own.
    mesh, uvs, sides_stated, color_by, clear = None, (), True, None, None

    def __init__(self, *children: Node, on=None, size=None, near: float = -math.inf, far: float = math.inf, full: float = math.pi / 3,
                 none: float = 4 * math.pi / 9, soft: float = 0.0, sticks: bool = True, sheer: bool = False, sides: str = "front", **kw):
        if sides not in self.SIDES:
            raise ValueError(f"SurfaceMark(sides={sides!r}): one of {', '.join(map(repr, self.SIDES))}")
        super().__init__(*children, **kw)
        self.on = _things("on", on, "SurfaceMark")
        self.size = None if size is None else (float(size[0]), float(size[1]))
        self.near, self.far, self.full, self.none, self.soft = map(float, (near, far, full, none, soft))
        self.sticks, self.sheer, self.sides = bool(sticks), bool(sheer), sides


class Cutter(Node):
    """Takes away what lies inside it from the solids whose nodes name it in `cut_by` (package.fbs Cutter), and draws nothing:
    all with z over 0, or a cube, a ball or a cylinder one unit across about its middle, wherever its node stands."""

    KIND = fb.NodeKind.Cutter
    SHAPES = {"half space": fb.CutterShape.HalfSpace, "box": fb.CutterShape.Box, "ball": fb.CutterShape.Ball,
              "cylinder": fb.CutterShape.Cylinder}

    def __init__(self, shape: str = "half space", *children: Node, **kw):
        if shape not in self.SHAPES:
            raise ValueError(f"Cutter({shape!r}): one of {', '.join(map(repr, self.SHAPES))}")
        super().__init__(*children, **kw)
        self.shape = self.SHAPES[shape]


class CutterPlace(Group):
    """Where a shape stands that cuts others and is not drawn itself: its Cutters lie below it. `mesh` is the shape's, from
    which its object still tells its place and its size."""

    mesh: tuple | None = None
    color_by = None
    sides_stated = False

    @classmethod
    def of(cls, node: Node) -> None:
        """Makes this place of the node of a shape that was drawn: it keeps where it stands and what follows it."""
        kept = {p.pid for p in (Node.translation, Node.rotation, Node.angle, Node.skew, Node.scale, Node.visible)}
        node.__class__ = cls
        node._props = {pid: v for pid, v in node._props.items() if pid in kept}
        for name in _SURFACE_ALONE & vars(node).keys():
            del vars(node)[name]


_SURFACE_ALONE = frozenset(("maps", "cut", "whole", "uvs", "uvs2", "tangents", "values", "colors", "body", "closed", "skin", "double_sided",
                            "shuts", "closed_box", "sides_stated",
                            "color_by", "color_scale", "lines", "casts_shadows", "components", "samples", "u_range", "v_range"))


# What an author calls each kind of light.
LIGHT_KINDS = {"directional": fb.LightKind.Directional, "environment": fb.LightKind.Environment,
               "rectangle": fb.LightKind.Rectangle, "sky": fb.LightKind.Sky, "fill": fb.LightKind.Fill, "ball": fb.LightKind.Ball}
SUN_SIZE = 0.0093  # the real sun's, radians across (package.fbs Light.angular_size)


def window_size(said, called: str) -> tuple[float, float]:
    """How wide and how high a window far away looks, `angular_size=(wide, high)`."""
    try:
        wide, high = (float(v) for v in said)
    except (TypeError, ValueError):
        wide = high = 0.0
    if not (1e-4 <= wide <= 2.8 and 1e-4 <= high <= 2.8):
        raise ValueError(f"{called}(angular_size={said!r}): how wide and high a window far away looks, two numbers of radians up to 2.8, "
                         "`(17 * P.DEGREES, 25 * P.DEGREES)`")
    return wide, high


def thrown(value) -> float:
    """How much of what is seen of its glow a thing throws."""
    out = float(value)
    if not 0 <= out < float("inf"):
        raise ValueError(f"lights_others={value!r}: how much a glow lights other things is 0 or more")
    return out


def _things(what: str, things, of: str = "Light") -> tuple[Node, ...] | None:
    """The nodes that `what` of an `of`, a lamp or a mark, lists: one, or several."""
    if things is None:
        return None
    try:
        nodes = (things,) if isinstance(things, Node) else tuple(things)
    except TypeError:
        nodes = (things,)
    if not nodes:
        raise ValueError(f"{of}({what}=[]) lists nothing: leave it out where it is every thing")
    for n in nodes:
        if not isinstance(n, Node):
            raise TypeError(f"{of}({what}=…) lists nodes, not {type(n).__name__}")
    return tuple(dict.fromkeys(nodes))


def _horizon(over) -> list:
    most = functools.reduce(maximum, over) if any(isinstance(c, Expr) for c in over) else max(over)
    return [c + (most - c) * 2 / 3 for c in over]


class Light(Node):
    """A light, by its `kind`. Its colours are taken as the rest of the SDK's are, `P.BLUE` or "#58C4DD"; three plain
    numbers are linear, and may go beyond 1.

    - "directional": a sun, shining along its local -Z, `illuminance` in lux. `angular_size` is how wide it looks, in
      radians, the real sun's unless stated. Two numbers, `(wide, high)`, make it a window far away, upright, whose shape is
      seen in what is polished.
    - "rectangle": an evenly bright panel of `size=(width, height)` metres, shining along its local -Z, and along +Z too
      with `two_sided=True`; `power` in lumens, the whole panel's. `aim` turns it and finds the power.
    - "ball": a lamp at a place, a ball of `radius` metres (0, a point, unless stated) that shines every way alike; `power`
      in lumens. The larger it is the softer its shadows. With `cone`, in radians, its light is held to a cone about its
      local -Z, so wide from rim to rim, and `softness` is the share of that, from 0 to 1, over which it falls off to the
      rim; the power stays that of the whole ball, of which the cone shuts out the rest. `stands_in` is a node that the
      lamp is in, its bulb or its shade, whose surfaces cast no shadow of this lamp's.
    - "environment": the same light from every side, `color` times `illuminance`; or with a `picture`, the light of a
      photograph of all directions: 16-bit floats of linear light, twice as wide as high, the middle column along +Y, a
      quarter of the picture further right +X, the top row +Z (`P.SkyPicture` reads one from a file). It stands behind the
      scene unless `unseen`. `caps`: what of it its light and its mirror image leave to lamps, each a direction, half an
      angle in radians and the luminance to which what is brighter in it is scaled down.
    - "sky": `color` overhead, `horizon` at the horizon and `ground` from below it, times `illuminance`. Of a blue
      alone it makes a day's sky: not stated, the horizon is two thirds of the way from `color` to a grey as bright as
      its strongest part, so paler and brighter, and the ground is what a grey floor sends back, three tenths of the
      mean of the two. Both follow `color`.
    - "fill": without a `color`, what the scene's surfaces throw back of its lamps' light, as the build measures it, and
      `strength` how many times as much: 1 is what the lamps really give, more a painter's choice. With a `color`, an
      artist's light, the same from every side, which only what is near darkens; nothing is measured beside it unless that
      is stated too. For an evening's blue from outside that still lets a red wall colour the floor, state a sky or an
      environment, `P.Scene(sky="#7fa6e6")`.

    A sun, a rectangle and a ball can be lamps for some things alone, as a stage's or a film's are: with `only`, a node or
    several, it lights those and all that is below them; with `exclude`, everything but those. Its light and its glints
    alike. A thing that the lamp doesn't light stands in nobody's way either: it throws no shadow of this lamp.
    `casts_shadows="all"` has everything throw one, whether or not the lamp lights it, and a list of nodes has those.

    `strength` is of every kind how many times as strong it is as its numbers say: a value of its own, 1 unless set and 0 for
    off, which may change over the film, `lamp.strength = P.stops({0: 0, 2: 1, 6: .3})` or
    `scene.play(lamp.strength.animate.set_value(0))`. One that gives nothing at a frame costs that frame nothing.

    `specular` and `diffuse` multiply, each by itself, what of the light glints and what of it lights the matte part of
    things: 0 takes it away, 1 is the light there is. A lamp with `diffuse=0` only sets glints; one with `specular=0` lights
    a polished thing without a spot on it. Of a sky or an environment `specular` is how bright it is mirrored: a sky with
    both at 0 is seen and lights nothing.

    A scene has one sky or environments, and one fill. `casts_shadows=True`: what a sun or a rectangle lights has
    shadows, on the machines that draw them; False: it has none. Of a sky or an environment: things darken what they
    shut it out from, corners, the ground under a table, a room; without it, it arrives everywhere, but for a scene with
    a fill, where both are darkened. Not stated, no light has shadows today (`lighting.DEFAULT_SHADOWS`,
    `DEFAULT_SKY_SHADOWS`)."""

    KIND = fb.NodeKind.Light
    NAMES = ("stands_in", "only", "exclude", "casters")
    color = LightColor(P.LightColor, 3)
    illuminance = Prop(P.Illuminance, 1)
    power = Prop(P.Power, 1)
    radius = Prop(P.LampRadius, 1)
    cone = Prop(P.ConeAngle, 1)
    softness = Prop(P.ConeSoftness, 1)
    specular = Prop(P.LightSpecular, 1)
    diffuse = Prop(P.LightDiffuse, 1)
    filled = False  # whether the scene fills what this one leaves dark (`lighting.default_lamps`): for the lamps of `P.Lamp`
    horizon = SkySide(P.HorizonColor, _horizon)
    ground = SkySide(P.GroundColor, lambda over: [0.15 * (c + h) for c, h in zip(over, _horizon(over), strict=True)])

    def __init__(self, *children: Node, kind: str = "directional", color=None, size=None, two_sided: bool = False,
                 angular_size: float | tuple[float, float] | None = None, horizon=None, ground=None, casts_shadows=None,
                 picture: np.ndarray | None = None, unseen: bool = False, caps=(),
                 radius=None, cone=None, softness=None, stands_in: Node | None = None, only=None, exclude=None, **kw):
        if kind not in LIGHT_KINDS:
            raise ValueError(f"Light(kind={kind!r}): a light is one of {', '.join(map(repr, LIGHT_KINDS))}")
        lamps = ("directional", "rectangle", "ball")
        listed = casts_shadows is not None and not isinstance(casts_shadows, (bool, np.bool_))
        stated_of = (("size", size is not None, ("rectangle",)), ("two_sided", two_sided, ("rectangle",)),
                ("angular_size", angular_size is not None, ("directional",)), ("horizon", horizon is not None, ("sky",)),
                ("ground", ground is not None, ("sky",)), ("picture", picture is not None, ("environment",)),
                ("casts_shadows", casts_shadows is not None, ("directional", "rectangle", "sky", "environment", "ball")),
                ("only", only is not None, lamps), ("exclude", exclude is not None, lamps), ("a list for casts_shadows", listed, lamps),
                *((what, stated is not None, ("ball",)) for what, stated in (("radius", radius), ("cone", cone), ("softness", softness), ("stands_in", stands_in))))
        for what, stated, kinds in stated_of:
            if stated and kind not in kinds:
                raise TypeError(f"Light(kind={kind!r}): {what} is of a {' or '.join(kinds)} light")
        if kind == "rectangle":
            try:
                size = tuple(float(v) for v in size)
            except TypeError:
                size = ()
            if len(size) != 2 or not all(math.isfinite(v) and v > 0 for v in size):
                raise ValueError('Light(kind="rectangle"): size=(width, height), two finite lengths above 0, in metres')
        if picture is None and (unseen or caps):
            raise TypeError("Light(unseen=, caps=): of a light with a picture")
        if picture is not None and (picture.dtype != np.float16 or picture.ndim != 3 or picture.shape[2] != 3 or
                                    picture.shape[1] != 2 * picture.shape[0] or not picture.size):
            raise ValueError(f"Light(picture=...): 16-bit floats of three colours, twice as wide as high, not {picture.shape} of {picture.dtype}")
        if angular_size is not None and np.ndim(angular_size):
            size = window_size(angular_size, "Light")
            angular_size = 2 * math.sqrt(size[0] * size[1] / math.pi)  # the disc as large, for what knows no other shape
        elif angular_size is not None and not 0 <= angular_size <= math.pi:
            raise ValueError(f"Light(angular_size={angular_size!r}): how wide the sun looks, from 0 to pi radians")
        super().__init__(*children, **kw)
        self.light_kind = LIGHT_KINDS[kind]
        self.angular_size = SUN_SIZE if angular_size is None else float(angular_size)
        self.size = size
        self.two_sided = bool(two_sided)
        self.picture, self.unseen = picture, bool(unseen)
        self.caps = tuple((*map(float, to), float(half), float(level)) for to, half, level in caps)
        if casts_shadows is None:
            from . import lighting

            casts_shadows = kind == "fill" or (lighting.DEFAULT_SKY_SHADOWS if kind in ("sky", "environment") else lighting.DEFAULT_SHADOWS)
        if isinstance(casts_shadows, str) and casts_shadows != "all":
            raise ValueError(f'Light(casts_shadows={casts_shadows!r}): True, False, "all", or the nodes that throw its shadows')
        self.only, self.exclude = _things("only", only), _things("exclude", exclude)
        # The nodes that its shadows are of; none: everything; None: what it lights.
        self.casters: tuple[Node, ...] | None = () if isinstance(casts_shadows, str) else _things("casts_shadows", casts_shadows) if listed else None
        self.casts_shadows = True if listed else bool(casts_shadows)
        self.casts_not: tuple[Node, ...] = ()  # nodes that throw none of its shadow (`default_light`)
        self.stands_in = stands_in
        if radius is not None:
            self.radius = radius
        if cone is not None:
            self.cone = cone
        if softness is not None:
            self.softness = softness
        if color is not None:
            self.color = color
        if horizon is not None:
            self.horizon = horizon
        if ground is not None:
            self.ground = ground

    @property
    def strength(self):
        """How many times as strong it is as its numbers say, a `ValueTracker`."""
        from palladion.mobject.tracker import ValueTracker

        node = self._strength()
        if node is None:
            self.add(node := Tracker(type_name="Strength"))
            node.value = 1.0, 0.0
        if (held := node.__dict__.get("_held")) is None or held.node is not node:  # none yet, or that of the one this is a copy of
            node._held = held = ValueTracker.__new__(ValueTracker)
            super(ValueTracker, held).__init__(node)
        return held

    @strength.setter
    def strength(self, value) -> None:
        held = self.strength
        if value is held:  # `lamp.strength *= 2`, which has changed it
            return
        value = value.value if isinstance(value, type(held)) else value
        if not isinstance(value, Expr) and not (isinstance(value, (int, float, np.integer, np.floating)) and not isinstance(value, bool)
                                                and math.isfinite(value) and value >= 0):
            raise ValueError(f"Light.strength = {value!r}: how many times as strong as its numbers say, 0 or more, or a value that changes")
        held.set_value(value)

    def _strength(self) -> Tracker | None:
        """The node that holds it, once it is asked for."""
        return next((c for c in self.children if isinstance(c, Tracker) and c.type_name == "Strength"), None)

    def written(self, stated: dict) -> dict:
        node = self._strength()
        if node is None:
            return stated
        much = node.base("value")[0]
        if node._clips or isinstance(much, Expr):
            much = node.read("value")
        elif much == 1:
            return stated
        moved = {c.prop.pid for c in self._clips}
        unit = Light.power.pid if self.light_kind in (fb.LightKind.Rectangle, fb.LightKind.Ball) else Light.illuminance.pid
        colors = (Light.color.pid, *((Light.horizon.pid, Light.ground.pid) if self.light_kind == fb.LightKind.Sky else ()))
        # Its clips say what the one is, so the other takes it.
        for pids in ((unit,), () if self.automatic else colors):
            if pids and not moved.intersection(pids):
                return stated | {pid: tuple(v * much for v in stated.get(pid, UNSET[pid])) for pid in pids}
        from palladion.ir.diagnostics import DiagnosticError
        raise DiagnosticError("LIGHT_INVALID", "Light.strength: its own numbers and its colour both change, and strength multiplies one that "
                              "stays: say how it comes and goes by strength alone", *self.site)

    @property
    def automatic(self) -> bool:
        """A fill nobody gave a colour."""
        pid = Light.color.pid
        return self.light_kind == fb.LightKind.Fill and pid not in self._props and not any(
            c.prop.pid == pid for c in self._clips)

    def aim(self, point, *, illuminance: float | None = None) -> Light:
        """Turns a rectangle or a sun to shine at `point`, given as the light's own position is, a rectangle's width
        level. With `illuminance`, a surface at that point which faces the light gets as many lux: a sun's own, or the
        `power` a rectangle needs for it, also in a group that is scaled. Both are worked out for where the light and the
        point stand at this call."""
        from .lighting import aim

        aim(self, point, illuminance)
        return self


DENSITY_KINDS = {"ball": fb.DensityKind.Ball, "halo": fb.DensityKind.Halo, "haze": fb.DensityKind.Haze, "cone": fb.DensityKind.Cone,
                 "shaft": fb.DensityKind.Shaft, "cloud": fb.DensityKind.Cloud, "point": fb.DensityKind.Point, "shader": fb.DensityKind.Shader,
                 "smoke": fb.DensityKind.Gas}


@dataclass(frozen=True)
class CloudLook:
    """What a cloud is like all over (package.fbs CloudOf), in the node's own space: how wide the largest heads on it are, 0 for soft balls;
    over what depth it comes to its whole thickness; the optical depth of a unit of it; how much of what has stopped growing is torn;
    whether it ends flat at z = 0; the wind's angle about +Z; and which place of the noise, 0 to 1. `reach`: points of what an
    author takes for its size; none where nobody knows."""

    heads: float
    edge: float
    thick: float
    ragged: float = 0
    base: bool = False
    wind: float = 0
    seed: tuple[float, float, float] = (0.0, 0.0, 0.0)
    reach: tuple = ()

    # The columns of its table that it takes by their names, a row a ball: the width of each.
    COLUMNS: ClassVar = {"place": 3, "radius": 1, "flat": 1, "heads": 1, "torn": 1, "thin": 1, "streaks": 1, "came": 3, "life": 4, "rises": 3, "spreads": 3, "drawn": 1}



class Density(Node):
    """Light or mist in the air of a 3D scene, which has no surface: light adds its `base_color` to whatever is seen through it,
    and mist (`covers=True`) covers that in its colour. The shape is the unit ball's in the node's own space, so `scale`
    is its radius:

    - "ball": thickest in the middle, softly none at the rim.
    - "halo": the light round a lamp whose radius is `core` of the ball's.
    - "haze": everywhere, always a mist. With a `height` in metres it is as thick at the node's place and below it, and
      thins above, along its local +Z, to 1 / e at that height.
    - "cone": light from a lamp whose radius is `core` at the node's place, along its local +Z to the radius 1 at 1, where it ends
      softly; a beam where `core` is 1.
    - "shaft": light from a window, -1 to 1 along +X and +Y, along +Z to 1; its sides are soft over `core` of that.
    - "shader": what `shader`, a Shader node that draws in space, says that a line of sight meets, within `box`, its lowest
      and its highest corner, or everywhere; at the share `detail` of the picture's size, 1, 0.5 or 0.25.
    - "point": a star, as large and as bright at every distance; what lies under it stands for it in a flat scene.

    - "cloud": a ball of mist for each row of `table`, by the columns that CloudLook names, with the heads and the edges that
      `cloud`, a CloudLook, says. The scene's light falls on it. `detail` as of "shader", and `box` too: where all of it ever is, or
      None, and the engine finds that. Its `age` is how far its life has come: 0 nothing of it yet, 1 full grown, 2 gone.
    - "smoke": what the engine works out of `smoke`, a bakes.Smoke, and of the Vents among its children. It lies in the scene and the node
      where it comes out. `detail` as of "shader".

    `strength` is of a light how much of its colour is added where one looks through its middle, times `opacity`; of a mist
    how many times as thick it is as one that hides `opacity` of what lies behind its middle; of a haze how thick a metre of
    it is, times `opacity`. The colour is taken as a Light's is, and is a luminance in a lit scene;
    `domain=RadiometricDomain.DisplayReferred` makes it the very colour that is shown. A haze of which nobody states a
    colour has the scene's background as it is shown, so that things fade into it."""

    KIND = fb.NodeKind.Density
    NAMES = ("table",)
    base_color = LightColor(P.LightColor, 3)  # as a surface's is named, whose words for a colour and a fade it takes
    strength, age = Prop(P.Strength, 1), Prop(P.Age, 1)
    maps, color_by, color_scale, shader, clear = (), None, None, None, None  # what else a surface's colour may come from
    sample_step = 0  # of smoke, flicks: its run says it (`bakes.settle`)

    def __init__(self, *children: Node, kind: str = "ball", covers: bool = False, core: float | None = None,
                 height: float | None = None, color=None, shader=None, box=None, detail: float = 1, cloud: CloudLook | None = None, table: Node | None = None, smoke=None, **kw):
        if kind not in DENSITY_KINDS:
            raise ValueError(f"Density(kind={kind!r}): it is one of {', '.join(map(repr, DENSITY_KINDS))}")
        for what, stated, of in (("core", core, ("halo", "cone", "shaft")), ("height", height, ("haze",))):
            if stated is None:
                continue
            if kind not in of:
                raise TypeError(f"Density(kind={kind!r}): {what} is of a {' or a '.join(of)}")
            if isinstance(stated, Expr) or not math.isfinite(stated) or stated <= 0:
                raise ValueError(f"Density({what}={stated!r}): a finite number above 0")
            if stated > 1 and kind in ("cone", "shaft"):
                raise ValueError(f"Density(kind={kind!r}, {what}={stated!r}): up to 1")
        super().__init__(*children, **kw)
        self.density_kind, self.covers = DENSITY_KINDS[kind], bool(covers) or kind in ("haze", "cloud", "shader", "smoke")
        self.cloud, self.table, self.smoke = cloud, table, smoke
        self.shader, self.box, self.detail = shader, box, float(detail)
        self.core, self.height = None if core is None else float(core), None if height is None else float(height)
        if color is not None:
            self.base_color = color

    def over(self, background, sky: Light | None = None) -> dict:
        """What is stated of it in a scene with this background, or with this sky's picture behind it: then it is the light that
        comes from just over the horizon, the middle one of all directions, so that no sun counts."""
        from palladion.theme.colors import srgb_to_linear

        if self.of_background and sky is not None:
            half = len(sky.picture) // 2
            low = np.median(np.asarray(sky.picture[half - max(half // 22, 1):half], np.float64), axis=(0, 1))  # 4 degrees
            strength = sky.read("illuminance")
            return {P.LightColor: tuple(strength * sky.read("color", k) * float(low[k]) for k in range(3))} | self._props
        return {P.LightColor: tuple(srgb_to_linear(background))} | self._props if self.of_background else self._props

    @property
    def of_background(self) -> bool:
        return self.density_kind == fb.DensityKind.Haze and P.LightColor not in self._props


def _array(values, dtype, what: str) -> np.ndarray:
    if type(values) is list and not values:  # a path as it is made
        return np.zeros(0, dtype)
    a = meshes.as_array(values, 2)
    if a.dtype.kind not in "iufcmb":  # numbers (of time, too) and bools
        raise TypeError(f"{what}: a numeric array (the package stores numbers, never objects)")
    return np.ascontiguousarray(a, dtype=dtype)


def _text(source) -> str:
    if not isinstance(source, str):
        raise TypeError("text source is a str")
    return source


def _markers(markers) -> tuple[int, ...]:
    """A paragraph's markers: byte offsets, each a uint32, in order (the library refuses one
    that is not a character boundary of the source, naming it)."""
    out = tuple(markers)
    if not all(isinstance(m, int) and not isinstance(m, bool) and 0 <= m < 2**32 for m in out):
        raise TypeError(f"an Equation's markers are byte offsets (non-negative ints), not {out!r}")
    if list(out) != sorted(out):
        raise ValueError(f"an Equation's markers are sorted, and {out!r} is not")
    return out


__all__ = ["Updater", "Node", "Group", "Path", "ExprPath", "LinearPath", "MappedPath", "PathSwitch", "OutlineEnd", "Captured", "DRAWS", "draw", "choice_of", "redrawn", "outline_exprs", "replace_outline_exprs", "Dash", "ParametricCurve", "SampledCurve", "Text",
           "Equation", "TextStyle", "Glyph", "Tracker", "Name", "NamePlace", "Names", "Flex", "Grid", "GridTrack", "LayoutPose", "Surface",
           "SurfaceKeywordWarning", "Camera",
           "Light", "SurfaceLines", "FROM_CURRENT", "Clip", "Prop", "ReadTarget"]
