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

**The path as it is at each frame.**

- A path on the scene that nothing moves is read as built: Manim's length table of its
  points, so the walk takes the side Manim takes at every proportion, a boundary
  between subpaths apart included. Whether nothing moves it is decided at each instant
  by its node's transform (its translation, turn, scale and rotation equal to its
  base), so a path the timeline moves away and back is read as built again.
- A path on the scene that the timeline moves (its node's transform, or an owner's) is
  read through its node's world transform at each instant (AD6), with the length table
  of its own points under that transform: a move, turn, scale or stretch gives Manim's
  point at that frame. A proportion exactly on a boundary between subpaths apart of a
  path being moved may take either side: Manim's table is of points it edited in place,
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
from palladion.rate import smooth
from palladion.timeline.animation import Animation, Change, _handles_only

from ._proportion import curve_lengths, point_at, sample_curve


# What the compile raises for a move beside a change of its path's visible range (the
# check is the compile's: `_reads_whole`).
WALKS_WHOLE_PATH = ("MoveAlongPath walks the whole of its path, and this path's visible range changes while the "
                    "object moves along it: Manim walks the part of the path drawn so far, so the object trails the "
                    "drawn end. Move along a copy of the path (`MoveAlongPath(mob, path.copy())`), which Manim "
                    "walks whole as well")


class MoveAlongPath(Animation):
    """Moves `mobject`'s centre along `path`, from the path's start to its end at the rate
    function of progress."""

    def __init__(self, mobject, path, suspend_mobject_updating: bool = False, *, run_time=1.0, rate_func=smooth,
                 lag_ratio: float = 0.0, key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        _handles_only((path,), type(self).__name__)
        self.path = path
        self.suspend_mobject_updating = suspend_mobject_updating

    def _handles(self) -> list:
        return [*self.mobjects, self.path]

    def _reads_whole(self):
        """The path this move walks whole: the compile refuses the move where that path's
        visible range changes during it (`WALKS_WHOLE_PATH`)."""
        return self.path

    def changes(self) -> list[Change]:
        from palladion.mobject.animate import _Views
        from palladion.mobject.membership import _is_root

        mobject, path = self.mobjects[0], self.path
        name = type(self).__name__
        path.throw_error_if_no_points()
        point = _path_point(path, name)
        centre = _Views(captured=True).view(mobject).get_center()  # Manim's move_to: from where it stands
        out = []
        for m in mobject._carriers():
            node = m.node
            if node.parent is not None and not _is_root(node.parent):
                raise NotImplementedError(f"{name} moves {m!r}, whose node is drawn inside another's "
                                          f"({node.parent.type_name}): a move in the scene's coordinates through its "
                                          "owner's transform is not available yet; move the owner along the path")
            out.append(Change(node, "translation", lambda p, cur: tuple(
                _add(cur[d], _add(point(self.rate_func(p))[d], -centre[d])) for d in range(3))))
        return out


_TRANSFORM = ("translation", "angle", "scale", "rotation")


def _path_point(path, name: str):
    """`alpha -> the path's point at proportion alpha` as `MoveAlongPath` reads it (the
    module's docstring): as built off the scene; on it, as built while its node's
    transform is its base, else through its node's world transform. What is read as
    built is taken here, before the compile writes clips on the path."""
    from palladion.mobject.membership import _is_root

    top = path.node
    while top is not None and top.parent is not None:
        top = top.parent
    local = getattr(path, "_local_points", None)
    if local is None:
        raise NotImplementedError(f"{name} along {path!r}: its geometry is the build's (not points Python holds), so "
                                  "its curves and their lengths are not known here; move along a path")
    if not _is_root(top):
        curves, off = path._scene_curves()
        return _built(np.asarray(curves, dtype=float), off)
    curves = np.asarray(local(False), dtype=float)
    node = path.node
    W = [[node.read_world(4 * col + row) for col in range(4)] for row in range(3)]
    lengths = _lengths_under(curves, W)
    base = _base_transform(node)
    built = None if base is None else _built(_placed(curves, *base), (None, None, None))

    def at(alpha):
        p = point_at(curves, alpha, lengths)
        live = tuple(_add(_add(_add(_mul(W[i][0], p[0]), _mul(W[i][1], p[1])), _mul(W[i][2], p[2])), W[i][3])
                     for i in range(3))
        if built is None:
            return live
        return tuple(X.where(_at_base(node, base), b, v) for b, v in zip(built(alpha), live, strict=True))

    return at


def _built(curves: np.ndarray, off: tuple):
    """`alpha -> the point` of a path as built: Manim's table of `curves` (scene
    coordinates), plus a translation that is an expression."""
    lengths = curve_lengths(curves)

    def at(alpha):
        p = point_at(curves, alpha, lengths)
        return tuple(p[d] if off[d] is None else off[d] + p[d] for d in range(3))

    return at


def _base_transform(node):
    """The node's base transform, `{property: numbers}`, where the node is the scene's
    child and every component is a number; else None (an owner moves it too, or a
    component follows an expression)."""
    from palladion.mobject.membership import _is_root
    from palladion.mobject.values import fold, is_expr

    if not _is_root(node.parent):
        return None
    out = {}
    for prop in _TRANSFORM:
        base = node.base(prop)
        values = [fold(b) for b in (base if isinstance(base, tuple) else (base,))]
        if any(is_expr(v) for v in values):
            return None
        out[prop] = [float(v) for v in values]
    return (out,)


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


def _at_base(node, base: tuple):
    """Whether the node's transform is its base at the instant, as a condition: each
    component read equal to its base number."""
    cond = None
    for prop, values in base[0].items():
        for i, b in enumerate(values):
            same = X.eq(node.read(prop, i), b)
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
