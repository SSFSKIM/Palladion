"""Manim's movement animations (C3 V5): `MoveAlongPath`.

Ported from `manim/animation/movement.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim's `MoveAlongPath` moves the subject's
centre, every frame, to the path's point at the rate function of progress
(`path.point_from_proportion(rate_func(alpha))`, then `move_to`), reading the path as
it is at that frame. Here that is a clip of each carrier node's translation: its value
at the start, plus the path's point less the subject's centre captured at the start
(AD7). The point is Manim's walk over the path's curves by their length table, as an
expression of progress (`_proportion.py`). Under a rate function that leaves [0, 1]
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
  stretch gives Manim's point at that frame. A move the compile has not planned is read
  so too, as built only where the path's node is the scene's child.
- In the captured and live readings, a proportion exactly on a boundary between
  subpaths apart may take either side: Manim's table is of points it edited in place,
  which no order of operations here reproduces bit for bit.
- A path off the scene cannot be moved, and is read as built.
- The path is walked whole. The move is accepted only where the path's visible range is
  all of it for the whole move: beside a change of that range (a `Create` of the path in
  parallel, an `Uncreate` before) the compile refuses it with `WALKS_WHOLE_PATH`
  (`_reads_whole` names the path; the check is the compile's and is not in the kernel
  yet, so today such a move walks the whole path). A path morphed or warped beside the
  move is walked as built in the same way.
- A path animated after the follower in one `AnimationGroup` is read at the frame;
  Manim, which interpolates a group's members in order, reads it one frame late.

**What the subject follows.** Like Manim's class (`suspend_mobject_updating=False`) it
suspends nothing. Manim runs an updater after the frame's interpolation, so a subject's
position that follows something (an updater setting it outright) stays with what it
follows, during the move and after it; the design's rule is that such a move writes no
clip on that property. The kernel does not apply that rule yet (V3's compile): today
the move's clip holds the position, during the move and after it.
"""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.theme import constants as C
from palladion.timeline.animation import Change, _handles_only

from . import _direct as D
from ._base import ManimAnimation
from ._proportion import curve_lengths, point_at, sample_curve


# What the compile raises for a move beside a change of its path's visible range (the
# check is the compile's: `_reads_whole`).
WALKS_WHOLE_PATH = ("MoveAlongPath walks the whole of its path, and this path's visible range changes while the "
                    "object moves along it: Manim walks the part of the path drawn so far, so the object trails the "
                    "drawn end. Move along a copy of the path (`MoveAlongPath(mob, path.copy())`), which Manim "
                    "walks whole as well")


class MoveAlongPath(ManimAnimation):
    """Moves `mobject`'s centre along `path`, from the path's start to its end at the rate
    function of progress. Manim's `interpolate_mobject` applies `rate_func(alpha)` itself,
    so `lag_ratio` and `reverse_rate_function` reach nothing, as there."""

    def __init__(self, mobject, path, suspend_mobject_updating: bool = False, **kwargs):
        _handles_only((path,), type(self).__name__)
        self.path = path
        super().__init__(mobject, suspend_mobject_updating=suspend_mobject_updating, **kwargs)

    def _handles(self) -> list:
        return [*self.mobjects, self.path]

    def _reads_whole(self):
        """The path this move walks whole: the compile refuses the move where that path's
        visible range changes during it (`WALKS_WHOLE_PATH`)."""
        return self.path

    def _plan(self, compiler) -> None:
        """Before the compile emits anything: whether the path's transform, or an
        ancestor's, may change while the move runs (`compiler.may_change_during`), which
        decides between reading the path where it stands at the move's start and reading
        it at each instant; and the path as built, taken while no clip is on it."""
        _local_curves(self.path, type(self).__name__)
        self._path_moves = bool(compiler.may_change_during(self.path.node, self))
        self._as_built = _as_built(self.path)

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
        # unplanned (a compile that does not plan), the path is read at each instant
        point = _path_point(self.path, type(self).__name__, getattr(self, "_path_moves", True),
                            getattr(self, "_as_built", None))
        centre, rate = made["centre"], self.rate_func
        out = []
        for node, frame in made["nodes"]:
            def value(p, cur, frame=frame):
                at = point(rate(p))
                step = frame.vector([_add(at[d], -centre[d]) for d in range(3)])
                return tuple(_add(cur[d], step[d]) for d in range(3))

            out.append(Change(node, "translation", value))
        return out


_TRANSFORM = ("translation", "angle", "scale", "rotation")


def _path_point(path, name: str, moves: bool, as_built):
    """`alpha -> the path's point at proportion alpha` as `MoveAlongPath` reads it (the
    module's docstring): as built off the scene; on it, through its node's world
    transform, captured at the move's start where nothing moves the path during the move
    (`moves` false) and at each instant otherwise, and as built wherever every node from
    the path's up to the scene stands at its base transform. `as_built` is what `_plan`
    took; unplanned, the path as built is taken here from its node's base, for a node
    that is the scene's child."""
    from palladion.mobject.membership import _is_root

    curves = _local_curves(path, name)
    top = path.node
    while top is not None and top.parent is not None:
        top = top.parent
    if not _is_root(top):
        curves, off = path._scene_curves()
        return _built(np.asarray(curves, dtype=float), off)
    node, captured = path.node, not moves
    if as_built is None:
        base = _base_transform(node)
        as_built = None if base is None else (_placed(curves, base), [(node, base)])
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
    local = getattr(path, "_local_points", None)
    if local is None:
        raise NotImplementedError(f"{name} along {path!r}: its geometry is the build's (not points Python holds), so "
                                  "its curves and their lengths are not known here; move along a path")
    curves = np.asarray(local(False), dtype=float)
    if not len(curves):  # Manim's point_from_proportion refuses it
        raise Exception("Cannot call Mobject.point_from_proportion for a Mobject with no points")
    return curves


def _as_built(path):
    """The path on the scene as built, before the compile writes clips: its points in the
    scene (what the handle holds: Manim's points) and each node from the path's up to
    the scene with its base transform. None where there is no such read, and the path is
    read through its world transform alone: off the scene, where a translation or a
    transform is an expression, or where a layout container places it at build (its slot
    is not a node's property, and the handle cannot read where it is)."""
    from palladion.mobject.membership import _is_root, owner_of
    from palladion.mobject.owner import LayoutOwner

    h = path
    while (o := owner_of(h)) is not None:
        if isinstance(o, LayoutOwner):
            return None
        h = o
    chain, n = [], path.node
    while n is not None and not _is_root(n):
        base = _base_values(n)
        if base is None:
            return None
        chain.append((n, base))
        n = n.parent
    if n is None:
        return None
    curves, off = path._scene_curves()
    if any(o is not None for o in off):
        return None
    return np.asarray(curves, dtype=float), chain


def _built(curves: np.ndarray, off: tuple):
    """`alpha -> the point` of a path as built: Manim's table of `curves` (scene
    coordinates), plus a translation that is an expression."""
    lengths = curve_lengths(curves)

    def at(alpha):
        p = point_at(curves, alpha, lengths)
        return tuple(p[d] if off[d] is None else off[d] + p[d] for d in range(3))

    return at


def _base_transform(node):
    """The base transform of a node that is the scene's child (`_base_values`); else
    None (an owner moves it too)."""
    from palladion.mobject.membership import _is_root

    return _base_values(node) if _is_root(node.parent) else None


def _base_values(node):
    """The node's base transform, `{property: numbers}`, where every component is a
    number; else None (a component follows an expression)."""
    from palladion.mobject.values import fold, is_expr

    out = {}
    for prop in _TRANSFORM:
        base = node.base(prop)
        values = [fold(b) for b in (base if isinstance(base, tuple) else (base,))]
        if any(is_expr(v) for v in values):
            return None
        out[prop] = [float(v) for v in values]
    return out


def _placed(local: np.ndarray, base: dict) -> np.ndarray:
    """The path's points under its node's base transform, with the arithmetic of the
    handle's own read (`VMobject._view`), so they are the points the handle holds."""
    from palladion.mobject.frame import quaternion_matrix

    A = local
    rotation, angle, scale = tuple(base["rotation"]), base["angle"][0], tuple(base["scale"])
    if not (rotation == (0.0, 0.0, 0.0, 1.0) and angle == 0 and scale == (1, 1, 1)):
        c, s = math.cos(angle), math.sin(angle)
        Rz = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
        A = A @ ((quaternion_matrix(rotation) @ Rz) * np.array(scale)).T
    t = np.array(base["translation"])
    if t.any():
        A = A + t
    return A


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
