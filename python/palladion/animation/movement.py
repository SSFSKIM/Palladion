"""Manim's movement animations (C3 V5): `MoveAlongPath`.

Ported from `manim/animation/movement.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim's `MoveAlongPath` moves the subject's
centre, every frame, to the path's point at the rate function of progress
(`path.point_from_proportion(rate_func(alpha))`, then `move_to`), reading the path as
it is at that frame. Here that is a clip of each carrier node's translation: its value
at the start, plus the path's point less the subject's centre captured at the start
(AD7). The point is Manim's walk over the path's curves by their length table, as an
expression of progress (`palladion.mobject.proportion`). Under a rate function that leaves [0, 1]
(`wiggle`, `running_start`) the point holds the nearer end of the path, where Manim's
`point_from_proportion` raises; a number outside [0, 1] given to `point_from_proportion`
itself still raises.

**The path as it is at each frame.** Which of the two readings of a path on the scene
applies is the compile's knowledge: before it emits anything it tells the move
(`_plan`) whether the path's transform, or an ancestor's, may change while the move
runs.

- **As built.** Where every node from the path's up to the scene stands at its base
  transform (its translation, turn, scale and rotation equal to the numbers authored),
  the path's world transform is the one it was built under, so it is read as built:
  Manim's length table of its points, and the walk takes the side Manim takes at every
  proportion, a boundary between subpaths apart included. A path under a placed owner
  that nothing moves is covered; a layout container's item is not (the layout places it
  at build), and takes the captured or live reading. Where nothing moves the path
  during the move this is decided on the transforms captured at the move's start; else
  at each instant, so a path the timeline moves away and back is read as built again.
- **Captured.** Where nothing moves the path during the move but it stands elsewhere
  (something earlier on the timeline moved it), it is read through its node's world
  transform captured at the move's start, with the length table of its own points under
  that transform. Nothing is read live, so a group holds the move like any member: a
  `LaggedStart` of moves along one path, a short move beside a longer animation.
- **Live.** Where the path may move during the move (an animation of it, or of an
  owner, beside the move), it is read through its node's world transform at each
  instant (AD6), with the length table under that transform: a move, turn, scale or
  stretch gives Manim's point at that frame.
- In the captured and live readings, a proportion exactly on a boundary between
  subpaths apart may take either side: Manim's table is of points it edited in place,
  which no order of operations here reproduces bit for bit.
- A path off the scene cannot be moved, and is read as built.
- The path's own curves are walked whole (a member of it, such as an arrow's tip, is
  not walked). The move is accepted only where the path's visible range is all of it
  for the whole move: beside a change of that range (a `Create` of the path in
  parallel), or after one that leaves it partial (an `Uncreate` before), the move is
  refused with `WALKS_WHOLE_PATH` once the clips are written (`_check`). The shape
  walked is the one Python holds: after or beside a warp of the path's geometry or a
  `Transform` of it, where Manim walks the changed shape, the move is refused with
  `WALKS_BUILT_SHAPE`.
- A plot (`ax.plot`) is walked by its Manim control points, a sampled one by the
  segments it is drawn in. One whose shape follows a value is refused, naming the form
  that moves an object along it.
- A path animated after the follower in one `AnimationGroup` is read at the frame;
  Manim, which interpolates a group's members in order, reads it one frame late.

**What the subject follows.** Where a value says where the subject is, the move takes it off
that value, as `move_to` does, and leaves it at the path's end. An updater (`add_updater`)
goes on running, as under Manim's class, and has the last word on what it sets. With
`suspend_mobject_updating=False` given, Manim's rule holds for a value too: what it places
stays with it, and the move shows nothing.

**A follower drawn inside an owner** moves through the owner's coordinates as they stand
when the move starts (`_direct.Frame`). Where the owner (or one above it) moves during
the move, the owner's motion would carry the follower off the path: that is refused once
the clips are written (`_check`), naming the rewrite, where a writer of the owner's
transform beside the move, or a transform that follows an expression, says it can
(`_direct.owner_moving`; a change of its paint alone moves nothing, and Manim's frames
keep the follower on the path then). `compiler.may_change_during` is the pre-filter.
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import PLACING
from palladion.theme import constants as C
from palladion.timeline.animation import Animation, Change, _handles_only, moved

from palladion.mobject.frame import Placed
from palladion.mobject.proportion import curve_lengths, point_at, sample_curve

from . import _direct as D
from ._base import ManimAnimation

# What the move's check raises beside a change of its path's visible range (`_check`).
WALKS_WHOLE_PATH = ("MoveAlongPath walks the whole of its path, and this path's visible range changes while the "
                    "object moves along it: Manim walks the part of the path drawn so far, so the object trails the "
                    "drawn end. Move along a copy of the path (`MoveAlongPath(mob, path.copy())`), which Manim "
                    "walks whole as well")

# What the move's check raises after or beside a change of its path's shape (`_check`).
WALKS_BUILT_SHAPE = ("MoveAlongPath walks its path's points as they were built, and an animation before the move or "
                     "beside it changes the path's shape (a warp of its geometry, or a `Transform`): Manim walks the "
                     "changed shape. To walk the shape as built, move along a copy of the path that nothing changes "
                     "(`path.copy()`, taken before the change); to walk the changed shape, build it as a path of its "
                     "own and move along that")


class MoveAlongPath(ManimAnimation):
    """Moves `mobject`'s centre along `path`, from the path's start to its end at the rate
    function of progress. Manim's `interpolate_mobject` applies `rate_func(alpha)` itself,
    so `reverse_rate_function` reaches nothing, as there, and a `lag_ratio`, which would
    reach nothing either, is refused.

    `MoveAlongPath(scene.camera, way)` leads the camera along a curve in space, a flat path or a list of points, while it goes on
    looking at what it looks at. The picture goes evenly, whatever the way's own pace; `picture_speed=.25` in place of a
    `run_time` has it go a quarter of the frame's width a second.

    One who stands `at=` a place of a ground, `boy.stand_on(square, at=(3, 12))`, walks along the path on the ground. That is a path as
    the ground's plan has it, from above, or a list of its places, for a smooth way through them."""

    def __new__(cls, mobject=None, path=None, *args, **kwargs):
        from palladion.three_d.camera import Camera

        if isinstance(mobject, Camera):
            return mobject._along(path, *args, **kwargs)
        from palladion.mobject.planes import of

        said = of(mobject) if cls is MoveAlongPath and hasattr(mobject, "__dict__") else None
        if said is not None and said.how == "stands":
            if said.at is None:
                raise NotImplementedError(f"MoveAlongPath({mobject!r}, ...), which stands on a ground as it is drawn: give it a place there, "
                                          "`stand_on(ground, at=(x, y))`, and it goes along a path on the ground")
            cls = _Walk
        return super().__new__(cls)

    _NO_LAG = ("the subject travels as one, its centre on the path, so a lag starts nothing later; send its members "
               "along the path one after another as `LaggedStart(*(MoveAlongPath(m, path) for m in group), "
               "lag_ratio=...)`")
    _mapped_props = ("translation",)

    def __init__(self, mobject, path, suspend_mobject_updating: bool | None = None, **kwargs):
        _handles_only((path,), type(self).__name__)
        self.path = path
        self._takes_over = suspend_mobject_updating is None
        super().__init__(mobject, suspend_mobject_updating=bool(suspend_mobject_updating), **kwargs)

    def _handles(self) -> list:
        return [*self.mobjects, self.path]

    def _check_view_operands(self, views):
        self._path_named = None if views[id(self.path)] is self.path else self.path

    def _plan(self, compiler) -> None:
        """Before the compile emits anything: whether the path's transform, or an
        ancestor's, may change while the move runs (`compiler.may_change_during`), which
        decides between reading the path where it stands at the move's start and reading
        it at each instant; and the path as built, taken while no clip is on it. A
        follower drawn inside an owner that may move during the move is kept for the
        check, which refuses it where the owner's transform can change then (`_check`)."""
        formula = hasattr(self.path, "_point_along")
        if not formula:
            _local_curves(self.path, f"{type(self).__name__} at {self.site[0]}:{self.site[1]}")
        self._inside_moving = [node for node, frame in self._ready()["nodes"]
                               if frame is not D.ROOT and compiler.may_change_during(node.parent, self)]
        self._path_moves = bool(compiler.may_change_during(self.path.node, self))
        self._path_shown = bool(compiler.on_screen(self.path.node))
        self._as_built = None if formula else _as_built(self.path)

    def _check(self, compiler) -> None:
        """After the clips are written, of the node whose curves the move samples (the
        path's own; a member of it, such as an arrow's tip, is not walked): its visible
        range is the whole of it for the whole move (`WALKS_WHOLE_PATH`): no writer of its
        trim beside the move, and the trim it holds when the move starts covers [0, 1]
        (`trim_start <= 0`, `trim_end >= 1`: a lagged reveal that overshoots leaves 2); and
        its shape is the one Python holds (`WALKS_BUILT_SHAPE`): nothing before the move or
        beside it warps the node's geometry, transforms it, or puts another in its place."""
        super()._check(compiler)
        for inside in self.__dict__.get("_inside_moving", ()):
            moving = D.owner_moving(compiler, inside, self)
            if moving is not None:
                raise NotImplementedError(
                    f"{type(self).__name__} at {self.site[0]}:{self.site[1]} moves {self.mobjects[0]!r}, drawn "
                    f"inside {moving[0].type_name}, which may move while it plays ({moving[1]}): the follower moves "
                    "in its owner's coordinates as they stand when the move starts, so the owner's motion would "
                    "carry it off the path. Move the owner before or after the move, or take the follower out of "
                    "the owner")
        node = self.path.node
        for prop, whole, covers in (("trim_start", 0.0, lambda v: v <= 0.0), ("trim_end", 1.0, lambda v: v >= 1.0)):
            if not hasattr(node, prop):
                continue
            for w in compiler.writers(node, prop):
                if w is not self and not compiler.before(w, self) and not compiler.before(self, w):
                    raise NotImplementedError(f"{WALKS_WHOLE_PATH} ({type(w).__name__} beside it). To walk it once it "
                                              f"is drawn: {compiler.put_in_order(w, self)}")
            held = compiler.held(node, prop, at=self)
            if held is None or not covers(held[0]):
                raise NotImplementedError(f"{WALKS_WHOLE_PATH} (its {prop} when the move starts is not {whole})")
        if self.__dict__.get("_path_named") is not None:  # `self.path` stands for the path it was given
            for w in compiler.items:
                if any(t is self.path for _, t in compiler.lens.swaps(w)) and not compiler.before(w, self) \
                        and not compiler.before(self, w):
                    raise NotImplementedError(
                        f"TRANSFORM_POINTS: MoveAlongPath at {self.site[0]}:{self.site[1]} walks a path that another takes "
                        "the place of while it plays. Move along one of the two after that, or along a copy of it "
                        "(`path.copy()`).")
        shapers = [w for w in compiler.writers(node, "geometry") if w is not self]
        shapers += [it for it in compiler.items if isinstance(it, Animation) and it is not self
                    and not getattr(it, "animations", None)  # a group's replaces() are its members'
                    and any(getattr(src, "node", None) is node for _, src in it.replaces())]
        for w in shapers:
            if not compiler.before(self, w):
                at = f" at {w.site[0]}:{w.site[1]}" if w.site is not None else ""
                raise NotImplementedError(f"{WALKS_BUILT_SHAPE} ({type(w).__name__}{at})")

    def _set_up(self) -> dict:
        """At the hand-over: the nodes the move carries, each with the frame it is drawn
        in (a member under an owner moves through the owner's, `_direct.Frame`), and the
        subject's centre as it stands when the move starts (Manim's `move_to`)."""
        mobject = self.mobjects[0]
        nodes = D.placed(mobject, type(self).__name__)
        return {"centre": D.captured_point(mobject.animate, mobject, C.ORIGIN),
                "nodes": [(n, f) for n, _, _, f in nodes]}

    def changes(self) -> list[Change]:
        made = self._ready()
        point = _path_point(self.path, type(self).__name__, self._path_moves, self._as_built, self._path_shown)
        centre, rate = made["centre"], self.rate_func
        out = []
        for node, frame in made["nodes"]:
            def value(p, cur, frame=frame):
                at = point(rate(p))
                step = frame.vector([_add(at[d], -centre[d]) for d in range(3)])
                return tuple(_add(cur[d], step[d]) for d in range(3))

            out.append(Change(node, "translation", value))
        self._moved = moved(out, self)
        return out


class _Walk(MoveAlongPath):
    """`MoveAlongPath` of one who stands at a place of a ground: along the path as that is drawn in the ground's plan, evenly by its length."""

    _mapped_props = ()

    def __init__(self, mobject, path, **kwargs):
        from palladion.expr import call_site
        from palladion.mobject.planes import of
        from palladion.three_d.pace import points_of

        def refuse(message: str):
            raise ValueError(message.replace("camera", "x"))

        self._walker, self.path = of(mobject), path
        points = np.asarray(points_of(path, refuse), dtype=float)[:, :2]
        gone = np.r_[0.0, np.cumsum(np.linalg.norm(np.diff(points, axis=0), axis=1))]
        if not gone[-1] > 0:
            raise ValueError(f"MoveAlongPath({mobject!r}, path): the path has no length")
        steps = np.linspace(0, gone[-1], 513)
        self._ways = [np.interp(steps, gone, points[:, k]) for k in range(2)]
        site = call_site()
        self._walker.went.extend(((float(x), float(y)), None, site) for x, y in zip(*(w[::16] for w in self._ways), strict=True))
        ManimAnimation.__init__(self, mobject, *self._walker.at[:2], **kwargs)

    def _handles(self) -> list:
        return list(self.mobjects)

    def _check_view_operands(self, views) -> None:
        pass

    def _plan(self, compiler) -> None:
        pass

    def _check(self, compiler) -> None:
        ManimAnimation._check(self, compiler)

    def _set_up(self) -> None:
        return None

    def changes(self) -> list[Change]:
        rate = self.rate_func

        def along(way):
            table = X.SampledTable(0.0, 1.0, way.tolist())
            return lambda p, cur: (X.sampled(table, X.clip(rate(p), 0.0, 1.0)), *cur[1:])

        return [Change(tracker.node, "value", along(way)) for tracker, way in zip(self._walker.at, self._ways, strict=False)]


def _path_point(path, name: str, moves: bool, as_built, shown: bool):
    """`alpha -> the path's point at proportion alpha` as `MoveAlongPath` reads it (the
    module's docstring): as built off the scene; on it, or once it is `shown`, through its node's world
    transform, captured at the move's start where nothing moves the path during the move
    (`moves` false) and at each instant otherwise, and as built wherever every node from
    the path's up to the scene stands at its base transform. `as_built` is what `_plan`
    took."""
    from palladion.mobject.membership import _is_root

    if (along := getattr(path, "_point_along", None)) is not None:  # a way over a map, whose points are a formula
        return along
    curves = _local_curves(path, name)
    top = path.node
    while top is not None and top.parent is not None:
        top = top.parent
    if not shown and not _is_root(top):
        curves, off = _scene_curves(path)
        return _built(curves, off)
    node, captured = path.node, not moves
    W = [[node.read_world(4 * col + row, captured=captured) for col in range(4)] for row in range(3)]
    lengths = _lengths_under(curves, W)
    built = None if as_built is None else _built(as_built[0], (None, None, None))
    at_base = None if as_built is None else _at_base(as_built[1], captured)

    def at(alpha):
        p = point_at(curves, alpha, lengths)
        read = tuple(_add(_add(_add(_mul(W[i][0], p[0]), _mul(W[i][1], p[1])), _mul(W[i][2], p[2])), W[i][3])
                     for i in range(3))
        if built is None:
            return read
        return tuple(X.where(at_base, b, v) for b, v in zip(built(alpha), read, strict=True))

    return at


def _local_curves(path, name: str) -> np.ndarray:
    """The path's control points in its node's own coordinates, where it is a path whose
    points Python holds; else the move is refused, planned or not. Its handle's points are
    not read here: an earlier animation may have written clips on its node."""
    local = _plotted(path, name) if _is_plot(path) else getattr(path, "_local_points", None)
    if local is None:
        raise NotImplementedError(f"{name} along {path!r}: its geometry is the build's (not points Python holds), so "
                                  "its curves and their lengths are not known here; move along a path")
    curves = np.asarray(local if _is_plot(path) else local(False), dtype=float)
    if not len(curves):  # Manim's point_from_proportion refuses it
        raise Exception("Cannot call Mobject.point_from_proportion for a Mobject with no points")
    return curves


def _is_plot(path) -> bool:
    from palladion.plot.functions import ParametricFunction

    return isinstance(path, ParametricFunction)


def _plotted(plot, name: str) -> np.ndarray:
    """The control points of a plot (`ax.plot`, `ParametricFunction`) in its node's coordinates:
    Manim's, or the drawn segments of a sampled one."""
    from palladion.core import SampledCurve

    if plot._varies():
        put = ("at an x that moves: `x = P.ValueTracker(start)`, `dot = P.Dot(ax.live.i2gp(x.value, curve))`, "
               "`x.animate.set_value(end)`") if hasattr(plot, "_plotted_on") else (
               "at a share of its range that moves: `u = P.ValueTracker(0)`, `dot = P.Dot(curve.at_fraction(u.value).point)`, "
               "`u.animate.set_value(1)`")
        raise NotImplementedError(
            f"{name} along {plot!r}: the plot's function, its range or the range of its axes follows a value, so how "
            f"far along it a point is changes too. Put the object on the curve {put}")
    if isinstance(plot.node, SampledCurve):
        rows = np.asarray(plot.node.values, dtype=float)
        return plot._sample_curves(np.column_stack((rows, np.zeros(len(rows)))))[0]
    return np.asarray(plot._construction_points(), dtype=float)


def _scene_curves(path) -> tuple:
    """The path's control points in the scene and the translation of them that follows an expression
    (`VMobject._scene_curves`), a plot's too."""
    if not _is_plot(path):
        return path._scene_curves()
    from palladion.mobject.frame import frame_of
    from palladion.mobject.membership import to_scene

    (curves, off), = to_scene(path, frame_of(path).map_groups([(_plotted(path, "MoveAlongPath"), (None, None, None))]))
    return curves, off


def _as_built(path):
    """The path on the scene as built, before the compile writes clips: its points in the
    scene (what the handle holds: Manim's points) and each node from the path's up to
    the scene with its base transform. None where there is no such read, and the path is
    read through its world transform alone: off the scene, where a translation or a
    transform is an expression, or where a layout container places it at build (its slot
    is not a node's property, and the handle cannot read where it is)."""
    from palladion.mobject.membership import _is_root, placed_by_layout

    if placed_by_layout(path):
        return None
    chain, n = [], path.node
    while n is not None and not _is_root(n):
        base = _base_values(n)
        if base is None:
            return None
        chain.append((n, base))
        n = n.parent
    if n is None:
        return None
    curves, off = _scene_curves(path)
    if any(o is not None for o in off):
        return None
    return np.asarray(curves, dtype=float), chain


def _built(curves: np.ndarray, off: tuple):
    """`alpha -> the point` of a path as built: Manim's table of `curves` (scene
    coordinates), plus a translation that is an expression."""
    turned = curves if isinstance(curves, Placed) else None  # by a value: a share of the length stays one
    curves = np.asarray(curves if turned is None else turned.points, dtype=float)
    lengths = curve_lengths(curves)

    def at(alpha):
        p = point_at(curves, alpha, lengths)
        if turned is not None:
            p = turned.at(p)
        return tuple(p[d] if off[d] is None else off[d] + p[d] for d in range(3))

    return at


def _base_values(node):
    """The node's base transform, `{property: numbers}`, where every component is a
    number; else None (a component follows an expression)."""
    from palladion.mobject.values import fold, is_expr

    out = {}
    for prop in PLACING:
        base = node.base(prop)
        values = [fold(b) for b in (base if isinstance(base, tuple) else (base,))]
        if any(is_expr(v) for v in values):
            return None
        out[prop] = [float(v) for v in values]
    return out


def _at_base(chain: list, captured: bool):
    """Whether every node of `chain` stands at its base transform, as a condition: each
    component read (at the clip's start where `captured`) equal to its base number. The
    world transform is a function of these alone, so it is then the one the path was
    built under."""
    cond = None
    for node, base in chain:
        for prop, values in base.items():
            for i, b in enumerate(values):
                same = X.eq(node.read(prop, i, captured=captured), b)
                cond = same if cond is None else X.logical_and(cond, same)
    return cond


def _lengths_under(curves: np.ndarray, W) -> list:
    """Manim's length table of the path's points under the linear part of `W` (reads of
    the instant): each curve's nine chords between ten samples, a chord `d` (its own
    coordinates) measuring `sqrt(d^T G d)`, `G = L^T L`, summed in numpy's order."""
    G = [[_dot([W[r][i] for r in range(3)], [W[r][j] for r in range(3)]) for j in range(3)] for i in range(3)]
    out = []
    for n in range(len(curves) // 4):
        s = sample_curve(curves[4 * n:4 * (n + 1)])
        pieces = []
        for d in s[1:] - s[:-1]:
            # numpy's order for |x|^2 (x*x summed along the row), then the cross terms
            sq = _add(_add(_mul(G[0][0], d[0] * d[0]), _mul(G[1][1], d[1] * d[1])), _mul(G[2][2], d[2] * d[2]))
            for i, j in ((0, 1), (0, 2), (1, 2)):
                sq = _add(sq, _mul(G[i][j], 2 * d[i] * d[j]))
            pieces.append(X.sqrt(sq))
        out.append(_numpy_sum(pieces))
    return out


def _numpy_sum(a: list):
    """`np.sum` of a short array, in numpy's order (pairwise_sum: eight running sums from
    eight items, combined in pairs, the rest added in turn)."""
    if len(a) < 8:
        total = a[0]
        for x in a[1:]:
            total = total + x
        return total
    r = list(a[:8])
    k = 8
    while k + 8 <= len(a):
        r = [r[j] + a[k + j] for j in range(8)]
        k += 8
    total = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]))
    for x in a[k:]:
        total = total + x
    return total


def _dot(u, v):
    total = 0.0
    for a, b in zip(u, v, strict=True):
        total = _add(total, _mul(a, b))
    return total


def _add(a, b):
    from palladion.mobject.frame import add

    return add(a, b)


def _mul(a, b):
    """`a * b`, adding no node for a factor of 0 (a term that is a signed zero)."""
    if not isinstance(a, X.Expr) and float(a) == 0 or not isinstance(b, X.Expr) and float(b) == 0:
        return 0.0
    return a * b


__all__ = ["MoveAlongPath"]
