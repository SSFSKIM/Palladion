"""Reads of points on a live view, served where the geometry is constant (C3 V3).

A read of a path's points through `mob.live` or an updater's step (`get_start`,
`get_end`, `points` and an index of it, `get_anchors`, `point_from_proportion`, ...) is
the path's own points, numbers in its node's coordinates, under the node's world
transform at each instant (the `World` read). That holds only while the path the scene
draws for that node is those points for the whole scene. The read is made while the
author's line runs: it keeps what it took, by node, once it returns (`_READS`), and the
proof runs where every wire is written (`check_wire`, the core's `WIRE_CHECKS`, which
`_Emitter.emit` asks before it writes anything), over the tree it writes. A read made
while a wire is being written fails that wire by name. The timeline's compile proves the
reads it can see earlier (`check`), and hands the wire's proof its animations. The proof
fails closed: what it cannot classify counts as a change, and the read is refused at
its own line.

**What is served** (`servable`), else the read keeps the refusal it had: a read the
author calls itself (not one a method makes and folds more of the handle's state into, as
a number line's `n2p` does), of the read's own handle, alone (no member's points, no tip,
no family-wide read on a handle with members), whose class reads through the SDK's own
implementations (`READS`, by identity), a constant path (a core `Path`, the kernel's own
points, no dash) of one subpath of whole cubic curves each starting exactly where the
last ends, flat in its own coordinates (z = 0), read live (not `.animate`'s or
`at_start`'s captured reads) through a view made from the handle as it stands, with no
edit recorded on its view or an owner's view in the same step. A served read is proved
only against SDK code identified by identity, and against the bytes the wire writes: the
timeline's replacements are its compile's one answer per item (`timeline.replacements`),
which presence reads too, and a scene any of whose items' `replaces` is not the SDK's own
serves no read of points.

**What the wire's proof requires** of each node a served read took, in the tree written:

- the read's handle still holds the node, has the same members and no tip;
- the node's path (its verbs and points, which the wire writes) is exactly the lowering of
  the points the read took;
- it lies flat: the node and every node above it at a translation of z = 0;
- every clip on the node writes a property in `KEEPS_GEOMETRY` (its transform, paint,
  visibility, paint order). This is an allow-list: a warp (`geometry`), a trim, a dash
  offset and any property not named count as changes. Its trim is whole, it has no dash;
- no morph touches it: no animation of the timeline, a group included, whose
  replacements are not empty or cannot be read names a node whose drawn subtree meets the
  node's own, and no `Morph` node of the tree has a source or target that does;
- every item's `replaces` is the SDK's own (`timeline.replacements.judge`), at indexing
  and wherever presence meets an item later.

**What the wire's second stage requires** (`check_written`), from the bytes written, of
each served read's node: its path resource is the lowering of the points the read took;
its trim is whole and it has no dash; every track on it or on a node above it writes a
property in `KEEPS_GEOMETRY`; it and every node above it stand at a constant z of 0; and
no `Morph` node written draws from or to a node of its subtree.

`point_from_proportion` walks Manim's length table of the path's points under the
linear part of the world transform at each instant (`movement._lengths_under`), so a
stretch gives Manim's proportion too; one subpath keeps the walk's choice of curve
continuous.
"""

from __future__ import annotations

import weakref

import numpy as np

from palladion import expr as X
from palladion.ir import schema_fb as fb

from .frame import add
from .values import Vector, fold, is_expr

# The node properties whose clips leave a path's own points as they are.
KEEPS_GEOMETRY = frozenset((
    "translation", "rotation", "angle", "scale",  # the transform: the World read carries it
    "opacity", "visible", "z_index", "paint_rank", "stroke_scale",
    "fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width"))

# Each read served, by the name the author calls: the SDK's own implementations (functions,
# a property's getter) whose reads go only through the path's own points, matched by
# identity (`_implementations`: resolved at first use, since geometry and plot import this).
READS = {
    "get_start": ("mobject.placement:Placement.get_start", "geometry.arc:TipableVMobject.get_start",
                  "plot.number_line:NumberLine.get_start"),
    "get_end": ("mobject.placement:Placement.get_end", "geometry.arc:TipableVMobject.get_end",
                "plot.number_line:NumberLine.get_end"),
    "get_anchors": ("mobject.vmobject:VMobject.get_anchors",),
    "get_start_anchors": ("mobject.vmobject:VMobject.get_start_anchors",),
    "get_end_anchors": ("mobject.vmobject:VMobject.get_end_anchors",),
    "get_anchors_and_handles": ("mobject.vmobject:VMobject.get_anchors_and_handles",),
    "get_last_point": ("mobject.vmobject:VMobject.get_last_point",),
    "get_nth_curve_points": ("mobject.vmobject:VMobject.get_nth_curve_points",),
    "get_vertices": ("geometry.polygram:Polygram.get_vertices",),
    "get_first_handle": ("geometry.arc:TipableVMobject.get_first_handle",),
    "get_last_handle": ("geometry.arc:TipableVMobject.get_last_handle",),
    "get_center_of_mass": ("mobject.placement:Placement.get_center_of_mass",),
    "points": ("mobject.vmobject:VMobject.points",),
    "point_from_proportion": ("mobject.vmobject:VMobject.point_from_proportion",),
}
_RESOLVED: dict = {}


def _implementations(method: str) -> tuple:
    """The functions `READS` names for `method`, by identity."""
    import importlib

    got = _RESOLVED.get(method)
    if got is None:
        out = []
        for name in READS.get(method, ()):
            module, path = name.split(":")
            cls_name, attr = path.split(".")
            f = vars(getattr(importlib.import_module(f"palladion.{module}"), cls_name))[attr]
            out.append(f.fget if isinstance(f, property) else f)
        got = _RESOLVED[method] = tuple(out)
    return got


FAMILY_WIDE = frozenset(("get_center_of_mass",))  # served only on a handle with no members

class _ByIdentity:
    """A map held weakly and keyed by identity: a node may define `__eq__` without a hash,
    which a `WeakKeyDictionary` cannot key, and every wire asks this of each node it writes."""

    def __init__(self):
        self._d: dict = {}  # id -> (weak reference, value)

    def _entry(self, k):
        e = self._d.get(id(k))
        return e if e is not None and e[0]() is k else None

    def _forget(self, i, r) -> None:
        if self._d.get(i, (None,))[0] is r:
            del self._d[i]

    def __contains__(self, k) -> bool:
        return self._entry(k) is not None

    def get(self, k, default=None):
        e = self._entry(k)
        return default if e is None else e[1]

    def __setitem__(self, k, v) -> None:
        i = id(k)
        self._d[i] = (weakref.ref(k, lambda r, i=i: self._forget(i, r)), v)

    def setdefault(self, k, default):
        e = self._entry(k)
        if e is not None:
            return e[1]
        self[k] = default
        return default

    def pop(self, k, default=None):
        e = self._entry(k)
        if e is None:
            return default
        del self._d[id(k)]
        return e[1]

    def keys(self) -> list:
        return [k for r, _ in list(self._d.values()) if (k := r()) is not None]


# node -> [Read]: what each served read took of the node, proved where the wire is written.
# Keyed by the node the World reads name; a record holds no strong reference to a handle.
_READS = _ByIdentity()
# core scene -> what its timeline's compile hands the wire's proof (`check`)
_COMPILED = _ByIdentity()
_WRITING = [0]  # wires being written now: a read made meanwhile is refused (`serve`)
_MISSING = object()


class Read:
    """One handle's points as one read took them."""

    __slots__ = ("handle", "points", "method", "site", "shape")

    def __init__(self, handle, points, method, site, shape):
        self.handle, self.points, self.method, self.site, self.shape = (weakref.ref(handle), points, method, site,
                                                                        shape)


class _Reading:
    """A read in progress on a family of views: the method the author called, its line,
    the handle it was called on, and what it served so far (kept only if it returns)."""

    def __init__(self, method: str, root):
        from .handle import _authored_method

        self.method, self.site, self.root = method, X.call_site(), root
        # the author called the read itself (not a method that reads it and folds in more of
        # the handle's state, as a number line's `n2p` folds its range): only that is served
        self.direct = _authored_method() == method
        self.staged: list = []  # (node, Read)


def serve(view, method: str, call):
    """`call()`, the read `method` on `view`, with the read's own handle serving its points
    (the outermost read names it). What it served is kept for the proof only if it
    returns; where it raises after serving (a part of the read not served), it is run
    again unserved, so it raises the refusal it raised before."""
    vs = view._vs
    if vs.reading_points is not None:
        return call()
    ctx = vs.reading_points = _Reading(method, view._real)  # its line: the author's, outside the SDK
    try:
        if _WRITING[0] and not vs.captured:
            raise RuntimeError(f"{method} at {ctx.site[0]}:{ctx.site[1]} reads the points of {view._real!r} live "
                               "while a wire is being written, after the proof of what such reads hold has run: "
                               "it would not be proved. Make the read before the scene is written")
        out = call()
    except Exception:
        vs.reading_points = None
        if ctx.staged:
            call()
        raise
    finally:
        vs.reading_points = None
    for node, r in ctx.staged:
        reads = _READS.setdefault(node, [])
        if not any(_same(r, q) for q in reads):
            reads.append(r)
    return out


def _same(r: Read, q: Read) -> bool:
    return (r.handle() is q.handle() and r.site == q.site and r.shape == q.shape
            and np.array_equal(r.points, q.points))  # each set of points and members read is proved


def _implementation(cls, method: str):
    """The function `cls` reads `method` with (a property's getter), as its class holds it."""
    f = getattr(cls, method, None)
    return f.fget if isinstance(f, property) else f


def servable(view) -> bool:
    """Whether a read of `view`'s own points is served now (the module's docstring)."""
    from palladion.core import Path

    from .membership import members_now
    from .vmobject import VMobject

    vs = view._vs
    ctx = getattr(vs, "reading_points", None)
    if ctx is None or vs.captured:
        return False
    real = view._real
    if real is not ctx.root or not ctx.direct:
        return False
    if not any(_implementation(type(real), ctx.method) is f for f in _implementations(ctx.method)):
        return False
    cls, node = type(real), real.__dict__.get("node")
    if type(node) is not Path or not isinstance(real, VMobject):
        return False
    if cls._point_groups is not VMobject._point_groups or cls._local_points is not VMobject._local_points:
        return False
    if real._expression_path or real._pts.dtype == object or getattr(node, "dash", None) is not None:
        return False
    P = real._pts
    if len(P) < 4 or len(P) % 4 or P[:, 2].any() or not np.array_equal(P[3:-1:4], P[4::4]):
        return False  # one subpath of whole cubic curves, each starting exactly where the last ends; flat
    members = members_now(real)
    if _tipped(real) or (ctx.method in FAMILY_WIDE and members):
        return False
    made = view.__dict__.get("_made_from", {})
    if view.__dict__.get("_members_seen") != tuple(map(id, members)) or len(made) != len(real.__dict__) or any(
            made.get(k, made) is not v for k, v in real.__dict__.items()):
        return False  # a view made before the handle changed reads what it copied then
    return not view._ops and not any(ov._ops for ov in view._owner_views())


def _tipped(handle) -> bool:
    return any(callable(f) and f() for f in (getattr(handle, "has_tip", None), getattr(handle, "has_start_tip", None)))


def _shape(handle) -> tuple:
    from .membership import members_now

    return tuple(map(id, members_now(handle))), _tipped(handle)


def local(view, anchors: bool = False) -> np.ndarray:
    """The path's own points (numbers, in its node's coordinates; its anchors, or every
    control point), staged for the proof."""
    from .membership import member_read

    real = view._real
    member_read(real)
    ctx = view._vs.reading_points
    ctx.staged.append((real.node, Read(real, real._pts.copy(), ctx.method, ctx.site, _shape(real))))
    return real._local_points(anchors)


def world(view) -> list:
    """The node's world transform at each instant: rows 0-2, columns 0-3."""
    node = view._real.node
    return [[node.read_world(4 * col + row) for col in range(4)] for row in range(3)]


def _mul(a, b):
    if not is_expr(a) and float(a) == 0 or not is_expr(b) and float(b) == 0:
        return 0.0
    return a * b


def mapped(W, p) -> list:
    """`p` (three numbers or expressions) under `W`."""
    return [add(add(add(_mul(W[i][0], p[0]), _mul(W[i][1], p[1])), _mul(W[i][2], p[2])), W[i][3])
            for i in range(3)]


def mapped_rows(W, a) -> np.ndarray:
    """The rows of `a` under `W`, an object array (a `Vector`)."""
    a = np.asarray(a)
    out = np.empty((len(a), 3), dtype=object)
    for i, p in enumerate(a.reshape(-1, 3)):
        out[i] = mapped(W, p)
    return out.view(Vector)


def point_from_proportion(view, alpha):
    """`VMobject.point_from_proportion` of a constant path read live: Manim's walk over
    its own curves, by their length table under the world transform's linear part at
    each instant, the point carried by that transform."""
    from palladion.animation.movement import _lengths_under

    from .proportion import point_at

    alpha = fold(alpha)
    if not is_expr(alpha) and (alpha < 0 or alpha > 1):
        raise ValueError(f"Alpha {alpha} not between 0 and 1.")
    view.throw_error_if_no_points()
    curves = np.asarray(local(view), dtype=float)
    W = world(view)
    if not is_expr(alpha) and alpha == 1:
        return mapped_rows(W, curves[-1:])[0]
    p = point_at(curves, alpha, _lengths_under(curves, W))
    return mapped_rows(W, [p])[0]


def _lowered(P: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The path a node draws for `P`, one subpath of whole cubics (`VMobject._lower`)."""
    m = len(P) // 4
    verbs = np.array([fb.PathVerb.MoveTo] + [fb.PathVerb.CubicTo] * m, dtype=np.uint8)
    return verbs, np.concatenate([P[0:1, :2], P.reshape(m, 4, 3)[:, 1:, :2].reshape(-1, 2)]).reshape(-1)


# -- the proof ----------------------------------------------------------------------------------
class _Compiled:
    """What a timeline's compile hands the wire's proof: each animation whose replacements
    are not empty, with the nodes it touches (None: they cannot be read), who wrote which
    clip, and the compile's replacements (`timeline.replacements`), whose `untrusted`
    presence may still add to after the early proof."""

    def __init__(self, morphs: list, authors: dict, replacements):
        self.morphs, self.authors, self.replacements = morphs, authors, replacements


def check(compiler) -> None:
    """The timeline's compile, once every clip is written: hands the wire's proof its
    animations, and refuses now the reads it can already see."""
    done = _Compiled(_morphs(compiler), compiler.authors, compiler.replacements)
    _COMPILED[compiler.core] = done
    _prove_early(compiler.core.root, done)


def _prove_early(root, done) -> None:
    """The compile's early proof, at the author's line before presence (the wire's proof
    repeats it over what is written)."""
    _prove_tree(root, done)


def check_wire(scene):
    """The proof, where the wire of the core scene `scene` is written: refuses each served
    read of a node in the tree written that the scene may draw otherwise. Returns what
    ends the writing (until then, a live read of points refuses)."""
    from palladion.timeline import replacements

    done = _COMPILED.pop(scene, None)
    table = replacements.active()
    if done is None and table is not None and table.core is scene:
        done = _MISSING  # this scene's compile handed nothing: every read in the tree is refused
    _prove_tree(scene.root, done)
    _WRITING[0] += 1

    def written() -> None:
        _WRITING[0] -= 1

    return written


def check_written(scene, wire: bytes, node_index: dict) -> None:
    """The wire's second stage, over the bytes written: of each served read's node, what
    the renderer applies to its drawn path is what the proof allowed (the module's
    docstring). Reads nothing where no node written was read."""
    served = [(node, r) for node in list(_READS.keys()) if id(node) in node_index for r in _READS.get(node, ())]
    if not served:
        return
    from palladion.ir import container

    c = container.read(wire)
    comp = fb.ScenePackage.GetRootAs(c.ir, 0).Composition()
    written = _Written(comp)
    for node, r in served:
        index = node_index[id(node)]
        if not np.array_equal(_written_path(comp, c, index), np.concatenate(_lowered(r.points))):
            cause = "the path written for it is not those points"
        else:
            cause = written.change(index)
        if cause is not None:
            h = r.handle()
            raise NotImplementedError(
                f"{r.method} at {r.site[0]}:{r.site[1]} reads the points of {h if h is not None else node.type_name!r} "
                f"as constant geometry (its own points under its node's transform at each instant), and {cause}: it "
                "changed after they were proved, while the wire was being written (a function the writing calls, "
                "such as a trail's resolver). Make the change before the scene is written")


# `PropertyId` -> its name as a node property (`KEEPS_GEOMETRY`'s spelling).
_PROP_NAMES = {v: "".join("_" + ch.lower() if ch.isupper() else ch for ch in k).lstrip("_")
               for k, v in vars(fb.PropertyId).items() if not k.startswith("_") and isinstance(v, int)}
_KEEPS_IDS = frozenset(v for v, k in _PROP_NAMES.items() if k in KEEPS_GEOMETRY)


class _Written:
    """The written composition's nodes, as the second stage reads them: parents, tracks by
    node, and what each `Morph` node draws from and to."""

    def __init__(self, comp):
        self.comp, self.graph = comp, comp.Expr()
        n = comp.NodesLength()
        self.parent = [comp.Nodes(i).Parent() for i in range(n)]
        self.children: dict[int, list] = {}
        for i, p in enumerate(self.parent):
            self.children.setdefault(p, []).append(i)
        self.tracks: dict[int, list] = {}  # node -> [(property, track)]
        for k in range(comp.TracksLength()):
            t = comp.Tracks(k)
            self.tracks.setdefault(t.Node(), []).append((t.Property(), t))
        self.morphed: set[int] = set()  # every node a Morph written draws from or to, with its subtree
        for i in range(n):
            node = comp.Nodes(i)
            if node.KindType() != fb.NodeKind.Path2D:
                continue
            t = node.Kind()
            path = fb.Path2D()
            path.Init(t.Bytes, t.Pos)
            if path.SourceType() == fb.PathSource.Morph:
                src = path.Source()
                m = fb.Morph()
                m.Init(src.Bytes, src.Pos)
                for x in (i, m.Source(), m.Target()):
                    self.morphed |= self.subtree(x)

    def subtree(self, i: int) -> set[int]:
        out, stack = set(), [i]
        while stack:
            k = stack.pop()
            if k not in out and 0 <= k < len(self.parent):
                out.add(k)
                stack.extend(self.children.get(k, ()))
        return out

    def flat(self, track) -> bool:
        """Whether every clip of the translation track `track` keeps z at 0, given that the
        base and every other clip do: each z it can give is a constant 0 or the current z."""
        for j in range(track.ClipsLength()):
            clip = track.Clips(j)
            kind, t = clip.ContentType(), clip.Content()
            if t is None:
                return False
            if kind == fb.ClipContent.Tween:
                tw = fb.Tween()
                tw.Init(t.Bytes, t.Pos)
                if not (self.zero(tw.FromType(), tw.From()) and self.zero(tw.ToType(), tw.To())):
                    return False
            elif kind == fb.ClipContent.Spring:
                sp = fb.Spring()
                sp.Init(t.Bytes, t.Pos)
                if not self.zero(sp.TargetType(), sp.Target()):
                    return False
            elif kind in (fb.ClipContent.ExprClip, fb.ClipContent.ProgressClip, fb.ClipContent.StepClip):
                c = {fb.ClipContent.ExprClip: fb.ExprClip, fb.ClipContent.ProgressClip: fb.ProgressClip,
                     fb.ClipContent.StepClip: fb.StepClip}[kind]()
                c.Init(t.Bytes, t.Pos)
                ref = c.Step() if kind == fb.ClipContent.StepClip else c.Value()
                # Param 3 is the current z (a ProgressClip's state, a StepClip's last sample)
                if not self.zero_output(ref, 3 if kind != fb.ClipContent.ExprClip else None):
                    return False
            else:
                return False
        return True

    def zero(self, kind, t) -> bool:
        """Whether a `Value`'s z is a constant 0, or the current value (a `FromCurrent`)."""
        if kind == fb.Value.FromCurrent:
            return True
        if t is None:
            return False
        if kind == fb.Value.Constant:
            v = fb.Constant()
            v.Init(t.Bytes, t.Pos)
            return v.ValuesLength() == 3 and float(v.Values(2)) == 0.0
        if kind == fb.Value.ExprRef:
            ref = fb.ExprRef()
            ref.Init(t.Bytes, t.Pos)
            return self.zero_output(ref, None)
        return False

    def zero_output(self, ref, current: int | None) -> bool:
        """Whether output 2 of `ref` is 0 by its form (`zero`), Param `current` (the current
        z) counting as 0."""
        if ref is None or ref.OutputsLength() != 3 or self.graph is None:
            return False
        return self.zero_expr(ref.Outputs(2), current, 0)

    def zero_expr(self, i: int, current: int | None, depth: int) -> bool:
        """Whether expression node `i` is 0 by its form alone, whatever its other inputs:
        a `Const` 0, Param `current`, or a sum, difference, product, negation or choice that
        only zeros reach, and `x - x` (`-x + x`) for one expression `x`. A transform about
        a point writes its depth so (`cz + rate * (-cz + cz)`)."""
        Op = fb.ExprOp
        e = self.graph.Nodes(i) if depth < 64 else None
        if e is None:
            return False
        op, a, b, c = e.Op(), e.A(), e.B(), e.C()

        def z(k):
            return self.zero_expr(k, current, depth + 1)

        if op == Op.Const:
            return float(e.Value()) == 0.0
        if op == Op.Param:
            return current is not None and e.Index() == current
        if op == Op.Neg:
            return z(a)
        if op in (Op.Add, Op.Sub):
            if z(a) and z(b):
                return True
            na, nb = self.graph.Nodes(a), self.graph.Nodes(b)
            if op == Op.Sub:
                return self.same(a, b, 0)
            return ((na is not None and na.Op() == Op.Neg and self.same(na.A(), b, 0))
                    or (nb is not None and nb.Op() == Op.Neg and self.same(a, nb.A(), 0)))
        if op == Op.Mul:
            return z(a) or z(b)
        if op == Op.Div:
            d = self.graph.Nodes(b)
            return z(a) and d is not None and d.Op() == Op.Const and float(d.Value()) != 0.0
        if op in (Op.Min, Op.Max):
            return z(a) and z(b)
        if op == Op.Select:
            return z(b) and z(c)
        return False

    def same(self, i: int, j: int, depth: int) -> bool:
        """Whether expression nodes `i` and `j` are one expression (the same node, or the
        same operation of the same fields on the same inputs)."""
        if i == j:
            return True
        x, y = self.graph.Nodes(i), self.graph.Nodes(j)
        if x is None or y is None or depth > 64:
            return False
        if (x.Op(), x.Type(), x.Value(), x.Index(), x.ArgsLength()) != (y.Op(), y.Type(), y.Value(), y.Index(),
                                                                      y.ArgsLength()):
            return False
        if x.Op() in (fb.ExprOp.Sampled, fb.ExprOp.Loop):
            return False  # fields beyond these: never taken as one
        none = 4294967295
        for p, q in ((x.A(), y.A()), (x.B(), y.B()), (x.C(), y.C())):
            if (p == none) != (q == none) or (p != none and not self.same(p, q, depth + 1)):
                return False
        return True

    def change(self, index: int) -> str | None:
        """What the bytes apply to node `index`'s drawn path beyond its points under its
        transform, in words; None where nothing does."""
        node = self.comp.Nodes(index)
        props = _constants(node, self.graph)
        for pid, whole in ((fb.PropertyId.TrimStart, 0.0), (fb.PropertyId.TrimEnd, 1.0)):
            v = props.get(pid, (whole,))
            if v is None or len(v) != 1 or v[0] != whole:
                said = "not a constant" if v is None or None in v else ", ".join(f"{x:g}" for x in v)
                return f"its {_PROP_NAMES[pid]} written is {said} (a part of it is drawn)"
        t = node.Kind()
        path = fb.Path2D()
        path.Init(t.Bytes, t.Pos)
        if path.Dash() is not None:
            return "it is written dashed (its dashes are placed by length)"
        k = index
        while 0 <= k < len(self.parent):
            who = "it" if k == index else f"the {(self.comp.Nodes(k).TypeName() or b'node').decode()} above it"
            for pid, track in self.tracks.get(k, ()):
                if pid not in _KEEPS_IDS:
                    return f"{who} has a track of its {_PROP_NAMES.get(pid, f'property {pid}')} written"
                if pid == fb.PropertyId.Translation and not self.flat(track):
                    return f"{who} has a track of its translation written whose depth may leave 0"
            z = _constants(self.comp.Nodes(k), self.graph).get(fb.PropertyId.Translation, (0.0, 0.0, 0.0))
            z = z[2] if z is not None and len(z) == 3 else None
            if z != 0.0:
                return f"{who} is written at {'a depth that is not a constant' if z is None else f'a depth ({z:g})'}"
            k = self.parent[k]
        if self.subtree(index) & self.morphed:
            return "a morph written draws from it or to it"
        return None


def _constants(node, graph) -> dict:
    """`PropertyId -> its base value's components` for each property `node` states, each a
    float or None where it is not a constant (an expression's output that is no `Const`)."""
    out = {}
    for j in range(node.PropertiesLength()):
        p = node.Properties(j)
        t = p.Value()
        if p.ValueType() == fb.Value.Constant:
            v = fb.Constant()
            v.Init(t.Bytes, t.Pos)
            out[p.Id()] = tuple(float(v.Values(i)) for i in range(v.ValuesLength()))
        elif p.ValueType() == fb.Value.ExprRef:
            ref = fb.ExprRef()
            ref.Init(t.Bytes, t.Pos)
            got = []
            for i in range(ref.OutputsLength()):
                e = graph.Nodes(ref.Outputs(i)) if graph is not None else None
                got.append(float(e.Value()) if e is not None and e.Op() == fb.ExprOp.Const else None)
            out[p.Id()] = tuple(got)
        else:
            out[p.Id()] = None
    return out


def _written_path(nodes, c, index: int):
    """The verbs and points of node `index`'s path resource in the wire, as one array (None
    where the node is not a path of a resource)."""
    n = nodes.Nodes(index)
    if n is None or n.KindType() != fb.NodeKind.Path2D:
        return None
    t = n.Kind()
    p = fb.Path2D()
    p.Init(t.Bytes, t.Pos)
    if p.SourceType() != fb.PathSource.PathResource:
        return None
    src = p.Source()
    res = fb.PathResource()
    res.Init(src.Bytes, src.Pos)
    k = res.Data().Index()
    if k >= len(c.resources):
        return None
    data = fb.PathData.GetRootAs(c.resources[k][1], 0)
    verbs, points = (np.atleast_1d(np.asarray(v, dtype=np.float64)) for v in (data.VerbsAsNumpy(), data.PointsAsNumpy()))
    return np.concatenate([verbs if data.VerbsLength() else verbs[:0], points if data.PointsLength() else points[:0]])


def _subtree(node) -> list:
    out, stack, seen = [], [node], set()
    while stack:
        n = stack.pop()
        if id(n) not in seen:
            seen.add(id(n))
            out.append(n)
            stack.extend(n.children)
    return out


def _prove_tree(root, done) -> None:
    from palladion.core.nodes import Morph

    tree = _subtree(root)
    served = [(n, r) for n in tree for r in _READS.get(n, ())]
    if not served:
        return
    morphed = set()  # every node a Morph of the tree draws from or to, with its subtree
    for n in tree:
        if isinstance(n, Morph):
            for x in (n, n.source, n.target):
                morphed |= {id(y) for y in _subtree(x)}
    for node, r in served:
        _prove(node, r, done, morphed)


def _prove(node, r: Read, done, morphed: set) -> None:
    h = r.handle()
    head = (f"{r.method} at {r.site[0]}:{r.site[1]} reads the points of {h if h is not None else node.type_name!r} "
            "as constant geometry (its own points under its node's transform at each instant)")
    if h is None or h.__dict__.get("node") is not node:
        raise NotImplementedError(f"{head}, and that handle no longer stands for the node the scene draws: what the "
                                  "read took cannot be compared with it. Keep the handle the read was made on, and "
                                  "add that one to the scene")
    untrusted = done.replacements.untrusted if isinstance(done, _Compiled) else ()
    if untrusted:
        raise NotImplementedError(
            f"{head}, and the scene plays a replacement that is not the SDK's own ({'; '.join(untrusted)}): a read of "
            "points is served only against the SDK's own `replaces`, so this scene serves none. Make the swap with "
            "the SDK's transforms (`ReplacementTransform`, `Transform`), whose replacements the proof reads")
    verbs, points = _lowered(r.points)
    got_v, got_p = getattr(node, "verbs", None), getattr(node, "points", None)
    if not (isinstance(got_v, np.ndarray) and got_v.dtype == np.uint8 and np.array_equal(got_v, verbs)
            and isinstance(got_p, np.ndarray) and got_p.dtype == np.float64 and np.array_equal(got_p, points)):
        raise NotImplementedError(f"{head}, and the path the scene draws for it is not those points (an edit after "
                                  "that line, of it or of a copy sharing its node): the read holds the points as "
                                  f"they were. Write the edit of {h!r} before the read")
    if _shape(h) != r.shape:
        raise NotImplementedError(f"{head}, and its members or tips changed after that line: the read took them as "
                                  "they were. Change them before the read")
    n = node
    while n is not None:
        try:
            z = fold(n.base("translation")[2])
        except Exception:  # noqa: BLE001 - a translation that is no value counts as a depth
            z = X.time()
        if is_expr(z) or float(z) != 0.0:
            raise NotImplementedError(f"{head}, and {'it' if n is node else n.type_name} stands at a depth "
                                      f"({'an expression' if is_expr(z) else f'{float(z):g}'}), which its drawn path "
                                      "does not hold. Place it at z = 0")
        n = n.parent
    cause = _change(node, done, morphed)
    if cause is not None:
        raise NotImplementedError(f"{head}, and the geometry changes: {cause}. Read a copy that nothing reshapes "
                                  f"(`{type(h).__name__.lower()}.copy()`, made before the change), placed where "
                                  "the read needs it")


def _at(x) -> str:
    site = getattr(x, "site", None)
    return f" at {site[0]}:{site[1]}" if site and site[1] > 0 else ""


def _change(node, done, morphed: set) -> str | None:
    """What may change `node`'s path in this scene, in words; None where nothing can."""
    for clip in node.clips():
        prop = getattr(clip.prop, "name", "?")
        if prop in KEEPS_GEOMETRY:
            continue
        by = done.authors.get((id(node), prop), ()) if isinstance(done, _Compiled) else ()
        if by:
            return f"{type(by[0]).__name__}{_at(by[0])} writes its {prop}"
        return f"a {clip.kind} clip of its {prop} (written at {clip.site[0]}:{clip.site[1]})"
    for prop, whole in (("trim_start", 0.0), ("trim_end", 1.0)):
        v = fold(node.base(prop))
        if is_expr(v) or not isinstance(v, (int, float)) or float(v) != whole:
            return f"its {prop} is not {whole:g} (a part of it is drawn)"
    if getattr(node, "dash", None) is not None:
        return "it is dashed (its dashes are placed by length)"
    mine = {id(n) for n in _subtree(node)}
    if mine & morphed:
        return "a morph of the scene draws from it or to it"
    if done is _MISSING:
        return "the scene is being compiled and its animations were not handed to this proof (an internal error)"
    for item, touched in done.morphs if done is not None else ():
        if touched is None or mine & touched:
            return f"{type(item).__name__}{_at(item)} morphs it"
    return None


def _morphs(compiler) -> list:
    """`(item, ids of the nodes it touches)` for each item of the timeline, a group
    included, whose replacements (the compile's one answer, `compiler.replacements`) are not
    empty: every node it names, either side, with what each draws. None where that cannot
    be read (it counts as touching every node)."""
    from palladion.core import Node

    from .handle import Mobject, family_nodes

    out = []
    for it in compiler.items:
        try:
            pairs = list(compiler.replacements.of(it))
            if not pairs:
                continue
            named = [m for m in getattr(it, "_handles", list)() if isinstance(m, Mobject)]
            named += [m for pair in pairs for m in pair if isinstance(m, (Mobject, Node))]
            nodes = [m for m in named if isinstance(m, Node)]
            nodes += family_nodes([m for m in named if isinstance(m, Mobject)], type(it).__name__)
            out.append((it, {id(y) for n in nodes for y in _subtree(n)}))
        except Exception:  # noqa: BLE001 - what cannot be read counts as a change
            out.append((it, None))
    return out


def _register() -> None:
    from palladion.core import scene

    if not any(getattr(c, "constant_points", False) for c in scene.WIRE_CHECKS):
        def wire_check(core_scene):
            return check_wire(core_scene)  # looked up at each wire, so a test can stand in for it

        wire_check.constant_points = True
        scene.WIRE_CHECKS.append(wire_check)
    if not any(getattr(c, "constant_points", False) for c in scene.WRITTEN_CHECKS):
        def written_check(core_scene, wire, node_index):
            return check_written(core_scene, wire, node_index)

        written_check.constant_points = True
        scene.WRITTEN_CHECKS.append(written_check)


_register()

__all__ = ["KEEPS_GEOMETRY", "READS", "check", "check_wire", "check_written", "local", "mapped_rows", "point_from_proportion",
           "serve", "servable", "world"]
