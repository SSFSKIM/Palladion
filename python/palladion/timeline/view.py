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
  each such read of the group or of a node under it (trackers included: the compile puts
  them on the scene), unframed or framed at the root, answers in the group's coordinates
  (`Read.frame`), wherever the value that holds it is written (the root's and the group's
  own values included): the engine refuses any other World or box read of camera content.
  A moving camera changes no read of camera content, and a camera that follows a read of
  its content (its translation an expression of it) never reads its own result. A read of
  the group itself answers the identity: the frame's own place is its properties.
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
    if root.stated_properties() or root.clips():
        raise ValueError("internal: the scene's root states nothing (it is the identity, with stroke scale 1), and "
                         "the view group hangs directly from it")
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
    _choose_frames(root, g)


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
    units). The group's `stroke_scale` is always one form, `abs(Read(group, Scale, 0))`,
    live, as its base, and nothing else: so it follows every way the camera moves (a
    tween, an expression, a runtime input), and a later stage that drops the group's own
    stroke scale (`V7`'s plane lines, `V8`'s footprints) can see from the package that it
    equals the magnification. The stroker has one width, so a frame stretched unevenly in
    x and y is refused."""
    uneven = _uneven(g)
    if uneven:
        raise NotImplementedError(
            f"the 2D camera's frame is not one positive zoom ({uneven}): a stroke has one width, which cannot "
            "follow two zooms, and a frame's width and height are extents, never 0 or negative; zoom the frame "
            "evenly and by a positive factor, one for its width and its height")
    if g.stored("stroke_scale") is not None or g.clips("stroke_scale"):
        raise ValueError("internal: the view group's stroke_scale is the compile's (the group's scale, read); "
                         "write the camera's zoom on its scale only")
    g.stroke_scale = stroke_scale_of(g)


def stroke_scale_of(g: Node) -> X.Expr:
    """The one form of the view group's stroke scale: the absolute value of its scale's x
    component, read live."""
    return abs(g.read("scale", 0))


# -- the camera's frame, for the camera's surface (`V7`) and animations (`V5`) -------------
def frame_height(scene) -> float:
    return float(scene.core.frame_size[1])


def set_frame(scene, center=None, height: float | None = None) -> None:
    """Places the camera's frame (Manim's `camera.frame`): its centre `center` (x, y;
    numbers or expressions, so a camera can follow a read of its content) and height
    `height` (a positive number) in the scene's coordinates, either kept where not given.
    The group's scale is the magnification `k = H / height` (H the scene's frame height),
    one value for x and y, and its translation `-k · center`."""
    from palladion.mobject.values import fold

    g = view_group(scene)
    c0, h0 = frame_of(scene) if center is None or height is None else (None, None)
    c = c0 if center is None else (fold(center[0]), fold(center[1]))
    h = h0 if height is None else float(height)
    if not h > 0:
        raise ValueError(f"the camera's frame has a positive height, not {h}: zoom by a positive factor")
    k = frame_height(scene) / h
    g.scale = (k, k, 1.0)
    g.translation = (-k * c[0], -k * c[1], 0.0)


def frame_of(scene) -> tuple[tuple[float, float], float]:
    """The frame's centre and height as the group's bases place it (numbers only)."""
    g = scene.__dict__.get("_view")
    if g is None:
        return (0.0, 0.0), frame_height(scene)
    k = float(g.base("scale")[0])
    t = g.base("translation")
    return (-float(t[0]) / k, -float(t[1]) / k), frame_height(scene) / k


def frame_changes(scene, *, center=None, height=None, rate=None) -> list:
    """The changes that take the camera's frame from where it is when they start to
    centre `center` and height `height` (either kept where not given), as Manim's
    `camera.frame.animate.move_to(c).set(height=h)` does: Manim interpolates the frame's
    points, so the centre and the height are linear in the (rated) progress, and the
    magnification `k = H / h` is not. `rate(p)` is that progress (linear when None).
    The group's scale is `(k, k, 1)` and its translation `-k · c`, the start read from
    the group's current values (its scale captured at the start)."""
    from .animation import Change

    g, H = view_group(scene), frame_height(scene)
    r = (lambda p: p) if rate is None else rate
    h1 = None if height is None else float(height)
    c1 = None if center is None else (float(center[0]), float(center[1]))
    if h1 is not None and not h1 > 0:
        raise ValueError(f"the camera's frame has a positive height, not {h1}: zoom by a positive factor")

    def k_at(p, k0):
        if h1 is None:
            return k0
        h0 = H / k0
        return H / (h0 + r(p) * (h1 - h0))

    def scale(p, cur):
        k = k_at(p, cur[0])
        return (k, k, 1.0)  # one object for x and y

    def translation(p, cur):
        k0 = g.read("scale", 0, captured=True)
        c = [-cur[0] / k0, -cur[1] / k0]
        if c1 is not None:
            c = [c[i] + r(p) * (c1[i] - c[i]) for i in range(2)]
        k = k_at(p, k0)
        return (-k * c[0], -k * c[1], 0.0)

    out = []
    if h1 is not None:
        out.append(Change(g, "scale", scale))
    if h1 is not None or c1 is not None:
        out.append(Change(g, "translation", translation))
    return out


def _uneven(g: Node) -> str | None:
    """Where the group's scale is not one magnification, by structure: x and y one object
    (one number, or one interned expression) and z the constant 1, in its base and in
    every clip that writes it; where x is not positive (a frame of height 0, or a mirror),
    at its base, a tween's ends and a progress clip tried at a few points."""
    from palladion.mobject.values import fold

    def form(v) -> str | None:
        if not isinstance(v, tuple):
            return None  # FROM_CURRENT: the value before, checked there
        x, y, z = (fold(c) for c in v)
        if isinstance(x, X.Expr) or isinstance(y, X.Expr):
            if x is not y:
                return "x and y differ"
        elif x != y:
            return "x and y differ"
        if isinstance(z, X.Expr) or z != 1.0:
            return "z is not 1"
        if not isinstance(x, X.Expr) and not x > 0:
            return "its scale is not positive"
        return None

    def where(c) -> str:
        return f"a change of its scale at {c.site[0]}:{c.site[1]}"

    why = form(tuple(g.base("scale")))
    if why:
        return f"{why}: its scale is {tuple(g.base('scale'))}"
    for c in g.clips("scale"):
        if c.kind == "tween":
            for end in (c.start, c.end):
                why = form(end)
                if why:
                    return f"{why}: {where(c)}"
            continue
        if c.kind not in ("progress", "expr") or len(c.expr) != 3:
            return f"its scale is written by a {c.kind} clip: {where(c)}"
        why = form(tuple(c.expr))
        if why == "its scale is not positive" or why is None:
            for p in (0.0, 0.5, 1.0):  # the current value one even, positive magnification
                why = form(X.substitute(c.expr, {0: p, 1: 1.5, 2: 1.5, 3: 1.0, 4: 0.5}))
                if why:
                    break
        if why:
            return f"{why}: {where(c)}"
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


def _choose_frames(root: Node, g: Node) -> None:
    """Every World or box read of `g` or a node under it, unframed or framed at the root
    (its one ancestor), in any value the scene's nodes hold (their properties, geometry,
    layout members and clips; the root's and `g`'s own included), answers in `g`'s
    coordinates. A read framed at `g` or below it is left as written."""
    content = {id(n) for n in _subtree(g)}

    def leaf(e):
        if e.op == ExprOp.Read and e.owner.channel in _SPATIAL and id(e.owner.node) in content \
                and (e.owner.frame is None or e.owner.frame is root):
            return X.read(replace(e.owner, frame=g))
        return None

    new: dict[int, X.Expr] = {}

    def chosen(v):
        exprs = [e for e in _exprs(v, []) if id(e) not in new]
        if exprs:
            for e, r in zip(exprs, X.replace_leaves(exprs, leaf), strict=True):
                new[id(e)] = r
        return _mapped(v, new)

    for n in _subtree(root):
        props = n.stated_properties()
        framed = {name: chosen(v) for name, v in props.items()}
        if any(framed[k] is not props[k] for k in props):
            n.replace_stated_properties(framed)
        for attr, v in list(vars(n).items()):  # its geometry and layout members (`points`, `layout_item`, ...)
            if attr.startswith("_") or attr in ("parent", "children"):
                continue
            nv = chosen(v)
            if nv is not v:
                setattr(n, attr, nv)
        for c in n.clips():
            fields = (c.start, c.end, c.rate, c.expr, c.spring)
            nv = chosen(fields)
            if nv is not fields:
                c.start, c.end, c.rate, c.expr, c.spring = nv
    # A layout pose's values are not reached: the core has no public read of a scene's poses,
    # and nothing the SDK writes into one reads a place (a rate, lengths).


def _name(n: Node) -> str:
    from palladion.mobject.membership import _label

    return _label(n)


__all__ = ["view_group", "emit", "set_frame", "frame_of", "frame_changes", "stroke_scale_of", "frame_height",
           "VIEW_TYPE"]
