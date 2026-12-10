"""The 2D camera's content group (C3 AD6, "A read answers in a named ancestor's
coordinates"; AD4, "A stroke's closed end is the engine's"; owner V3).

A scene's 2D content hangs from one view group whose transform is the 2D camera's
(Manim's `MovingCameraScene`, `self.camera.frame`): moving or zooming the frame moves the
content the other way. The group is structure of the package only. Authoring, the
hand-over and the compile never see it in the tree: what they compute in the scene's
coordinates is Manim's (pre-camera) coordinates, as a top-level node's base is. `emit`
puts it in where the compile has finished, inside `compile.wire`'s rolled-back
transaction, and only when its transform is not the identity (a clip on it, or a stated
value other than the default), so a scene whose camera never moves emits the bytes it
emitted before the group existed.

- **Who makes it.** `view_group(scene)` makes it on first call. The camera's Manim-named
  surface (`V7`'s `scene.camera.frame`) and its animations (`V5`) write its transform. A
  scene has at most one.
- **What hangs from it.** Every child of the scene's root, in order. Nothing stays
  outside it: content Manim adds to the frame is ordinary content that follows the frame
  (`V7`'s, under the group).
- **Which frame a read answers in.** No read site chooses. Every World or box read the SDK
  writes without a frame means the scene's coordinates, so where the group is put in,
  each such read of a node under it answers in the group's coordinates (`Read.frame`), and
  a moving camera changes no read of camera content. A read of a node outside the scene's
  tree (a tracker's own), of the group or of the root, or one already given a frame, is
  left as written.
- **What the group may hold.** Only screen 2D content: a scene whose camera moves and that
  holds an in-world card, `Curve3D` content, a `Surface`, a `Camera` or a `Light` is
  refused before the wire, naming the node (`Composition.view_group`'s validation refuses
  the same).
- **Until the package marks the view group** (`V1`'s engine half: the mark on
  `Composition`, its writer and `curve::scene_map`), the stroke's closure test would read
  the camera through the draws' transforms (interface ledger, "The stroke's coincidence
  test reads scene units"). So a moved group is refused at the build by an internal guard
  (`_MARKED`), which the mark's commit removes; no author can reach it before then.
- **Strokes under zoom.** The pinned Manim thickens strokes as the frame shrinks (its line
  width is in scene units). The engine multiplies a stroke's width by the inherited
  `StrokeScale`, so `emit` writes the group's scale (its x factor, read where it is
  animated) into the group's `stroke_scale` unless something stated one, and refuses a
  frame stretched unevenly in x and y, which one width cannot follow.
"""

from __future__ import annotations

from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core import Group, Node
from palladion.ir.schema_fb import ExprOp

VIEW_TYPE = "View"
# The engine's half (the package's view mark) is not on trunk: a moved group is refused at
# the build until the mark's commit removes this guard.
_MARKED = False

_TRANSFORM = ("translation", "rotation", "angle", "scale")
_DEFAULTS = {"translation": (0.0, 0.0, 0.0), "rotation": (0.0, 0.0, 0.0, 1.0), "angle": (0.0,),
             "scale": (1.0, 1.0, 1.0)}
_SPATIAL = ("world", "anchor_box", "points_box")


def view_group(scene) -> Node:
    """The scene's view group, made on first call (internal: the camera's surface calls it)."""
    g = scene.__dict__.get("_view")
    if g is None:
        g = scene._view = Group(type_name=VIEW_TYPE)
    return g


def _moved(g: Node | None) -> list[str]:
    """What makes the group other than the identity: clips on its transform, and stated
    transform values other than the default."""
    if g is None:
        return []
    out = []
    for name in _TRANSFORM:
        if g.clips(name):
            out.append(f"{name} (animated)")
            continue
        v = g.stored(name)
        if v is None:
            continue
        v = v if isinstance(v, tuple) else (v,)
        if any(isinstance(x, X.Expr) for x in v) or tuple(float(x) for x in v) != _DEFAULTS[name]:
            out.append(name)
    return out


def emit(scene) -> None:
    """Puts the view group into the scene's tree, every child of the root under it, and
    has each read of camera content answer in its coordinates (the module's docstring).
    Runs inside `compile.wire`'s transaction, after the compile; does nothing while the
    camera has not moved."""
    g = scene.__dict__.get("_view")
    moved = _moved(g)
    if not moved:
        return
    root = scene.core.root
    if g.parent is not None or g.children:
        raise ValueError("the view group is placed by the compile alone: nothing else attaches it or puts nodes "
                         "under it")
    _screen_only(root, moved)
    _stroke_scale(g)
    if not _MARKED:
        raise NotImplementedError(
            f"internal guard: the 2D camera's view group is moved ({', '.join(moved)}), and the package cannot mark "
            "it until V1's view mark (Composition's view group, its writer and curve::scene_map) is on trunk; "
            "until then the stroke's closed-end test would read the camera through every draw")
    content = list(root.children)
    for c in content:
        c.parent = g
    g.children[:] = content
    g.parent = root
    root.children[:] = [g]
    _choose_frames(scene, g)


def _screen_only(root: Node, moved: list[str]) -> None:
    """Refuses what the view group cannot hold: anything but screen 2D content."""
    from palladion.core import Camera, Light, Surface

    kinds = {Surface: "a Surface", Camera: "a Camera", Light: "a Light"}
    for n in _subtree(root):
        if n is root:
            continue
        what = next((w for k, w in kinds.items() if isinstance(n, k)), None)
        if what is None and n.embedding == Node.EMBEDDINGS["planar_in_world"]:
            what = "an in-world card (PlanarInWorld)"
        if what is None and n.embedding == Node.EMBEDDINGS["curve_3d"]:
            what = "Curve3D content"
        if what is not None:
            raise NotImplementedError(
                f"the 2D camera moves ({', '.join(moved)}), and the scene holds {what}, {_name(n)}: the camera's "
                "view holds screen 2D content only, so it cannot carry 3D or in-world content; keep the 2D camera "
                "still in a scene with 3D or in-world content")


def _stroke_scale(g: Node) -> None:
    """Strokes thicken with the zoom, as the pinned Manim's do (its line width is in scene
    units): the group's `stroke_scale` is its scale's, unless something stated one. The
    stroker has one width, so a frame stretched unevenly in x and y is refused."""
    uneven = _uneven(g)
    if uneven:
        raise NotImplementedError(
            f"the 2D camera's frame is stretched unevenly in x and y ({uneven}): a stroke has one width, which "
            "cannot follow two zooms; zoom the frame evenly, by one factor for its width and its height")
    if g.stored("stroke_scale") is not None or g.clips("stroke_scale"):
        return
    if g.clips("scale"):
        g.stroke_scale = abs(g.read("scale", 0))
        return
    x = g.base("scale")[0]
    g.stroke_scale = abs(x) if isinstance(x, X.Expr) else abs(float(x))


def _uneven(g: Node) -> str | None:
    """Where the group's scale is, or may be, other in x than in y: its base, and each
    clip of it (a progress clip tried at a few points from an even current value)."""
    from palladion.mobject.values import fold

    def differ(v) -> bool:
        if v is None or not isinstance(v, tuple):
            return False  # FROM_CURRENT: the value before, checked there
        x, y = fold(v[0]), fold(v[1])
        if isinstance(x, X.Expr) or isinstance(y, X.Expr):
            return x is not y
        return x != y

    if differ(tuple(g.base("scale"))):
        return f"its scale is {tuple(g.base('scale'))}"
    for c in g.clips("scale"):
        if c.kind == "tween":
            if differ(c.start) or differ(c.end):
                return f"a tween of its scale at {c.site[0]}:{c.site[1]}"
            continue
        for p in (0.0, 0.5, 1.0):
            params = {0: p, 1: 1.5, 2: 1.5, 3: 1.0, 4: 0.5}
            out = X.substitute(c.expr, params)
            if differ(out):
                return f"a change of its scale at {c.site[0]}:{c.site[1]}"
    return None


def _subtree(n: Node) -> list[Node]:
    out, stack = [], [n]
    while stack:
        x = stack.pop()
        out.append(x)
        stack.extend(x.children)
    return out


def _exprs(v, out: list) -> list:
    """The expressions in `v`, through tuples, lists, dicts and object arrays."""
    if isinstance(v, X.Expr):
        out.append(v)
    elif isinstance(v, (tuple, list)):
        for x in v:
            _exprs(x, out)
    elif isinstance(v, dict):
        for x in v.values():
            _exprs(x, out)
    elif isinstance(v, np.ndarray) and v.dtype == object:
        for x in v.flat:
            _exprs(x, out)
    return out


def _mapped(v, new: dict):
    """`v` with each expression `e` replaced by `new[id(e)]`: new containers where
    anything changed, `v` itself where nothing did."""
    if isinstance(v, X.Expr):
        return new.get(id(v), v)
    if isinstance(v, (tuple, list)):
        xs = [_mapped(x, new) for x in v]
        if all(a is b for a, b in zip(xs, v, strict=True)):
            return v
        return type(v)(xs) if type(v) in (tuple, list) else type(v)(*xs)
    if isinstance(v, dict):
        out = {k: _mapped(x, new) for k, x in v.items()}
        return v if all(out[k] is v[k] for k in v) else out
    if isinstance(v, np.ndarray) and v.dtype == object:
        out = np.empty_like(v)
        changed = False
        for i, x in enumerate(v.flat):
            out.flat[i] = y = _mapped(x, new)
            changed = changed or y is not x
        return out if changed else v
    return v


def _choose_frames(scene, g: Node) -> None:
    """Every World or box read without a frame, of a node under `g`, in any value the
    scene's nodes and layout poses hold, answers in `g`'s coordinates."""
    content = {id(n) for n in _subtree(g)} - {id(g)}

    def leaf(e):
        if e.op == ExprOp.Read and e.owner.channel in _SPATIAL and e.owner.frame is None and id(e.owner.node) in content:
            return X.read(replace(e.owner, frame=g))
        return None

    new: dict[int, X.Expr] = {}

    def chosen(v):
        exprs = [e for e in _exprs(v, []) if id(e) not in new]
        if exprs:
            for e, r in zip(exprs, X.replace_leaves(exprs, leaf), strict=True):
                new[id(e)] = r
        return _mapped(v, new)

    for n in _subtree(g):
        if n is g:
            continue
        props = n.__dict__.get("_props")
        for pid, v in list((props or {}).items()):
            nv = chosen(v)
            if nv is not v:
                props[pid] = nv
        for attr, v in list(vars(n).items()):
            if attr in ("_props", "_clips", "parent", "children"):
                continue
            nv = chosen(v)
            if nv is not v:
                setattr(n, attr, nv)
        for c in n._clips:
            fields = (c.start, c.end, c.rate, c.expr, c.spring)
            nv = chosen(fields)
            if nv is not fields:
                c.start, c.end, c.rate, c.expr, c.spring = nv
    poses = scene.core._layout_poses
    for i, p in enumerate(poses):
        rate, sets = chosen(p.rate), chosen(p.sets)
        if rate is not p.rate or sets is not p.sets:
            poses[i] = replace(p, rate=rate, sets=sets)


def _name(n: Node) -> str:
    from palladion.mobject.membership import _label

    return _label(n)


__all__ = ["view_group", "emit", "VIEW_TYPE"]
