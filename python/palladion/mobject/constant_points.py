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
- it lies on no in-world card above it (`embed._card_above`, the renderer's `card_of`): a
  card's plane flattens what lies below it, so only there is the drawn path not its points
  under the world transform the read takes;
- the node's path (its verbs and points, which the wire writes) is exactly the lowering of
  the points the read took;
- every clip on the node writes a property in `KEEPS_GEOMETRY` (its transform, paint,
  visibility, paint order). This is an allow-list: a warp (`geometry`), a trim, a dash
  offset and any property not named count as changes. Its trim is whole, it has no dash;
- no morph touches it: no animation of the timeline, a group included, whose
  replacements are not empty or cannot be read names a node whose drawn subtree meets the
  node's own, no node of the tree draws a captured outline from or to one that does, and it draws none itself;
- every item's `replaces` is the SDK's own (`timeline.replacements.judge`), at indexing
  and wherever presence meets an item later.

**What the wire's second stage requires** (`check_written`), from the bytes written, of
each served read's node: its path resource is the lowering of the points the read took;
its trim is whole and it has no dash; it lies on no in-world card above it; every track on it or on a node above it writes a
property in `KEEPS_GEOMETRY`; and
no captured outline written is drawn from or to a node of its subtree, or by one.

`point_from_proportion` walks Manim's length table of the path's points under the
linear part of the world transform at each instant (`movement._lengths_under`), so a
stretch gives Manim's proportion too; one subpath keeps the walk's choice of curve
continuous.
"""

from __future__ import annotations

import weakref

import numpy as np

from palladion import expr as X
from palladion.core import PLACING
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

from .frame import add
from .values import Static, Vector, fold, is_expr

# The node properties whose clips leave a path's own points as they are.
KEEPS_GEOMETRY = frozenset((
    *PLACING,  # the transform: the World read carries it
    "opacity", "visible", "z_index", "paint_rank", "stroke_scale",
    "fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width", "brightness"))

# Each read served, by the name the author calls: the SDK's own implementations (functions,
# a property's getter) whose reads go only through the path's own points, matched by
# identity (pinned by plain_reads.install as each class is defined).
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


def pin_reads(cls):
    """Pin the installed SDK functions, not whatever instrumentation
    happens to be on the class the first time someone reads a point."""
    module = cls.__module__.removeprefix("palladion.")
    for method, paths in READS.items():
        path = f"{module}:{cls.__qualname__}.{method}"
        if path in paths:
            f = vars(cls)[method]
            _RESOLVED.setdefault(path, f.fget if isinstance(f, property) else f)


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


class PointsReadRefused(DiagnosticError, NotImplementedError):
    """A read of points served as constant geometry that the scene may draw otherwise
    (MANIM_FORM_UNSUPPORTED), at the read's line, naming the form that builds."""

    def __init__(self, site, message: str):
        super().__init__("MANIM_FORM_UNSUPPORTED", message, *site[:2])


class PointsReadWhileWriting(DiagnosticError, RuntimeError):
    """A live read of points made while a wire is written, after its proof ran
    (MANIM_FORM_UNSUPPORTED), at the read's line."""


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
        # the handle's state, as a number line's `n2p` folds its range): only that is served, and what a place along the line
        # (`curve.live.at`) goes by, which is of the points alone
        self.direct = _authored_method() in (method, "at")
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
            raise PointsReadWhileWriting(
                "MANIM_FORM_UNSUPPORTED", f"{method} reads the points of {view._real!r} live while a wire is being "
                "written, after the proof of what such reads hold has run: it would not be proved. Make the read "
                "before the scene is written", *ctx.site[:2])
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
    return _read_only(out) if ctx.staged else out


def _read_only(out):
    """A served read's arrays, read-only: Manim's `points` (and the views of it its reads
    return) are the object's own storage, which a write in place edits, while a served read
    is the points under the transform at each instant, which no write reaches. So a write
    raises the compat table's `points` row (root I1 excludes Manim's mutable array), as a
    static path's read-only points do, instead of changing nothing drawn. A copy is the
    author's: the SDK's own array type, writable."""
    if isinstance(out, np.ndarray):
        a = out.view(ServedVector if isinstance(out, Vector) else ServedStatic)
        a.flags.writeable = False
        return a
    if isinstance(out, (list, tuple)):
        return type(out)(_read_only(x) for x in out)
    return out


class _Served:
    """The write guard and the plain copies of a served read's arrays (`_read_only`)."""

    _plain: type

    def __setitem__(self, index, value):
        if not self.flags.writeable:
            from palladion.compat import idioms

            idioms.idiom("Mobject", "points")
        super().__setitem__(index, value)

    def copy(self, order="C"):
        return np.ndarray.copy(self, order).view(self._plain)

    def __copy__(self):
        return self.copy()

    def __deepcopy__(self, memo):
        return self.copy()  # its components are numbers and immutable, interned expressions: kept as they are


class ServedVector(_Served, Vector):
    _plain = Vector


class ServedStatic(_Served, Static):
    _plain = Static


def _same(r: Read, q: Read) -> bool:
    return (r.handle() is q.handle() and r.site == q.site and r.shape == q.shape
            and np.array_equal(r.points, q.points))  # each set of points and members read is proved


def copy_world_reads(node, copied, memo):
    """A live endpoint is a local literal times a world read. When redirecting
    that read, prove the literal against the copy too, not just the original."""
    for read in _READS.get(node, ()):
        h = read.handle()
        other = memo.get(id(h)) if h is not None else None
        if (other is None or other.node is not copied or not np.array_equal(other._pts, read.points)
                or _shape(h) != read.shape):
            raise PointsReadRefused(read.site, f"{read.method} uses local points that the copy does not preserve. "
                                    "Copy the path first, then attach the follower to the copied path.")
        r = Read(other, read.points, read.method, read.site, _shape(other))
        reads = _READS.setdefault(copied, [])
        if not any(_same(r, q) for q in reads):
            reads.append(r)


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
    read = _implementation(type(real), ctx.method)
    if not any(read is _RESOLVED.get(path) for path in READS.get(ctx.method, ())):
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
            raise PointsReadRefused(
                r.site, f"{r.method} reads the points of {h if h is not None else node.type_name!r} "
                f"as constant geometry (its own points under its node's transform at each instant), and {cause}: it "
                "changed after they were proved, while the wire was being written (a function the writing calls, "
                "such as a trail's resolver). Make the change before the scene is written")


# `PropertyId` -> its name as a node property (`KEEPS_GEOMETRY`'s spelling).
_PROP_NAMES = {v: "".join("_" + ch.lower() if ch.isupper() else ch for ch in k).lstrip("_")
               for k, v in vars(fb.PropertyId).items() if not k.startswith("_") and isinstance(v, int)}
_KEEPS_IDS = frozenset(v for v, k in _PROP_NAMES.items() if k in KEEPS_GEOMETRY)


class _Written:
    """The written composition's nodes, as the second stage reads them: parents, tracks by
    node, and what each captured outline is drawn by, from and to."""

    def __init__(self, comp):
        self.comp, self.graph = comp, comp.Expr()
        n = comp.NodesLength()
        self.parent = [comp.Nodes(i).Parent() for i in range(n)]
        self.embedding = [comp.Nodes(i).Embedding() for i in range(n)]
        self.children: dict[int, list] = {}
        for i, p in enumerate(self.parent):
            self.children.setdefault(p, []).append(i)
        self.tracks: dict[int, list] = {}
        for k in range(comp.TracksLength()):
            t = comp.Tracks(k)
            self.tracks.setdefault(t.Node(), []).append(t.Property())
        self.morphed: set[int] = set()  # every node that draws a captured outline, or that one is drawn from or to
        for i in range(n):
            node = comp.Nodes(i)
            for alternate in self._alternates(node):
                if alternate.SourceType() != fb.PathSource.LinearPath:
                    continue
                path = _as(fb.LinearPath, alternate.Source())
                if (captured := path.Captured()) is not None:
                    self.morphed |= {i, captured.Source().Node(), captured.Target().Node()}

    @staticmethod
    def _alternates(node) -> list:
        if node.KindType() == fb.NodeKind.Glyph:
            glyph = _as(fb.Glyph, node.Kind())
            return [glyph.Outlines(i) for i in range(glyph.OutlinesLength())]
        if node.KindType() == fb.NodeKind.Path2D:
            path = _as(fb.Path2D, node.Kind())
            if path.SourceType() == fb.PathSource.PathSwitch:
                switch = _as(fb.PathSwitch, path.Source())
                return [switch.Alternates(i) for i in range(switch.AlternatesLength())]
        return []

    def subtree(self, i: int) -> set[int]:
        out, stack = set(), [i]
        while stack:
            k = stack.pop()
            if k not in out and 0 <= k < len(self.parent):
                out.add(k)
                stack.extend(self.children.get(k, ()))
        return out

    def on_card(self, index: int) -> bool:
        """Whether node `index` lies on an in-world card above it: the renderer's
        (scene.cpp's Preparer::node), the nearest node from `index` up that
        sets an embedding, is PlanarInWorld and is not `index` itself. The renderer draws
        what lies below a card by the product below it flattened to the card's plane, not
        by the world transform the read takes."""
        k = index
        while self.embedding[k] == fb.Embedding.Inherit and self.parent[k] >= 0:
            k = self.parent[k]
        return k != index and self.embedding[k] == fb.Embedding.PlanarInWorld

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
        if self.on_card(index):
            return "it is written on an in-world card above it, whose plane flattens what lies below it"
        k = index
        while 0 <= k < len(self.parent):
            who = "it" if k == index else f"the {(self.comp.Nodes(k).TypeName() or b'node').decode()} above it"
            for pid in self.tracks.get(k, ()):
                if pid not in _KEEPS_IDS:
                    return f"{who} has a track of its {_PROP_NAMES.get(pid, f'property {pid}')} written"
            k = self.parent[k]
        if self.subtree(index) & self.morphed:
            return "a morph written draws from it or to it"
        return None


def _as(kind, table):
    out = kind()
    out.Init(table.Bytes, table.Pos)
    return out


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
    if not _READS.keys():
        return
    tree = _subtree(root)
    served = [(n, r) for n in tree for r in _READS.get(n, ())]
    if not served:
        return
    morphed = set()  # every node that draws a captured outline, or that one is drawn from or to
    for n in tree:
        for d in getattr(n, "drawings", ()):
            morphed |= {id(n), id(d.source.node), id(d.target.node)}
    for node, r in served:
        _prove(node, r, done, morphed)


def _prove(node, r: Read, done, morphed: set) -> None:
    h = r.handle()
    head = (f"{r.method} reads the points of {h if h is not None else node.type_name!r} "
            "as constant geometry (its own points under its node's transform at each instant)")
    if h is None or h.__dict__.get("node") is not node:
        raise PointsReadRefused(r.site, f"{head}, and that handle no longer stands for the node the scene draws: "
                                "what the read took cannot be compared with it. Keep the handle the read was made "
                                "on, and add that one to the scene")
    from .embed import _card_above

    card = _card_above(node)
    if card is not None:
        raise PointsReadRefused(
            r.site,
            f"{head}, and it is drawn on an in-world card ({card.type_name!r} above it), whose plane flattens what "
            "lies below it: the drawn path is not its points under the transform the read takes. Read a handle "
            "drawn on the screen, outside the card")
    untrusted = done.replacements.untrusted if isinstance(done, _Compiled) else ()
    if untrusted:
        raise PointsReadRefused(
            r.site,
            f"{head}, and the scene plays a replacement that is not the SDK's own ({'; '.join(untrusted)}): a read of "
            "points is served only against the SDK's own `replaces`, so this scene serves none. Make the swap with "
            "the SDK's transforms (`ReplacementTransform`, `Transform`), whose replacements the proof reads")
    verbs, points = _lowered(r.points)
    got_v, got_p = getattr(node, "verbs", None), getattr(node, "points", None)
    if not (isinstance(got_v, np.ndarray) and got_v.dtype == np.uint8 and np.array_equal(got_v, verbs)
            and isinstance(got_p, np.ndarray) and got_p.dtype == np.float64 and np.array_equal(got_p, points)):
        raise PointsReadRefused(r.site, f"{head}, and the path the scene draws for it is not those points (an edit "
                                "after that line, of it or of a copy sharing its node): the read holds the points "
                                f"as they were. Write the edit of {h!r} before the read")
    if _shape(h) != r.shape:
        raise PointsReadRefused(r.site, f"{head}, and its members or tips changed after that line: the read took "
                                "them as they were. Change them before the read")
    cause = _change(node, done, morphed)
    if cause is not None:
        raise PointsReadRefused(r.site, f"{head}, and the geometry changes: {cause}. Read a copy that nothing "
                                f"reshapes (`{type(h).__name__.lower()}.copy()`, made before the change), placed "
                                "where the read needs it")


def _at(x) -> str:
    site = getattr(x, "site", None)
    return f" at {site[0]}:{site[1]}" if site and site[1] > 0 else ""


def _change(node, done, morphed: set) -> str | None:
    """What may change `node`'s path in this scene, in words; None where nothing can."""
    mine = {id(n) for n in _subtree(node)}
    for item, touched in done.morphs if isinstance(done, _Compiled) else ():
        if touched is None or mine & touched:
            return f"{type(item).__name__}{_at(item)} morphs it"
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
    if mine & morphed:
        return "a morph of the scene draws from it or to it"
    if done is _MISSING:
        return "the scene is being compiled and its animations were not handed to this proof (an internal error)"
    return None


def _morphs(compiler) -> list:
    """`(item, ids of the nodes it touches)` for each item of the timeline, a group
    included, whose replacements (the compile's one answer, `compiler.replacements`) are not
    empty: every node it names, either side, with what each draws, and for each change of
    shape what it draws in and what it takes outlines from. None where that cannot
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
    shapes = compiler.__dict__.get("shapes")
    return out + ([] if shapes is None else [(s.item, shapes.touched(s)) for s in shapes.all])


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
