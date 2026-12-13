"""Reads of points on a live view, served where the geometry is constant (C3 V3).

A read of a path's points through `mob.live` or an updater's step (`get_start`,
`get_end`, `points` and an index of it, `get_anchors`, `point_from_proportion`, ...) is
the path's own points, which are numbers in its node's coordinates, under the node's
world transform at each instant (the `World` read). This holds only while nothing in
the scene changes those own points. The read is made while the author's line runs, so
it keeps what it took, by node, once it returns (`_READS`). The compile then proves,
for every node it draws, once every clip is written
(`check`), that the geometry stays constant. The proof fails closed: anything it cannot
classify counts as a change, and the read is refused at its own line.

What the read serves, per handle (`servable`): a constant path (a core `Path`) whose
points are the kernel's own (`VMobject`'s `_point_groups` and `_local_points`), with no
dash pattern, read live (not `.animate`'s or `at_start`'s captured reads), with no edit
recorded on its view or on an owner's view in the same step. Any other handle keeps the
refusal it had.

What the compile proves for every node read, and for each member of the family the read
reached (`check`):

- its handle still holds that node and the same points, and its family has the same
  members, as when the read was made;
- every clip on the node writes a property in `KEEPS_GEOMETRY` (its transform, paint,
  visibility, paint order). This is an allow-list: a warp (`geometry`), a trim
  (`trim_start`, `trim_end`), a dash offset and any property not named count as changes;
- its trim is whole at its base, and it has no dash pattern;
- no animation that swaps a node for a morph (`replaces()`) names it, on either side.

`point_from_proportion` walks Manim's length table of the path's points under the
linear part of the world transform at each instant (`movement._lengths_under`), so a
stretch gives Manim's proportion too.
"""

from __future__ import annotations

import weakref

import numpy as np

from palladion import expr as X

from .frame import add
from .values import Vector, fold, is_expr

# The node properties whose clips leave a path's own points as they are.
KEEPS_GEOMETRY = frozenset((
    "translation", "rotation", "angle", "scale",  # the transform: the World read carries it
    "opacity", "visible", "z_index", "paint_rank", "stroke_scale",
    "fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width"))

# node -> [Read]: what each served read took of the node, proved at the compile (`check`).
# Keyed by the node the World reads name, so a scene that reaches it through any handle
# proves it; a record holds no strong reference to a handle.
_READS: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


class Read:
    """One handle's points as one read took them."""

    __slots__ = ("handle", "points", "method", "site", "root", "family")

    def __init__(self, handle, points, method, site, root, family):
        self.handle, self.points, self.method, self.site = weakref.ref(handle), points, method, site
        self.root, self.family = weakref.ref(root), family


class _Reading:
    """A read in progress on a family of views: the method the author called, its line,
    the handle it was called on, and what it served so far (kept only if it returns)."""

    def __init__(self, method: str, root):
        self.method, self.site, self.root = method, X.call_site(), root
        self.family = _family_ids(root)
        self.staged: list = []  # (node, Read)


def serve(view, method: str, call):
    """`call()`, the read `method` on `view`, with its family's views serving their points
    (the outermost read names it). What it served is kept for the proof only if it
    returns; where it raises after serving a member (a family with one that is not
    served), it is run again unserved, so it raises the refusal it raised before."""
    vs = view._vs
    if vs.reading_points is not None:
        return call()
    ctx = vs.reading_points = _Reading(method, view._real)  # its line: the author's, outside the SDK
    try:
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
    return (r.handle() is q.handle() and r.root() is q.root() and r.site == q.site
            and np.array_equal(r.points, q.points))  # each set of points read is proved


def servable(view) -> bool:
    """Whether a read of `view`'s own points is served now (the module's docstring)."""
    from palladion.core import Path

    from .vmobject import VMobject

    vs = view._vs
    if getattr(vs, "reading_points", None) is None or vs.captured:
        return False
    real = view._real
    cls = type(real)
    node = real.__dict__.get("node")
    if type(node) is not Path or not isinstance(real, VMobject):
        return False
    if cls._point_groups is not VMobject._point_groups or cls._local_points is not VMobject._local_points:
        return False
    if real._expression_path or real._pts.dtype == object or getattr(node, "dash", None) is not None:
        return False
    return not view._ops and not any(ov._ops for ov in view._owner_views())


def local(view, anchors: bool = False) -> np.ndarray:
    """The path's own points (numbers, in its node's coordinates; its anchors, or every
    control point), staged for the proof."""
    from .membership import member_read

    real = view._real
    member_read(real)
    ctx = view._vs.reading_points
    ctx.staged.append((real.node, Read(real, real._pts.copy(), ctx.method, ctx.site, ctx.root, ctx.family)))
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
    if len(curves) < 4:
        raise Exception("point_from_proportion found no curve")
    p = point_at(curves, alpha, _lengths_under(curves, W))
    return mapped_rows(W, [p])[0]


def _family_ids(handle) -> tuple:
    from .membership import members_now

    out, stack = [], [handle]
    while stack:
        h = stack.pop()
        out.append(id(h))
        stack.extend(members_now(h)[::-1])
    return tuple(out)


# -- the proof, at the compile -------------------------------------------------------------
def check(compiler) -> None:
    """Refuses, at its own line, every served read of points of a node this scene draws
    whose geometry the scene may change (the module's docstring). Asked once every clip
    is written (on a still scene, once its base warps are)."""
    from .membership import reachable

    handles = compiler.__dict__.get("_reached")
    if handles is None:
        handles = reachable(list(compiler.s._handles) + compiler.s._timeline_handles())
    nodes, stack = {}, [h.node for h in handles if getattr(h, "node", None) is not None]
    while stack:  # every node the scene's handles reach, through any handle, and what each draws
        n = stack.pop()
        if id(n) not in nodes:
            nodes[id(n)] = n
            stack.extend(n.children)
    morphs = None
    for node in nodes.values():
        for r in _READS.get(node, ()):
            if morphs is None:
                morphs = _morphs(compiler)
            _prove(compiler, node, r, morphs)


def _prove(compiler, node, r: Read, morphs: list) -> None:
    h, root = r.handle(), r.root()
    head = (f"{r.method} at {r.site[0]}:{r.site[1]} reads the points of {h if h is not None else node.type_name!r} "
            "as constant geometry (its own points under its node's transform at each instant)")
    if h is None:
        raise NotImplementedError(f"{head}, and that handle is gone while the scene draws its node through another: "
                                  "its points cannot be compared with what the read took. Keep the handle the read "
                                  "was made on, and add that one to the scene")
    if h.__dict__.get("node") is not node or h._pts.dtype == object or not np.array_equal(h._pts, r.points):
        raise NotImplementedError(f"{head}, and they changed after that line, before the scene was built: the read "
                                  f"holds the points as they were. Write the edit of {h!r} before the read")
    if root is not None and _family_ids(root) != r.family:
        raise NotImplementedError(f"{head}, and the members of {root!r} changed after that line, before the scene "
                                  f"was built: the read took the members as they were. Change the members before "
                                  "the read")
    cause = _change(compiler, node, morphs)
    if cause is not None:
        raise NotImplementedError(f"{head}, and the geometry changes: {cause}. Read a copy that nothing reshapes "
                                  f"(`{type(h).__name__.lower()}.copy()`, made before the change), placed where "
                                  "the read needs it")


def _change(compiler, node, morphs: list) -> str | None:
    """What may change `node`'s own points in this scene, in words; None where nothing
    can (every clip on an allowed property, a whole trim, no dash, no morph)."""
    names = type(node)._prop_names()
    for clip in node.clips():
        prop = names.get(clip.prop.pid, "?")
        if prop in KEEPS_GEOMETRY:
            continue
        by = compiler.writers(node, prop) if prop != "?" else []
        if by:
            w = by[0]
            at = f" at {w.site[0]}:{w.site[1]}" if getattr(w, "site", None) and w.site[1] > 0 else ""
            return f"{type(w).__name__}{at} writes its {prop}"
        return f"a {clip.kind} clip of its {prop} (written at {clip.site[0]}:{clip.site[1]})"
    for prop, whole in (("trim_start", 0.0), ("trim_end", 1.0)):
        v = fold(node.base(prop)) if hasattr(node, prop) else whole
        if is_expr(v) or not isinstance(v, (int, float)) or float(v) != whole:
            return f"its {prop} is not {whole:g} (a part of it is drawn)"
    if getattr(node, "dash", None) is not None:
        return "it is dashed (its dashes are placed by length)"
    for item, nodes in morphs:
        if nodes is None or id(node) in nodes:
            at = f" at {item.site[0]}:{item.site[1]}" if getattr(item, "site", None) and item.site[1] > 0 else ""
            return f"{type(item).__name__}{at} morphs it"
    return None


def _morphs(compiler) -> list:
    """`(item, ids of the nodes it names)` for each animation that swaps a node for a morph
    (`replaces()`); None where those nodes cannot be read (it counts as naming every node)."""
    from palladion.timeline.animation import Animation

    from .handle import Mobject, family_nodes

    out = []
    for it in compiler.items:
        if not isinstance(it, Animation) or getattr(it, "animations", None):
            continue  # a group's replaces() are its members'
        try:
            pairs = list(it.replaces())
            if not pairs:
                continue
            named = [m for m in it._handles() if isinstance(m, Mobject)]
            named += [m for pair in pairs for m in pair if isinstance(m, Mobject)]
            out.append((it, {id(n) for n in family_nodes(named, type(it).__name__)}))
        except Exception:  # noqa: BLE001 - what cannot be read counts as a change
            out.append((it, None))
    return out


__all__ = ["KEEPS_GEOMETRY", "check", "local", "mapped_rows", "point_from_proportion", "serve", "servable",
           "world"]
