"""The 2D camera's content group (C3 AD6, "A read answers in a named ancestor's
coordinates"; AD4, "A stroke's closed end is the engine's"; owner V3).

A scene's 2D content hangs from one view group whose transform is the 2D camera's
(Manim's `MovingCameraScene`, `self.camera.frame`): moving or zooming the frame moves the
content the other way. The group is structure of the package only. Authoring, the
hand-over and the compile never see it in the tree: what they compute in the scene's
coordinates is Manim's (pre-camera) coordinates, as a top-level node's base is. `emit`
puts it in where the compile has finished, inside `compile.wire`'s rolled-back
transaction, and only when its transform is not the identity (a clip on it, or a stated
value other than the default) or something is held in the frame, so a scene whose camera
never moves emits the bytes it emitted before the group existed.

- **A view of a part of the picture** (`P.View(window)`, `mobject/inset.py`) has a frame of its own: a group with nothing in it,
  whose transform is that view's as the group's is the scene's, and which the engine puts in the group's place for the view. So
  where there is one the group is put in for a still camera too, and the frames go beside it.
- **Who makes it, and who writes it.** `view_group(scene)` makes it on first call (inside a
  compile, in its transaction, so it goes with the rollback). Only the camera's calls write
  it: `set_frame` (its scale and translation) and the changes `frame_changes` returns, for
  the camera's Manim-named surface (`V7`'s `scene.camera.frame`) and its animations (`V5`).
  What they write is marked, by identity (`_marks`), and anything on the group that is not
  marked is refused, closed by default: a value a handle or an assignment stated, a clip of
  an animation of its own, `follow`, a tween. So its zoom is one positive number for x and
  y by construction, and `frame_of` reads the frame back from the group's values. A scene
  has at most one.
- **What hangs from it.** Every child of the scene's root, in order, but what is done to the
  finished picture (`scene.camera.add_effects`, and the textures it reads), which stays a child of the
  root, and what is held in the frame (`mob.fix_in_frame()`, `mobject/in_frame.py`): that stays one too, after
  the group, so the camera changes nothing of it and it is painted over the picture. With
  something held the group is put in for a still camera too: the held stand over the
  picture's `z_index` whether the camera moves or not.
- **Which frame a read answers in.** No read site chooses. Every World or box read the SDK
  writes without a frame means the scene's coordinates, so where the group is put in,
  each such read of a node under it (trackers included: the compile puts them on the
  scene), unframed or framed at the root, answers in the group's coordinates
  (`Read.frame`), wherever the value that holds it is written (the root's included): the
  engine refuses any other World or box read of camera content.
  A moving camera changes no read of camera content, and a camera that follows a read of
  its content (its translation an expression of it) never reads its own result. A box read
  of the root, unframed or framed at the root, is the group's (the one box). The group is
  read once only, by its zoom (`zoom_of`: its scale's x, for strokes, a followed centre,
  the camera's changes and `V7`'s plane lattice); any other read naming it, as the node
  read or as its frame, is refused. Where the camera is still and the group is not put
  in, the zoom read is its value.
- **A camera that follows a value.** `set_frame` with a centre that is an expression
  couples it to the zoom in effect (`-zoom · centre`), so it stays centred through a zoom;
  a simultaneous pan needs an explicit offset in that expression, not a second centre.
- **What the group may hold.** Only screen 2D content: a scene whose camera moves and that
  holds an in-world card, `Curve3D` content, a `Surface`, a `Camera` or a `Light`, or
  whose root is in-world content the group would inherit, is refused before the wire,
  naming the node (`Composition.view_group`'s validation refuses the same).
- **The package's mark.** `emit` names the group as the package's view group
  (`Composition.view_group`, `V1`), so the stroke's test of coincident ends reads scene
  units through the transforms below it, and the engine checks what the group holds,
  where its reads are framed and that it and its holders are not laid out or turned.
- **What the camera's calls write.** Only a uniform, positive, finite `scale` and a
  `translation`, the relative forms (`frame_changes`' `factor=` and `by=`) included: they
  write nothing else on the group.
- **Strokes under zoom.** The pinned Manim thickens strokes as the frame shrinks (its line
  width is in scene units). The engine multiplies a stroke's width by the inherited
  `StrokeScale`, so `emit` writes the zoom read live into the group's `stroke_scale`. A
  zoom's rate stays in [0, 1] (`_IN_UNIT`), so its height stays between two positive ones,
  and a height whose magnification is not a finite number is refused.
"""

from __future__ import annotations

import functools
import math
import sys
from dataclasses import replace
from pathlib import Path

import numpy as np

from palladion import expr as X
from palladion import rate as _rate
from palladion.core import UNPLACED, Camera, ExprPath, Group, Node, Shader, Table
from palladion.expr.containers import expressions as _exprs, mapped as _mapped
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp, PropertyId
from palladion.mobject import in_frame as _in_frame
from palladion.mobject import stepping as _stepping  # a leaf: it imports nothing from palladion

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


VIEW_TYPE = "View"

_SPATIAL = ("world", "anchor_box", "points_box")
# `palladion.rate`'s functions that map [0, 1] into [0, 1] (a test samples them): the rates
# a zoom takes, its height kept between its two ends.
_IN_UNIT = tuple(getattr(_rate, n) for n in (
    "linear", "smooth", "smoothstep", "smootherstep", "smoothererstep", "rush_into", "rush_from", "slow_into",
    "double_smooth", "there_and_back", "there_and_back_with_pause", "lingering", "exponential_decay",
    *(f"ease_{w}_{k}" for w in ("in", "out", "in_out")
      for k in ("sine", "quad", "cubic", "quart", "quint", "expo", "circ", "bounce"))))


def view_group(scene) -> Node:
    """The scene's view group, made on first call (internal: the camera's calls make it)."""
    g = scene.__dict__.get("_view")
    if g is None:
        g = scene._view = _View(type_name=VIEW_TYPE)
        try:  # made by an animation during the compile: rolled back with it
            scene.core.enroll(g)
        except RuntimeError:  # no compile in progress (`Scene.enroll`'s refusal outside one)
            pass
    return g


# -- what the camera's calls wrote: the mark (C3's cut, "closed by default") ----------------
def _marks(scene) -> dict:
    """What this module wrote on the scene's view group, by identity: the values its calls
    stored (`set_frame`) and the expressions of the changes they returned (`frame_changes`).
    Kept, never cleared, so a mark survives a rollback that restores an older value."""
    m = scene.__dict__.get("_view_marks")
    if m is None:
        m = scene._view_marks = {}
    return m


def _mark(scene, *values) -> None:
    m = _marks(scene)
    for v in values:
        m[id(v)] = v


def carry_marks(scene, old, new) -> None:
    """`new`, the values `old` rewritten by the compile, are the camera's where `old` were."""
    marks = scene.__dict__.get("_view_marks")
    if marks:
        _mark(scene, *(n for o, n in zip(old, new, strict=True) if _marked(scene, o)))


def _marked(scene, v) -> bool:
    return _marks(scene).get(id(v)) is v


def camera_written(scene) -> bool:
    """Whether a camera call wrote this scene object's view group: `set_frame` was called,
    or a change `frame_changes` returned was played (its changes mark what they write when
    the compile evaluates them, so one never played does not count). A mark an earlier
    compile of the scene left counts too: marks are never cleared. A read of the frame
    alone (`frame_of`, `zoom_of`, the frame's sizes) does not count."""
    return bool(scene.__dict__.get("_view_marks"))


_CAMERA = ("translation", "scale")
# The camera's author surface is `V7`'s (`scene.camera`, a `Camera`; `scene.camera.frame`, a
# `CameraFrame`, from `palladion.plot.camera.camera_of`): its placements reach `set_frame`, its
# animations `frame_changes` and its reads `frame_of`. The refusals name that surface.
_STATED = "set the camera through `scene.camera.frame`"
_ANIMATED = "animate the camera through `scene.camera.frame.animate`"
_PKG = Path(__file__).resolve().parents[1]


class _View(Group):
    """The view group: a core `Group` that records, for each property stated on it, what
    wrote it and where (`_placement`), so a refusal can name the placement."""

    def __setattr__(self, name, value):
        from palladion.core.nodes import Prop

        if isinstance(getattr(type(self), name, None), Prop):
            self.__dict__.setdefault("_written_by", {})[name] = _placement()
        super().__setattr__(name, value)


@functools.cache
def _file(name: str) -> tuple[bool, bool]:
    """Whether a code's file is the package's (its tests are not), and whether it is this one."""
    path = Path(name).resolve()
    return _PKG in path.parents and "tests" not in path.relative_to(_PKG).parts, path == Path(__file__).resolve()


def _placement() -> str:
    """What stated a value on the view group and where: the SDK method the author called
    (the outermost frame inside the package, its tests counting as outside) at the author's
    line, or an assignment there."""
    f, who = sys._getframe(2), None
    while f is not None:
        ours, here = _file(f.f_code.co_filename)
        if not ours:
            break
        if not here:
            who = f.f_code.co_qualname
        f = f.f_back
    where = "<unknown>:0" if f is None else f"{f.f_code.co_filename}:{f.f_lineno}"
    return f"{'an assignment' if who is None else who} at {where}"


def _camera_only(scene, g: Node, compiler=None) -> None:
    """Refuses any value on the view group that the camera's calls did not write: a
    property stated by anything else (a handle's edit, an assignment), a clip that is not a
    change `frame_changes` returned (an animation's own, `follow`, a tween, `.animate`). A
    change composed by a group (a selection of its value at two progresses) is the
    change's."""
    stated = sorted(g.stated_properties(), key=lambda n: n in _CAMERA)  # a channel not the camera's named first
    for name in stated:
        if name not in _CAMERA or not _marked(scene, g.stored(name)):
            who = g.__dict__.get("_written_by", {}).get(name, "a value stated on it")
            raise NotImplementedError(f"the 2D camera's view group has its {name} written by {who}: {_STATED}")
    for c in g.clips():
        slot = {"scale": 1.0, "translation": 0.0}.get(c.prop.name)
        if slot is None or c.kind != "progress" or len(c.expr) != 3 or not (
                all(_ours(scene, e) for e in c.expr[:2]) and _ours(scene, c.expr[2], slot)):
            raise NotImplementedError(
                f"the 2D camera's view group has a {c.kind} clip of its {c.prop.name} written by "
                f"{_animation_of(g, c, compiler)} at {c.site[0]}:{c.site[1]}: {_ANIMATED}")


def _animation_of(g: Node, clip, compiler) -> str:
    """The class of the animation whose clip `clip` is (the compile's record of the clips it
    wrote on the group, in order, after any written before it), or what wrote it directly."""
    clips = list(g.clips(clip.prop.name))
    recs = [] if compiler is None else compiler.written.get((id(g), clip.prop.name), [])
    i = clips.index(clip) - (len(clips) - len(recs))
    if i < 0:
        return "a clip written on the group itself"
    leaf, authors = recs[i][0], recs[i][1]
    return type(authors[0] if authors else leaf).__name__


def _ours(scene, e, constant: float | None = None) -> bool:
    """Whether `e` is an expression a change of `frame_changes` returned, the constant it
    writes in that slot (`constant`), or a selection between two such (a group's)."""
    from palladion.mobject.values import fold

    if _marked(scene, e):
        return True
    if isinstance(e, X.Expr) and e.op == ExprOp.Select:
        return _ours(scene, e.args[1], constant) and _ours(scene, e.args[2], constant)
    return constant is not None and not isinstance(fold(e), X.Expr) and fold(e) == constant


def _no_reads_of(scene, root: Node, g: Node) -> None:
    """Refuses any read naming the view group, as the node read or as its frame, but the
    camera's zoom (`zoom_of`: its scale's x component, read live or captured), in any value
    the scene's nodes or the group hold. The SDK frames reads of camera content at the group
    itself (`_choose_frames`), after this."""
    reads = [("property", PropertyId.Scale, 0)]
    # What a layer in the world is seen at (`mobject/world.py`), and a video that fills the frame (`mobject/picture.py`).
    if "_glass" in scene.__dict__ or "filled" in vars(g):
        reads += [("property", PropertyId.Translation, 0), ("property", PropertyId.Translation, 1)]

    def named(o) -> bool:
        return o.node is g and (o.channel, o.property, o.component) not in reads or o.frame is g

    each = [(n, _exprs_of(n)) for n in [*_subtree(root), g]]
    if not any(map(named, X.reads_in([e for _, exprs in each for e in exprs]))):
        return
    seen: set[int] = set()
    for n, stack in each:  # which node it is, for the message
        while stack:
            e = stack.pop()
            if id(e) in seen:
                continue
            seen.add(id(e))
            if e.op == ExprOp.Read:
                o = e.owner
                if named(o):
                    what = "framed at it" if o.node is not g else f"its {o.channel}"
                    raise NotImplementedError(
                        f"{_name(n)} reads the 2D camera's view group ({what}), which only the camera's own reads may "
                        "do: the camera's reads are `scene.camera.frame`'s sizes and centre")
            stack.extend(e.args)


def moved(g: Node | None) -> list[str]:
    """What makes the group other than the identity: clips on its transform, and stated
    transform values other than the default."""
    if g is None:
        return []
    out = []
    for name in _CAMERA:
        if g.clips(name):
            out.append(f"{name} (animated)")
            continue
        v = g.stored(name)
        if v is None:
            continue
        if any(isinstance(x, X.Expr) for x in v) or tuple(float(x) for x in v) != UNPLACED[name]:
            out.append(name)
    return out


def emit(scene, compiler=None) -> None:
    """Puts the view group into the scene's tree, every child of the root that is not held in
    the frame under it, and has each read of camera content answer in its coordinates (the module's docstring).
    Runs inside `compile.wire`'s transaction, after the compile; puts nothing in while the
    camera has not moved. Refuses, first, anything on the group the camera's calls did not
    write and any read of it but the zoom."""
    from palladion.mobject import inset, stage

    root = scene.core.root
    fixed = scene.core.in_frame = _in_frame.sides(root)
    frames, others = inset.place(scene, compiler)  # of the views that show a part of the picture: each beside the group; of a stage
    for f in others:
        f.parent = root
        root.children.append(f)
    g = scene.__dict__.get("_view")
    if g is None:
        if not fixed and not frames:
            return
        g = view_group(scene)
    _camera_only(scene, g, compiler)
    _no_reads_of(scene, root, g)
    changed = moved(g)
    layers = any(n.world for n in _subtree(root))
    if frames and (found := in_world(root, cameras=not layers)) is not None:
        raise DiagnosticError(
            "VIEW_UNSUPPORTED", f"P.View(window) enlarges a part of a drawn picture, and the scene holds {found[1]}, "
            f"{_name(found[0])}: look at it through a camera of its own, P.View(P.Camera(look_at=..., distance=...))", *frames[0].site[:2])
    if fixed:
        _holds(root, fixed)
        if not changed and not frames and in_world(root) is not None:  # flat things lie over the 3D ones as it is
            _elide(root, g)
            _paint_last(root, fixed)
            return
    elif not changed and not frames:
        _elide(root, g)
        return
    if g.parent is not None or g.children:
        raise ValueError("the view group is placed by the compile alone: nothing else attaches it or puts nodes "
                         "under it")
    if root.stated_properties() or root.clips():
        raise ValueError("internal: the scene's root states nothing (it is the identity, with stroke scale 1), and "
                         "the view group hangs directly from it")
    # What sees layers in the world is a camera beside the picture, not in it.
    stages = [*stage.spaces(root), *others]
    cameras = [c for c in root.children if isinstance(c, Camera)] if layers else []
    _screen_only(root, changed, cameras=not cameras)
    cameras += [c for c in root.children if c is scene.core.finish]  # nor is what is done to the whole of it
    g.stroke_scale = stroke_scale_of(g)
    effects = [c for c in root.children if isinstance(c, Shader)]  # done to the picture, not in it
    apart = {id(c) for c in (*fixed, *cameras, *effects, *stages)}
    content = [c for c in root.children if id(c) not in apart]
    for c in content:
        c.parent = g
    g.children[:] = content
    g.parent = root
    for f in frames:
        f.parent = root
    root.children[:] = [g, *frames, *cameras, *effects, *fixed, *stages]
    _choose_frames(root, g)
    scene.core.view_group = g  # the package's mark (`Composition.view_group`), rolled back with the compile


def _paint_last(root: Node, fixed: list[Node]) -> None:
    apart = {id(c) for c in fixed}
    root.children[:] = [c for c in root.children if id(c) not in apart] + fixed


def _holds(root: Node, fixed: list[Node]) -> None:
    """Refuses what cannot be held in the frame: 3D and in-world content, and the lines of a
    plane that fill the view."""
    from palladion.core import LatticeLines

    for c in fixed:
        what = in_world(c, itself=True)
        if what is not None:
            raise NotImplementedError(f"{_name(what[0])} is held in the frame (fix_in_frame) and is {what[1]}: only "
                                      "flat 2D objects are held in the frame")
        if any(isinstance(n, LatticeLines) for n in _subtree(c)):
            raise NotImplementedError(
                f"{_name(c)} is held in the frame (fix_in_frame) and its lines fill the camera's view: give it "
                "`lines=\"manim\"`, whose lines are its own, or hold `Axes` in its place")


def _elide(root: Node, g: Node) -> None:
    """A still camera's group is not put in, so what is read of it, its zoom or its place, is its value."""
    def leaf(e):
        if e.op == ExprOp.Read and e.owner.node is g:
            o = e.owner
            return X.const(float(g.base("translation" if o.property == PropertyId.Translation else "scale")[o.component]))
        return None

    replace_reads(root, leaf)


def in_world(root: Node, itself: bool = False, cameras: bool = True) -> tuple | None:
    """The first node under `root` (or `root` too) that is not screen 2D content, and what it is; none of a stage beside it.
    `cameras`: a camera is not."""
    from palladion.core import Density, Light, Surface

    kinds = {Surface: "a Surface", Light: "a Light", Density: "light or mist in the air",
             **({Camera: "a Camera"} if cameras else {})}
    stages = {id(c) for c in root.children if isinstance(c, Group) and c.space is not None}  # beside it, each a scene of its own
    for n in _subtree(root) if not stages else [root, *(x for c in root.children if id(c) not in stages for x in _subtree(c))]:
        if n is root and not itself:
            continue
        what = next((w for k, w in kinds.items() if isinstance(n, k)), None)
        if what is None and n.embedding == Node.EMBEDDINGS["planar_in_world"]:
            what = "an in-world card (PlanarInWorld)"
        if what is None and n.embedding == Node.EMBEDDINGS["curve_3d"]:
            what = "Curve3D content"
        if what is not None:
            return n, what
    return None


def _screen_only(root: Node, moved: list[str], cameras: bool = True) -> None:
    """Refuses what the view group cannot hold: anything but screen 2D content."""
    own = {Node.EMBEDDINGS["planar_in_world"]: "on an in-world card (PlanarInWorld)",
           Node.EMBEDDINGS["curve_3d"]: "Curve3D content"}.get(root.embedding)
    if own is not None:  # the group would inherit it
        raise NotImplementedError(
            f"the 2D camera moves ({', '.join(moved)}), and the scene's root is {own}, which the camera's view "
            "would inherit: the camera's view holds screen 2D content only; keep the 2D camera still in a scene "
            "with 3D or in-world content")
    found = in_world(root, cameras=cameras)
    if found is not None:
        n, what = found
        raise NotImplementedError(
            f"the 2D camera moves ({', '.join(moved)}), and the scene holds {what}, {_name(n)}: the camera's "
            "view holds screen 2D content only, so it cannot carry 3D or in-world content; keep the 2D camera "
            "still in a scene with 3D or in-world content")


def stroke_scale_of(g: Node) -> X.Expr:
    """The one form of the view group's stroke scale: the absolute value of its scale's x
    component, read live. Strokes thicken with the zoom, as the pinned Manim's do (its line
    width is in scene units): the engine multiplies a stroke's width by the inherited
    `StrokeScale`, and a later stage that drops the group's own (`V7`'s plane lines, `V8`'s
    footprints) can see from the package that it equals the magnification."""
    return abs(g.read("scale", 0))


def zoom_of(scene) -> X.Expr:
    """The 2D camera's magnification (`H / frame height`), read live: the one read of the
    view group another lane's emitter may write (`V7`'s plane lattice). A still camera's is
    its value."""
    return view_group(scene).read("scale", 0)


# -- the camera's frame, for the camera's surface (`V7`) and animations (`V5`) -------------
def frame_height(scene) -> float:
    return float(scene.core.frame_size[1])


def _magnification(scene, h: float) -> float:
    if not h > 0:
        raise ValueError(f"the camera's frame has a positive height, not {h}: zoom by a positive factor")
    k = frame_height(scene) / h
    if not math.isfinite(k):
        raise ValueError(f"the camera's frame height {h!r} makes its magnification H / h ({k}) not a finite "
                         "number: give a larger height")
    return k


def set_frame(scene, center=None, height: float | None = None) -> None:
    """Places the camera's frame (Manim's `camera.frame`): its centre `center` (x, y;
    numbers or expressions, so a camera can follow a read of its content) and height
    `height` (a positive number) in the scene's coordinates, either kept where not given.
    The group's scale is the magnification `k = H / height` (H the scene's frame height),
    one value for x and y, and its translation `-k · center`. A centre that follows a
    value (an expression) is coupled to the magnification in effect, the group's scale
    read live, `-zoom · center`, so a zoom keeps it centred during the zoom and after it.
    One of the camera's calls: what it stores is marked as the camera's."""
    from palladion.mobject.values import fold

    if _IN_CALL and (call := _stepping.CALL.get()) is not None:  # a baked call or a Do: refused before the frame changes
        call.refuse_camera()
    _stepping.guard_score("the camera frame")
    g = view_group(scene)
    c, h = frame_of(scene)  # refuses a group something else wrote
    k = frame_height(scene) / h if height is None else _magnification(scene, float(height))
    if center is not None:
        c = (fold(center[0]), fold(center[1]))
    g.scale = (k, k, 1.0)
    if any(isinstance(x, X.Expr) for x in c):  # followed: coupled to the zoom in effect
        g.translation = (_coupled(g, c[0]), _coupled(g, c[1]), 0.0)
    else:
        g.translation = (-k * c[0], -k * c[1], 0.0)
    _mark(scene, g.stored("scale"), g.stored("translation"))


def _factor(f) -> float:
    """A factor of the frame's height: a finite positive number whose inverse is finite."""
    v = float(f)
    if not (math.isfinite(v) and v > 0 and math.isfinite(1.0 / v)):
        raise ValueError(f"the camera's frame is scaled by {f!r}, which is not a finite positive number with a finite "
                         "inverse: give a factor that is a finite positive number, such as 0.5")
    return v


def _coupled(g: Node, c):
    return -g.read("scale", 0) * c


def frame_of(scene) -> tuple[tuple, float]:
    """The frame's centre and height, read from the group's values (which only the
    camera's calls write): numbers, or the expression a followed centre is."""
    from palladion.mobject.values import fold

    g = scene.__dict__.get("_view")
    if g is None:
        return (0.0, 0.0), frame_height(scene)
    _camera_only(scene, g)
    k = float(g.current("scale")[0])  # the frame's, in a baked call
    t = g.current("translation")
    if _followed(g):
        return (fold(t[0].args[1]), fold(t[1].args[1])), frame_height(scene) / k
    return (-float(t[0]) / k, -float(t[1]) / k), frame_height(scene) / k


def _followed(g: Node) -> bool:
    """Whether the group's translation is `set_frame`'s followed centre, coupled to the
    zoom (`_coupled`)."""
    t = g.current("translation")
    neg = -g.read("scale", 0)
    return all(isinstance(x, X.Expr) and x.op == ExprOp.Mul and x.args[0] is neg for x in t[:2])


def refuse_pan(scene) -> None:
    """Refuses to move the centre of a camera that follows a value."""
    if (g := scene.__dict__.get("_view")) is not None and _followed(g):
        raise ValueError(
            "The camera already follows a live centre. To pan while following, add a ValueTracker "
            "offset to that centre and animate the offset; to zoom alone, omit move_to or shift.")


def frame_changes(scene, *, center=None, height=None, factor=None, by=None, rate=None) -> list:
    """The changes that take the camera's frame from where it is when they start to
    centre `center` and height `height` (either kept where not given), as Manim's
    `camera.frame.animate.move_to(c).set(height=h)` does: Manim interpolates the frame's
    points, so the centre and the height are linear in the (rated) progress, and the
    magnification `k = H / h` is not. `factor` gives the end height relative to the start
    (`factor · h0`, Manim's `frame.animate.scale(factor)`), in place of `height`; `by` the
    end centre relative to the start (`c0 + by`, `frame.animate.shift(by)`), in place of
    `center`. `rate(p)` is that progress (linear when None), one
    of `palladion.rate`'s that stay in [0, 1] (`_IN_UNIT`, by identity), so the height
    `(1 - r) h0 + r h1` stays between two positive ones. The group's scale is `(k, k, 1)`
    and its translation `-k · c`, the start read from the group's current values (its
    scale captured at the start). A camera that follows a value keeps its centre on it,
    at the magnification in effect; a pan is composed into that expression.
    One of the camera's calls: the values its
    changes give are marked as the camera's."""
    from .animation import Change

    g, H = view_group(scene), frame_height(scene)
    r = (lambda p: p) if rate is None else rate
    if height is not None and factor is not None:
        raise ValueError("the camera's frame is given both a height and a factor of its height: give either "
                         "`height=` or `factor=`")
    if center is not None and by is not None:
        raise ValueError("the camera's frame is given both a centre and a shift of its centre: give either "
                         "`center=` or `by=`")
    h1 = None if height is None else float(height)
    c1 = None if center is None else (float(center[0]), float(center[1]))
    f1 = None if factor is None else _factor(factor)
    d1 = None if by is None else (float(by[0]), float(by[1]))
    if c1 is not None or d1 is not None:
        refuse_pan(scene)
    if h1 is not None:
        _magnification(scene, h1)
    zooms = h1 is not None or f1 is not None
    if zooms and rate is not None and not any(rate is f for f in _IN_UNIT):
        raise ValueError(
            f"the camera's frame zooms by the rate {getattr(rate, '__name__', rate)!r}, which is not known to stay in "
            "[0, 1]: its height (1 - r(p)) h0 + r(p) h1 could overshoot through 0, which turns the picture over, and "
            "the start height h0 is the frame's when the animation starts, which the build's solve places; remove "
            "`rate_func` (Manim's default, `smooth`)")

    def k_at(p, k0):
        if not zooms:
            return k0
        h0, q = H / k0, r(p)
        return H / ((1 - q) * h0 + q * (h1 if h1 is not None else f1 * h0))

    def scale(p, cur):
        k = k_at(p, cur[0])
        _mark(scene, k)
        return (k, k, 1.0)  # one object for x and y

    def translation(p, cur):
        k0 = g.read("scale", 0, captured=True)
        c = [-cur[0] / k0, -cur[1] / k0]
        if c1 is not None:
            c = [c[i] + r(p) * (c1[i] - c[i]) for i in range(2)]
        elif d1 is not None:
            c = [c[i] + r(p) * d1[i] for i in range(2)]
        k = k_at(p, k0)
        out = (-k * c[0], -k * c[1], 0.0)
        _mark(scene, *out[:2])
        return out

    out = []
    if zooms:
        out.append(Change(g, "scale", scale))
    moves = c1 is not None or d1 is not None
    if moves or (zooms and not _followed(g)):  # a followed centre follows the zoom itself
        out.append(Change(g, "translation", translation))
    return out


def _subtree(n: Node) -> list[Node]:
    out, stack = [], [n]
    while stack:
        x = stack.pop()
        out.append(x)
        stack.extend(x.children)
    return out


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

    replace_reads(root, leaf)


def _held(n: Node) -> list:
    """A node's geometry and layout members (`points`, `layout_item`, ...), by name."""
    return [(k, v) for k, v in vars(n).items() if not k.startswith("_") and k not in ("parent", "children")]


def _fields(c) -> tuple:
    return c.start, c.end, c.rate, c.expr, c.spring


def _exprs_of(n: Node) -> list:
    """The expressions in any value `n` holds: its properties, geometry, layout members, clips and a table's columns."""
    return _exprs([list(n.stated_properties().values()), [v for _, v in _held(n)], [_fields(c) for c in n.clips()],
                   n.expressions() if isinstance(n, Table) else ()], [])


def replace_reads(root: Node, leaf=None, *, of_node=None, known: dict | None = None,
                  numbers: bool = False) -> None:
    """Each read in any value the nodes under `root` hold (their properties, geometry,
    layout members, clips and formulas of rows) replaced by `leaf(read)` where that is not None; by
    `of_node(node)(read)` where what it becomes depends on the node that holds it. `known`: whole
    expressions with what is written for each, by id, before its reads are replaced. `numbers`: a
    property left with nothing that varies is written as the numbers it comes to."""
    from palladion.mobject.values import fold

    nodes = _subtree(root)

    def made(exprs, leaf) -> dict:
        stated = X.replace_leaves(exprs, lambda e: None, known) if known else exprs
        return {id(e): r for e, r in zip(exprs, X.replace_leaves(stated, leaf), strict=True) if r is not e}

    if of_node is None:
        exprs = list({id(e): e for n in nodes for e in _exprs_of(n)}.values())  # at once: what they share is walked once
        new = made(exprs, leaf)
        if not new:
            return

    def chosen(v):
        return _mapped(v, new)

    for n in nodes:
        if of_node is not None and not (new := made(_exprs_of(n), of_node(n))):
            continue
        props = n.stated_properties()
        framed = {name: chosen(v) for name, v in props.items()}
        if any(framed[k] is not props[k] for k in props):
            if numbers:
                framed = {k: tuple(map(fold, v)) if v is not props[k] and type(v) is tuple else v for k, v in framed.items()}
            n.replace_stated_properties(framed)
        for attr, v in _held(n):
            nv = chosen(v)
            if nv is not v:
                setattr(n, attr, nv)
                if numbers and attr == "points" and type(n) is ExprPath and not any(isinstance(fold(e), X.Expr) for e in nv):
                    n.points_in_numbers = np.array([fold(e) for e in nv])
        for c in n.clips():
            was = _fields(c)
            nv = chosen(was)
            if nv is not was:
                if numbers and c.kind == "tween":
                    nv = (*(v if v is w or type(v) is not tuple else tuple(map(fold, v)) for v, w in zip(nv[:2], was)), *nv[2:])
                c.start, c.end, c.rate, c.expr, c.spring = nv
        if isinstance(n, Table):
            n.columns = tuple(c if (f := chosen(c.formula)) is c.formula else replace(c, formula=f) for c in n.columns)
    # A layout pose's values are not reached: the core has no public read of a scene's poses,
    # and nothing the SDK writes into one reads a place (a rate, lengths).


def _name(n: Node) -> str:
    from palladion.mobject.membership import _label

    return _label(n)


__all__ = ["view_group", "emit", "set_frame", "frame_of", "frame_changes", "stroke_scale_of", "zoom_of",
           "frame_height", "in_world", "moved", "replace_reads",
           "VIEW_TYPE"]
