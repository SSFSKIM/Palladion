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

- **Who makes it.** `view_group(scene)` makes it on first call (inside a compile, in its
  transaction, so it goes with the rollback). The camera's Manim-named surface (`V7`'s
  `scene.camera.frame`) and its animations (`V5`) write its scale and translation, through
  `set_frame` and `frame_changes`; anything else written on it is refused. A scene has at
  most one.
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
  the group itself answers the identity: the frame's own place is its properties. A box
  read of the root is the group's (the one box). Where the camera is still and the group
  is not put in, a read of it is folded to what it would answer.
- **What the group may hold.** Only screen 2D content: a scene whose camera moves and that
  holds an in-world card, `Curve3D` content, a `Surface`, a `Camera` or a `Light`, or
  whose root is in-world content the group would inherit, is refused before the wire,
  naming the node (`Composition.view_group`'s validation refuses the same).
- **The package's mark.** `emit` names the group as the package's view group
  (`Composition.view_group`, `V1`), so the stroke's test of coincident ends reads scene
  units through the transforms below it, and the engine checks what the group holds,
  where its reads are framed and that it and its holders are not laid out or turned.
- **Strokes under zoom.** The pinned Manim thickens strokes as the frame shrinks (its line
  width is in scene units). The engine multiplies a stroke's width by the inherited
  `StrokeScale`, so `emit` writes the group's scale (its x factor, read where it is
  animated) into the group's `stroke_scale`, and refuses a frame stretched unevenly in x
  and y, which one width cannot follow, or of a height that is not positive: a zoom's
  rate stays in [0, 1] (`_IN_UNIT`), so its height stays between two positive ones.
"""

from __future__ import annotations

from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion import rate as _rate
from palladion.core import Group, Node
from palladion.ir.schema_fb import ExprOp

VIEW_TYPE = "View"

_TRANSFORM = ("translation", "rotation", "angle", "scale")
_DEFAULTS = {"translation": (0.0, 0.0, 0.0), "rotation": (0.0, 0.0, 0.0, 1.0), "angle": (0.0,),
             "scale": (1.0, 1.0, 1.0)}
_SPATIAL = ("world", "anchor_box", "points_box")
# `palladion.rate`'s functions that map [0, 1] into [0, 1] (a test samples them): the rates
# a zoom takes, its height kept between its two ends.
_IN_UNIT = tuple(getattr(_rate, n) for n in (
    "linear", "smooth", "smoothstep", "smootherstep", "smoothererstep", "rush_into", "rush_from", "slow_into",
    "double_smooth", "there_and_back", "there_and_back_with_pause", "lingering", "exponential_decay",
    *(f"ease_{w}_{k}" for w in ("in", "out", "in_out")
      for k in ("sine", "quad", "cubic", "quart", "quint", "expo", "circ", "bounce"))))


def view_group(scene) -> Node:
    """The scene's view group, made on first call (internal: the camera's surface calls it)."""
    g = scene.__dict__.get("_view")
    if g is None:
        g = scene._view = Group(type_name=VIEW_TYPE)
        try:  # made by an animation during the compile: rolled back with it
            scene.core.enroll(g)
        except RuntimeError:  # no compile in progress (`Scene.enroll`'s refusal outside one)
            pass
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
    if g is None:
        return
    root = scene.core.root
    _camera_channels_only(g)
    moved = _moved(g)
    if not moved:
        _elide(root, g)
        return
    if g.parent is not None or g.children:
        raise ValueError("the view group is placed by the compile alone: nothing else attaches it or puts nodes "
                         "under it")
    if root.stated_properties() or root.clips():
        raise ValueError("internal: the scene's root states nothing (it is the identity, with stroke scale 1), and "
                         "the view group hangs directly from it")
    _screen_only(root, moved)
    _stroke_scale(g)
    content = list(root.children)
    for c in content:
        c.parent = g
    g.children[:] = content
    g.parent = root
    root.children[:] = [g]
    _choose_frames(root, g)
    scene.core.view_group = g  # the package's mark (`Composition.view_group`), rolled back with the compile


_CAMERA = ("translation", "scale")


def _camera_channels_only(g: Node) -> None:
    """The view group's transform is the camera's: only its scale and translation are
    written (by `set_frame` and `frame_changes`), anything else, in a value or a clip, is
    refused. A turn of the frame does not turn the pinned Manim's picture (its camera reads
    the frame's box), and the engine refuses a Rotation on the group."""
    written = [n for n in g.stated_properties() if n not in _CAMERA]
    written += [c.prop.name for c in g.clips() if c.prop.name not in _CAMERA and c.prop.name not in written]
    if written:
        raise NotImplementedError(
            f"the 2D camera's view group has {', '.join(written)} written on it: the camera is its frame's centre "
            "and height alone (Manim's picture never turns or fades with its frame); move the camera with "
            "set_frame or frame_changes, and write nothing else on its group")


def _elide(root: Node, g: Node) -> None:
    """A still camera's group is not put in, so a read of it answers what it would: a
    property its value (the identity's, or a value stated on it, which is the default),
    its world transform the identity, and its box the root's (it would hold every child of
    the root, at the identity); a read framed at it is framed at the root."""
    from palladion.core.nodes import Prop

    names = {p.pid: name for name in dir(type(g)) if isinstance(p := getattr(type(g), name, None), Prop)}

    def leaf(e):
        if e.op != ExprOp.Read:
            return None
        o = e.owner
        if o.node is not g:  # a read framed at the group answers at the root, which it would hang from
            return X.read(replace(o, frame=root)) if o.frame is g else None
        if o.channel == "property":
            v = g.base(names[o.property])
            v = v[o.component] if isinstance(v, tuple) else v
            return v if isinstance(v, X.Expr) else X.const(float(v))
        if o.channel == "world":
            return X.const(1.0 if o.component in (0, 5, 10, 15) else 0.0)
        return X.read(replace(o, node=root, frame=None if o.frame is None else root))

    _replace_reads(root, leaf)


def _screen_only(root: Node, moved: list[str]) -> None:
    """Refuses what the view group cannot hold: anything but screen 2D content."""
    from palladion.core import Camera, Light, Surface

    kinds = {Surface: "a Surface", Camera: "a Camera", Light: "a Light"}
    own = {Node.EMBEDDINGS["planar_in_world"]: "on an in-world card (PlanarInWorld)",
           Node.EMBEDDINGS["curve_3d"]: "Curve3D content"}.get(root.embedding)
    if own is not None:  # the group would inherit it
        raise NotImplementedError(
            f"the 2D camera moves ({', '.join(moved)}), and the scene's root is {own}, which the camera's view "
            "would inherit: the camera's view holds screen 2D content only; keep the 2D camera still in a scene "
            "with 3D or in-world content")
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
            "evenly and by a positive factor, one for its width and its height: set it with set_frame(scene, "
            "center, height) and animate it with frame_changes")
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
    one value for x and y, and its translation `-k · center`. A centre that follows a
    value (an expression) is taken at the magnification in effect, the group's scale read
    live, so a zoom keeps it centred during the zoom and after it. A height not given
    keeps the zoom, which must be a positive number."""
    from palladion.mobject.values import fold

    g = view_group(scene)
    if height is None:
        k = fold(g.base("scale")[0])  # kept as it is
        if isinstance(k, X.Expr) or not k > 0:
            raise ValueError(f"the camera's frame keeps its zoom where no height is given, and its zoom is not a "
                             f"positive number ({k!r}): give the frame's height, set_frame(scene, center=..., "
                             "height=<a positive number>)")
    else:
        h = float(height)
        if not h > 0:
            raise ValueError(f"the camera's frame has a positive height, not {h}: zoom by a positive factor")
        k = frame_height(scene) / h
    c = frame_of(scene)[0] if center is None else (fold(center[0]), fold(center[1]))
    g.scale = (k, k, 1.0)
    if any(isinstance(x, X.Expr) for x in c):  # followed: at the magnification in effect
        live = g.read("scale", 0)
        g.translation = (-live * c[0], -live * c[1], 0.0)
    else:
        g.translation = (-k * c[0], -k * c[1], 0.0)
    scene._view_centre = c


def frame_of(scene) -> tuple[tuple, float]:
    """The frame's centre and height as the group's bases place it: numbers, or
    expressions where the camera follows a read."""
    from palladion.mobject.values import fold

    g = scene.__dict__.get("_view")
    if g is None:
        return (0.0, 0.0), frame_height(scene)
    k = fold(g.base("scale")[0])
    t = [fold(x) for x in g.base("translation")]
    if _followed(g) and scene.__dict__.get("_view_centre") is not None:  # the centre set_frame followed
        return scene.__dict__["_view_centre"], fold(frame_height(scene) / k)
    return (fold(-t[0] / k), fold(-t[1] / k)), fold(frame_height(scene) / k)


def _followed(g: Node) -> bool:
    """Whether the group's translation follows a value (`set_frame`'s followed centre, at
    the group's scale read live)."""
    from palladion.mobject.values import fold

    return any(isinstance(fold(x), X.Expr) for x in g.base("translation"))


def frame_changes(scene, *, center=None, height=None, rate=None) -> list:
    """The changes that take the camera's frame from where it is when they start to
    centre `center` and height `height` (either kept where not given), as Manim's
    `camera.frame.animate.move_to(c).set(height=h)` does: Manim interpolates the frame's
    points, so the centre and the height are linear in the (rated) progress, and the
    magnification `k = H / h` is not. `rate(p)` is that progress (linear when None), one
    of `palladion.rate`'s that stay in [0, 1] (`_IN_UNIT`, by identity), so the height
    `(1 - r) h0 + r h1` stays between two positive ones. The group's scale is `(k, k, 1)`
    and its translation `-k · c`, the start read from the group's current values (its
    scale captured at the start); a followed centre (`set_frame`) is kept where no centre
    is given, at the magnification in effect."""
    from .animation import Change

    g, H = view_group(scene), frame_height(scene)
    r = (lambda p: p) if rate is None else rate
    h1 = None if height is None else float(height)
    c1 = None if center is None else (float(center[0]), float(center[1]))
    if h1 is not None and not h1 > 0:
        raise ValueError(f"the camera's frame has a positive height, not {h1}: zoom by a positive factor")
    if h1 is not None and rate is not None and not any(rate is f for f in _IN_UNIT):
        raise ValueError(
            f"the camera's frame zooms by the rate {getattr(rate, '__name__', rate)!r}, which is not known to stay in "
            "[0, 1]: its height (1 - r(p)) h0 + r(p) h1 could overshoot through 0, which turns the picture over, and "
            "the start height h0 is the frame's when the animation starts, which the build's solve places; remove "
            "`rate_func` (Manim's default, `smooth`)")

    def k_at(p, k0):
        if h1 is None:
            return k0
        h0, q = H / k0, r(p)
        return H / ((1 - q) * h0 + q * h1)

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
    if c1 is not None or (h1 is not None and not _followed(g)):  # a followed centre follows the scale itself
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
        x, y, z = (fold(_plain(c)) for c in v)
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

    x = fold(_plain(g.base("scale")[0]))
    why = "its scale is not a positive number (an expression)" if isinstance(x, X.Expr) else form(
        tuple(g.base("scale")))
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


def _plain(v):
    """`v` with a selection whose two branches are one value replaced by that value (a
    group's lowering selects a change's end value at progress 1, which for an even zoom is
    the same zoom), through selections of selections."""
    from palladion.mobject.values import fold

    if not isinstance(v, X.Expr) or v.op != ExprOp.Select:
        return v
    a, b = _plain(v.args[1]), _plain(v.args[2])
    if a is b:
        return a
    fa, fb = fold(a), fold(b)
    if not isinstance(fa, X.Expr) and not isinstance(fb, X.Expr) and fa == fb:
        return a
    return v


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
    coordinates. A read framed at `g` or below it is left as written. A box read of the
    root is the group's in its own coordinates: the root holds only the group, at the
    identity, so the two are one box (the engine refuses a box of a node holding the
    group). A World read of the root is its own identity, left as written."""
    content = {id(n) for n in _subtree(g)}

    def leaf(e):
        if e.op != ExprOp.Read or e.owner.channel not in _SPATIAL:
            return None
        o = e.owner
        if o.node is root and o.channel != "world" and (o.frame is None or o.frame is root):
            return X.read(replace(o, node=g, frame=g))
        if id(o.node) in content and (o.frame is None or o.frame is root):
            return X.read(replace(o, frame=g))
        return None

    _replace_reads(root, leaf)


def _replace_reads(root: Node, leaf) -> None:
    """Each read in any value the nodes under `root` hold (their properties, geometry,
    layout members and clips) replaced by `leaf(read)` where that is not None."""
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
