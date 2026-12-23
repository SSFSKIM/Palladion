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
from collections.abc import Callable, Mapping
from contextvars import ContextVar
from dataclasses import dataclass, replace
from types import FunctionType, MappingProxyType

import numpy as np

from palladion.core import meshes
from palladion.core.properties import UNSET
from palladion.core.timing import site_of
from palladion.expr import Expr, Op, call_site, lift, param, read, trace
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
        node._props[self.pid] = coerce(value, self.components, f"{type(node).__name__}.{self.name}")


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


@dataclass(frozen=True, eq=False)
class ReadTarget:
    """What a Read leaf reads (C3 AD6; package.fbs Read): `node` by identity, a
    channel ("property", "world", "anchor_box", "points_box"), the property id for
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
                 "anchor_box": fb.ReadChannel.AnchorBox, "points_box": fb.ReadChannel.PointsBox}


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


class DeferredClip(Clip):
    """A clip whose `expr` (`rate`, for a tween) is traced at its first read. `made(first)`
    traces it, with `first` in the progress's place when given."""

    def __init__(self, *args, made: Callable | None = None, **kw):
        self._made, self._own = made, {}
        super().__init__(*args, **kw)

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


def _copied_value(v):
    """`v` with its containers and arrays new, nested ones included, and its captured outlines; anything else
    (an Expr, a number, a frozen style, a node it names) shared."""
    if isinstance(v, np.ndarray):
        return v.copy()
    if isinstance(v, list):
        return [_copied_value(x) for x in v]
    if isinstance(v, dict):
        return {k: _copied_value(x) for k, x in v.items()}
    if isinstance(v, set):
        return set(v)
    if isinstance(v, tuple) and type(v) is tuple:
        return tuple(_copied_value(x) for x in v)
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
        copies, ordered = {}, []
        while stack:  # iterative: a deep tree copies without a frame per level
            n, parent = stack.pop()
            c = object.__new__(type(n))
            for k, v in vars(n).items():
                if k not in ("parent", "children", "_clips"):
                    setattr(c, k, _copied_value(v))
            c.key, c.site, c.parent, c.children, c._clips = None, site, parent, [], []
            if keep_clip is not None:
                c._clips = [replace(clip) for clip in n._clips if keep_clip(clip)]
            if parent is None:
                out = c
            else:
                parent.children.append(c)
            stack.extend((ch, c) for ch in reversed(n.children))
            if n.order_by:
                ordered.append(c)
            copies[id(n)] = c
        for c in ordered:  # beside the copy of a node copied with it
            c.order_by = tuple((copies.get(id(o), o), behind) for o, behind in c.order_by)
        return out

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

    def beside(self, node: Node, *, behind: bool = False) -> int:
        """The value of `paint_order` that places the node beside `node`: drawn, with all it holds,
        directly after the whole of `node`, or with `behind` directly before it, wherever that is
        drawn then and whatever either's `z_index`. It keeps its own parents' transform and
        opacity, and is hidden where a parent of `node` is; several beside one node on one side
        are drawn by their own `z_index`. As the base value it holds from the first frame; an
        instant tween changes it at a time, and to 0 puts it back in its own place::

            sword.paint_order = sword.beside(hand)
            sword.tween("paint_order", to=sword.beside(hand, behind=True), during=instant)

        What it may not stand beside (itself, a node it holds or that holds it, one that is
        ordered by it in turn, 3D content) the build refuses by name (`ORDER_INVALID`)."""
        if not isinstance(node, Node):
            raise TypeError(f"a node is drawn beside a Node, not {type(node).__name__}")
        entry = node, bool(behind)
        for k, (o, side) in enumerate(self.order_by, 1):
            if o is node and side is entry[1]:
                return k
        self.order_by = (*self.order_by, entry)
        return len(self.order_by)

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
        what = f"{type(self).__name__}.{prop}"
        if start is None:
            start = p.neutral if additive else FROM_CURRENT
        elif additive and isinstance(start, FromCurrent):
            raise ValueError(f"{what}: an additive tween starts from an offset, not FROM_CURRENT")
        ends = coerce(start, p.components, what), coerce(to, p.components, what)
        kw = {"additive": additive, "release": bool(release), "site": site_of(site)}
        if _DEFER[0]:
            made = None if rate is None else lambda first=None: trace(rate, first=first)[0]
            clip = DeferredClip(p, during, "tween", *ends, made=made, **kw)
        else:
            clip = Clip(p, during, "tween", *ends, rate=None if rate is None else trace(rate)[0], **kw)
        self._clips.append(clip)
        return clip

    def follow(self, prop: str, fn: Callable, *, during, additive: bool = False, release: bool = False,
               site=None) -> Clip:
        """Drives `prop` over `during` by `fn(t)`, t being clip-local seconds, traced."""
        p = self._prop(prop)
        out = trace(fn)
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
        p = self._prop(prop)
        v = self._props.get(p.pid, UNSET[p.pid])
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
        p = self._prop(prop)
        return self._props.get(p.pid)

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

    def drop_clip(self, clip: Clip) -> None:
        """Takes off `clip`, one of the node's own."""
        self._clips = [c for c in self._clips if c is not clip]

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
        return read(ReadTarget(self, "world", P.Translation, int(element), bool(captured), frame))

    def read_box(self, which: str, component: int, *, captured: bool = False, frame: Node | None = None,
                 drawing: int | None = None) -> Expr:
        """Component (0-2 min x, y, z; 3-5 max) of the box over the anchors
        (`which="anchor"`) or every control point (`"points"`) of the node and its
        descendants, in world coordinates, or in `frame`'s (this node or an ancestor). `drawing`: of the outline that
        value of its `choice` shows, and of the node alone."""
        if which not in ("anchor", "points") or not 0 <= component < 6:
            raise ValueError('read_box("anchor" | "points", component 0-5)')
        return read(ReadTarget(self, f"{which}_box", P.Translation, int(component), bool(captured), frame, drawing))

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
            out = trace(fn, arity, first=first)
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
             site=None) -> Clip:
        """Steps `prop` once per frame over `during` by `fn(s)`, which returns the
        property's components from a `StepState`: `s.value` the value at the previous
        frame (the current value on the absolute layer at the clip's start), `s.dt` the
        frame period in seconds, `s.elapsed` the seconds since the clip's start and
        `s.progress` the clip's progress, both at the frame being stepped. The build
        iterates it and bakes one sample per frame; playback is that sample at a frame,
        held for the whole frame on a discrete property (visible, choice), and between
        frames on any other mixed as a tween mixes (a rotation by the shorter arc). Reads in it (`node.read(...)`) are the scene's; marked
        captured, taken at the clip's start.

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
            out = f(StepState(Components(value), dt, elapsed, progress))
            out = tuple(lift(o) for o in out) if isinstance(out, (tuple, list, np.ndarray)) else (lift(out),)
            if len(out) != n:
                raise ValueError(f"{prop}: expected {n} component(s), got {len(out)}")
            value = out
        if updater is not None and not isinstance(updater, Updater):
            raise TypeError(f"{what}: updater is an Updater or None, not {type(updater).__name__}")
        clip = Clip(p, during, "step", expr=value, release=bool(release), site=site_of(site),
                    updater=Updater() if updater is None else updater)
        self._clips.append(clip)
        return clip

    def spring(self, prop: str, *, target, during, stiffness: float, damping: float, mass: float = 1.0,
               release: bool = False, site=None) -> Clip:
        """Follows `target` with spring dynamics over `during`: a stateful domain,
        baked at build. `target` may vary with time."""
        p = self._prop(prop)
        clip = Clip(p, during, "spring", end=coerce(target, p.components, f"{type(self).__name__}.{prop}"),
                    spring=(float(stiffness), float(damping), float(mass)), release=bool(release),
                    site=site_of(site))
        self._clips.append(clip)
        return clip


class Group(Node):
    KIND = fb.NodeKind.Group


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


class Path(_Path2D):
    """A static 2D path: verbs (PathVerb values) and points (n x 2, local units).
    The arrays travel as a resource of the package, not inside the IR."""

    def __init__(self, verbs, points, *children: Node, **kw):
        super().__init__(*children, **kw)
        self.verbs = _array(verbs, np.uint8, "verbs")
        self.points = _array(points, np.float64, "points").reshape(-1)
        if self.points.size % 2:
            raise ValueError("points are (x, y) pairs")


POINTS_TAKEN = {fb.PathVerb.MoveTo: 1, fb.PathVerb.LineTo: 1, fb.PathVerb.QuadTo: 2, fb.PathVerb.CubicTo: 3,
             fb.PathVerb.Close: 0}


def _path_verbs(verbs) -> np.ndarray:
    """Verbs as bytes. Each entry as given, compared in its own type before the narrowing (256 is not MoveTo, 1.99 not
    LineTo): real integral values only, no bool; and the first of them a MoveTo."""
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

    def __init__(self, verbs, terms, *children: Node, pieces: Sequence[int] | None = None, **kw):
        super().__init__(*children, **kw)
        self.verbs = _path_verbs(verbs)
        rows = _points_used(self.verbs)
        self.terms = tuple(self._term(k, rows, *t) for k, t in enumerate(terms))
        if rows and not self.terms:
            raise ValueError(f"the verbs consume {rows} points, and no term gives them")
        self.pieces = None if pieces is None else self._cuts(pieces)

    @staticmethod
    def _term(k: int, rows: int, matrix, values) -> tuple[np.ndarray, tuple[Expr, ...]]:
        m = np.asarray(matrix)
        m = _array(m, np.float32 if m.dtype == np.float32 else np.float64, f"term {k}'s matrix")
        if m.ndim != 2 or m.shape[0] != rows:
            raise ValueError(f"term {k}'s matrix has shape {m.shape}; it has one row for each of the path's {rows} points")
        if not np.all(np.isfinite(m)):
            raise ValueError(f"term {k}'s matrix holds a number that is not finite")
        pairs = [tuple(v) for v in values]
        if len(pairs) != m.shape[1] or any(len(v) != 2 for v in pairs):
            raise ValueError(f"term {k} has {m.shape[1]} columns: give it one (x, y) for each, not {len(pairs)}")
        return m, tuple(lift(c) for v in pairs for c in v)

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


class PathSwitch(_Path2D):
    """One of several drawings in one node (package.fbs PathSwitch): `choice` k from 1 draws `alternates[k - 1]` as if its
    outline were this node's own, under this node's place, paint, trim and dash; 0, the base, draws nothing. Each
    alternate is a Path, ExprPath, LinearPath, ParametricCurve or SampledCurve that stands in no tree: only its outline
    counts. A choice holds for whole frames: set it at instants, or step it (`Node.step`)."""

    def __init__(self, alternates: Sequence[_Path2D], *children: Node, **kw):
        super().__init__(*children, **kw)
        self.alternates = tuple(alternates)
        for k, a in enumerate(self.alternates):
            if not isinstance(a, (Path, ExprPath, LinearPath, ParametricCurve, SampledCurve)):
                raise TypeError(f"alternate {k + 1} is a {type(a).__name__}: give a Path, ExprPath, LinearPath, "
                                "ParametricCurve or SampledCurve")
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
    parts are not 0 (an arc). `look`, how the outline is drawn, (fill_rule, join, cap, miter_limit); None: as the node's own."""

    source: OutlineEnd
    target: OutlineEnd
    during: object
    mix: tuple
    turned: bool = False
    rule: int = fb.MorphRule.Manim
    look: tuple | None = None
    site: tuple | None = None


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
    own = len(node.alternates) if isinstance(node, (Glyph, PathSwitch)) and not own_drawing(node) else 1
    return own + len(node.drawings)


def redrawn(node: Node) -> bool:
    """Whether the node ends the film with another outline than the one it was made with."""
    if not getattr(node, "drawings", ()):
        return False
    steps = [c.end for c in node._clips if c.prop.pid == P.Choice]
    return bool(steps) and steps[-1] not in (own_drawing(node), (own_drawing(node),))


def outline_exprs(node: Node) -> tuple:
    """The expressions the node's outline is computed from, whichever of its drawings they are for."""
    out = [x for v in (getattr(node, "points", None), getattr(node, "components", None)) if isinstance(v, tuple) for x in v]
    for d in getattr(node, "drawings", ()):
        out += (*d.mix, *d.source.move, *d.target.move)
    return tuple(x for x in out if isinstance(x, Expr))


def replace_outline_exprs(node: Node, new: Callable) -> None:
    """Puts `new(values)` in the place of each tuple of values the node's outline is computed from. Every expression and
    number stays where it was in its tuple."""
    if isinstance(node, LinearPath):
        node.terms = tuple((m, new(values)) for m, values in node.terms)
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


DRAWS = (Path, ExprPath, LinearPath, PathSwitch, ParametricCurve, SampledCurve, Glyph)


class Tracker(Node):
    """A value tracker (C3 AD6): no geometry, one property `value` (the second
    component a complex value's imaginary part), which other expressions read."""

    KIND = fb.NodeKind.Tracker
    value = Prop(P.Value, 2)
    # True of one that holds a constant which only the compile can find, and that nothing
    # moves: what reads it is not bound to it, and an animation of that stays where it ends.
    found_at_build = False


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


class Surface(Node):
    """A lit surface: `fn(u, v) -> (x, y, z)` traced to ExprIR over a grid of `samples`
    (grid vertices along u and along v, at least 2 each way: `samples - 1` faces, which is
    what Manim's `Surface(resolution=)` and the SDK's `ParametricSurface(resolution=)`
    count), or a mesh (positions n x 3, indices m x 3) as a resource. `resolution=` is
    taken as `samples=` with a warning (SURFACE_RESOLUTION_KEYWORD): that name counts faces
    everywhere else.

    A function's surface is shaded by the derivatives of its function. A mesh is shaded flat, a
    normal for each triangle, unless it brings `normals=` (one for each position, as an imported
    model has them) or `smooth=`: the sharpest crease, in radians, to shade as round, True for 30
    degrees; sharper ones stay edges. A mesh keeps its shape: what should bend or grow over time is a
    function that reads time() or a tracker."""

    KIND = fb.NodeKind.Surface
    base_color = Prop(P.BaseColor, 3)
    metalness = Prop(P.Metalness, 1)
    roughness = Prop(P.Roughness, 1)
    emission = Prop(P.Emission, 3)

    def __init__(self, fn: Callable | None = None, *children: Node, u_range=(0.0, 1.0), v_range=(0.0, 1.0),
                 samples=None, positions=None, indices=None, normals=None, smooth=None, double_sided: bool = False,
                 resolution=None, **kw):
        if resolution is not None:
            if samples is not None:
                raise TypeError("Surface: give samples= (grid vertices along u and v) alone; resolution= is its "
                                "old name")
            samples = resolution
            _warn_resolution_keyword(f"Surface(resolution={resolution!r})")
        super().__init__(*children, **kw)
        self.double_sided = bool(double_sided)
        if fn is not None:
            if normals is not None or smooth is not None or positions is not None or indices is not None:
                raise TypeError("Surface: normals= and smooth= belong to a mesh (positions=, indices=); a function's "
                                "surface is shaded by its derivatives, and is one or the other")
            self.components = trace(fn, 2)
            if len(self.components) != 3:
                raise ValueError("a surface has 3 components")
            self.u_range = (float(u_range[0]), float(u_range[1]))
            self.v_range = (float(v_range[0]), float(v_range[1]))
            self.samples = surface_counts((32, 32) if samples is None else samples, 2, "samples")
            self.mesh = None
        else:
            if positions is None or indices is None:
                raise TypeError("Surface: a function fn(u, v), or a mesh as positions= and indices=")
            if normals is not None and smooth:
                raise TypeError("Surface: normals= are the normals, and smooth= has them computed: give one")
            points = meshes.numbers(positions, "positions", 3, "x, y, z for each position")
            corners = meshes.triangles(indices, len(points))
            angle = meshes.crease_angle(smooth)
            n = np.zeros(0)  # none: flat
            if normals is not None:
                n = meshes.author_normals(normals, points, corners)
            elif angle is not None:
                points, corners, n, _ = meshes.smoothed(points, corners, angle)
            self.mesh = (points.reshape(-1), corners.reshape(-1), n.reshape(-1))

    @property
    def resolution(self) -> tuple[int, int]:
        """The old name of `samples`, read and written as it, with the warning on a write."""
        return self.samples

    @resolution.setter
    def resolution(self, value) -> None:
        written = f"surface.resolution = {value!r}"
        _warn_resolution_keyword(written)
        self.samples = surface_counts(value, 2, "samples", written=written)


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
                                  f"or a pair of them along u and v, not {value!r}.", file, line)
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


class Camera(Node):
    KIND = fb.NodeKind.Camera
    vertical_fov = Prop(P.VerticalFov, 1)
    ortho_height = Prop(P.OrthoHeight, 1)
    near = Prop(P.NearClip, 1)
    far = Prop(P.FarClip, 1)
    exposure = Prop(P.ExposureEv100, 1)

    def __init__(self, *children: Node, orthographic: bool = False, **kw):
        super().__init__(*children, **kw)
        self.projection = fb.Projection.Orthographic if orthographic else fb.Projection.Perspective


class Light(Node):
    KIND = fb.NodeKind.Light
    color = Prop(P.LightColor, 3)
    illuminance = Prop(P.Illuminance, 1)

    def __init__(self, *children: Node, kind: str = "directional", **kw):
        super().__init__(*children, **kw)
        self.light_kind = {"directional": fb.LightKind.Directional, "environment": fb.LightKind.Environment}[kind]


def _array(values, dtype, what: str) -> np.ndarray:
    a = np.asarray(values)
    if a.dtype == object or not (np.issubdtype(a.dtype, np.number) or a.dtype == np.bool_):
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


__all__ = ["Updater", "Node", "Group", "Path", "ExprPath", "LinearPath", "PathSwitch", "OutlineEnd", "Captured", "DRAWS", "draw", "redrawn", "outline_exprs", "replace_outline_exprs", "Dash", "ParametricCurve", "SampledCurve", "Text",
           "Equation", "TextStyle", "Glyph", "Tracker", "Flex", "Grid", "GridTrack", "LayoutPose", "Surface",
           "SurfaceKeywordWarning", "Camera",
           "Light", "FROM_CURRENT", "Clip", "Prop", "ReadTarget"]
