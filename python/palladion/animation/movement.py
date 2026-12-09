"""Manim's movement animations (C3 V5): `MoveAlongPath`.

Ported from `manim/animation/movement.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim's `MoveAlongPath` moves the subject's
centre, every frame, to the path's point at the rate function of progress
(`path.point_from_proportion(rate_func(alpha))`, then `move_to`), reading the path as
it is at that frame. Here that is a clip of each carrier node's translation: its value
at the start, plus the path's point less the subject's centre captured at the start
(AD7). The point is Manim's walk over the path's curves by their length table, as an
expression of progress (`_proportion.py`).

**A path the timeline moves.** A path on the scene is read through its node's world
transform at each instant (AD6), and its length table is that of its own points under
that transform at the instant: whatever the timeline does to the path's transform (a
move, a turn, a scale, a stretch, an owner's motion), the point is Manim's at that
frame. A path off the scene cannot be moved, and is read as built. What is not read is
a change of the path's points or of its drawn range while the subject moves (a
`Create` or a morph of the path beside it): Manim walks the part drawn at that frame,
and here the whole path (named in the class's diagnostics and V5's report).

Like Manim's class (`suspend_mobject_updating=False`) it suspends nothing: a property of
the subject that follows an expression keeps following it while the subject moves.
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.rate import smooth
from palladion.timeline.animation import Animation, Change, _handles_only

from ._proportion import point_at, sample_curve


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


def _path_point(path, name: str):
    """`alpha -> the path's point at proportion alpha` as `MoveAlongPath` reads it: live
    through its node's world transform when the path is on the scene, else as built."""
    from palladion.mobject.membership import _is_root

    top = path.node
    while top is not None and top.parent is not None:
        top = top.parent
    local = getattr(path, "_local_points", None)
    if local is None:
        raise NotImplementedError(f"{name} along {path!r}: its geometry is the build's (not points Python holds), so "
                                  "its curves and their lengths are not known here; move along a path")
    if not _is_root(top):
        from ._proportion import point_from_proportion

        return lambda alpha: tuple(point_from_proportion(path, alpha))
    curves = np.asarray(local(False), dtype=float)
    node = path.node
    W = [[node.read_world(4 * col + row) for col in range(4)] for row in range(3)]
    lengths = _lengths_under(curves, W)

    def at(alpha):
        p = point_at(curves, alpha, lengths)
        return tuple(_add(_add(_add(_mul(W[i][0], p[0]), _mul(W[i][1], p[1])), _mul(W[i][2], p[2])), W[i][3])
                     for i in range(3))

    return at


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
