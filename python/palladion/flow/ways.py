"""What things go along: any curve the SDK draws, read once and in one form (`ways`), so that a new kind of curve is one
case more here and none elsewhere.

A **way** is one unbroken stroke. A path of several strokes, a group and a list give one each, in order. A way says where it
is in the coordinates of the node that draws it, by numbers where its shape is one for the whole film (`points`, as close to
the curve as `CLOSE`), or by a formula of the share of its parameter where the shape follows a value (`formula`)."""

from __future__ import annotations

import math
from collections.abc import Callable
from dataclasses import dataclass, field

import numpy as np

from palladion import expr as X
from palladion.expr import Expr
from palladion.mobject.frame import linear_of
from palladion.mobject.handle import Mobject
from palladion.mobject.values import fold, is_expr

CLOSE = 2e-5  # scene units: how near `points` lie to the curve they stand for
_LOOKS = 4096  # places at which a formula that stands still is read
_KNOTS = 128  # pieces in which a formula that changes is measured
_BENT = 12  # and each curved piece of a path whose points change
_SAME = 1e-6


@dataclass(eq=False)
class Way:
    """One stroke. `node`: what carries it, whose world transform counts at every moment (None: the scene's own coordinates).
    `points`: n by 3, close to each other. `formula`: of a share of its parameter, three expressions, where its shape
    follows a value; `knots` its even pieces by that share, between which it is nearly straight. `said`: what an author calls it."""

    node: object
    points: np.ndarray | None
    closed: bool
    said: str
    formula: Callable | None = None
    knots: int = 0
    of: object = None
    base: np.ndarray = field(default=None, repr=False)  # 3 by 4: where the node stands as the scene is made


def _refuse(message: str, fix: str | None = None):
    from palladion.expr import call_site
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError("FLOW_INVALID", message, *call_site(), fix=fix)


def ways(along) -> list[Way]:
    """The ways of `along`: an object, a group or a list of objects, or points as rows of two or three numbers."""
    if isinstance(along, Mobject):
        found = _of_object(along)
    elif _listed(along):
        found = [w for a in along for w in ways(a)]
    else:
        found = [_of_points(along)]
    if not found:
        _refuse(f"{along!r} has no line to go along.")
    for w in found:
        w.base = _stands(w.node)
    return found


def _listed(along) -> bool:
    return isinstance(along, (list, tuple)) and len(along) > 0 and any(isinstance(a, Mobject) for a in along) or \
        isinstance(along, (list, tuple)) and len(along) > 0 and isinstance(along[0], (list, tuple, np.ndarray)) and np.ndim(along[0]) == 2


def _of_points(given) -> Way:
    try:
        p = np.asarray(given, dtype=float)
    except (TypeError, ValueError):
        p = np.zeros(0)
    if p.ndim != 2 or p.shape[1] not in (2, 3) or len(p) < 2 or not np.isfinite(p).all():
        _refuse(f"along= is an object that draws a line, a list of them, or the points of one as rows of 2 or 3 finite numbers; not {type(given).__name__}"
                + (f" of {np.shape(given)}" if np.ndim(given) else ""))
    p = p if p.shape[1] == 3 else np.column_stack((p, np.zeros(len(p))))
    return _still(None, p, "the points")


def _still(node, p: np.ndarray, said: str, closed: bool | None = None, of=None) -> Way:
    p = p[np.r_[True, np.linalg.norm(np.diff(p, axis=0), axis=1) > 0]]
    if len(p) < 2:
        _refuse(f"{said} has no length to go along.")
    if closed is None:
        closed = len(p) > 2 and np.linalg.norm(p[0] - p[-1]) <= 1e-5 * (1 + np.abs(p).max())
    return Way(node, p, bool(closed), said, of=of)


def _of_object(h: Mobject) -> list[Way]:
    from palladion.core import ParametricCurve, SampledCurve
    from palladion.geometry.tips import ArrowTip
    from palladion.three_d.curve import Curve3D

    said = f"the {type(h).__name__}" + (f" {h.key!r}" if h.key else "")
    if isinstance(h, Curve3D):
        return [_of_curve3d(h, said)]
    if isinstance(h.node, SampledCurve):
        return [_still(h.node, np.column_stack((h.node.values[rows], np.zeros(len(h.node.values[rows])))), said, of=h) for _, _, rows in h._sample_runs()]
    if isinstance(h.node, ParametricCurve):
        return _of_plot(h, said)
    own = getattr(h, "_local_points", None)
    found = _of_path(h, np.asarray(own(False)), said) if own is not None and h.node is not None and len(own(False)) else []
    for m in h.submobjects:
        if not isinstance(m, ArrowTip):
            found += _of_object(m)
    if not found and not h.submobjects:
        _refuse(f"{said} draws no line to go along.", "Give a line, a shape, a plotted function, a Curve3D, or points.")
    return found


def _stands(node) -> np.ndarray:
    """Where `node` stands as the scene is made: its world transform by the numbers it starts from, 3 by 4."""
    A = np.eye(3, 4)
    while node is not None:
        L = np.column_stack((linear_of(node), np.array(node.base("translation"), dtype=object)))
        L = np.array([[_number(v) for v in row] for row in L])
        A = np.column_stack((L[:, :3] @ A[:, :3], L[:, :3] @ A[:, 3] + L[:, 3]))
        node = node.parent
    return A


def _number(v) -> float:
    v = fold(v)
    if not is_expr(v):
        return float(v)
    got = starts((v,))
    if got is None:  # only the engine knows where it stands: what is counted from it here is a first measure alone
        return math.nan
    return float(got[0])


def starts(exprs, params=()) -> list | None:
    """Expressions as the scene starts, their parameters arrays of numbers; None where that is not known."""
    from palladion.layout.ink import _Over

    class Start(_Over):
        def value(self, e, frame):
            return 0.0 if e.op == X.Op.Time else super().value(e, frame)

    over = Start(params, {})
    try:
        with np.errstate(all="ignore"):
            return [np.asarray(over.value(X.lift(e), None), float) for e in exprs]
    except Exception:  # noqa: BLE001 -- it reads where another object is, which the engine alone knows
        return None


# -- the kinds of curve ------------------------------------------------------------------------------------------------------
def _of_path(h, p: np.ndarray, said: str) -> list[Way]:
    """A path's strokes: cubics that go on from one another."""
    strokes = [p[a:b] for a, b in h._subpath_spans()]
    if p.dtype == object and any(isinstance(fold(v), Expr) for v in p.flat):
        return [_moving(h, s, said) for s in strokes]
    return [_still(h.node, _close(s.astype(float).reshape(-1, 4, 3)), said, of=h) for s in strokes if np.ptp(s.astype(float), 0).any()]


def _close(c: np.ndarray) -> np.ndarray:
    """Places along the cubics `c`, n by 4 by 3, whose straight joins lie within `CLOSE` of them."""
    bend = 6 * np.maximum(np.linalg.norm(c[:, 0] - 2 * c[:, 1] + c[:, 2], axis=1), np.linalg.norm(c[:, 1] - 2 * c[:, 2] + c[:, 3], axis=1))
    n = int(np.clip(math.ceil(math.sqrt(float(bend.max()) / (8 * CLOSE))), 1, 400))
    t = np.linspace(0, 1, n + 1)[:-1, None]
    b = np.hstack(((1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t**3))
    straight = bend <= 1e-12 * (1 + np.abs(c).max())
    if straight.all():
        return np.vstack((c[:, 0], c[-1:, 3]))
    return np.vstack((np.einsum("tk,nkd->ntd", b, c).reshape(-1, 3), c[-1:, 3]))


def _moving(h, s: np.ndarray, said: str) -> Way:
    """A stroke whose points follow values: its cubics, of which each takes as long a share."""
    c = [[tuple(fold(v) for v in p) for p in s[i:i + 4]] for i in range(0, len(s), 4)]
    n, straight = len(c), all(_straight(q) for q in c)

    def at(u):
        x = X.minimum(X.maximum(u, 0.0), 1.0) * n
        k = X.floor(X.minimum(x, n - .5)) if n > 1 else 0.0
        t = x - k
        r = 1 - t
        w = (r * r * r, 3 * t * r * r, 3 * t * t * r, t * t * t)

        def one(i, d):
            if straight:
                return X.lift(c[i][0][d]) * r + X.lift(c[i][3][d]) * t
            return sum((w[j] * X.lift(c[i][j][d]) for j in range(1, 4)), w[0] * X.lift(c[i][0][d]))

        def among(a, b, d):  # by halves, so that a path of many pieces asks few questions
            if b - a == 1:
                return one(a, d)
            m = (a + b) // 2
            return X.where(k < m - .5, among(a, m, d), among(m, b, d))

        return tuple(among(0, n, d) for d in range(3))

    ends = [_first(a, b) for a, b in zip(c[0][0], c[-1][3], strict=True)]
    return Way(h.node, None, n > 1 and all(ends), said, at, n * (1 if straight else _BENT), of=h)


def _first(a, b) -> bool:
    """Whether two coordinates are one: the same expression, or the same number."""
    return a is b or not is_expr(a) and not is_expr(b) and abs(a - b) <= _SAME or \
        is_expr(a) and is_expr(b) and (got := starts((X.lift(a) - X.lift(b),))) is not None and abs(float(got[0])) <= _SAME and str(a) == str(b)


def _straight(q) -> bool:
    """Whether a cubic is a line that goes evenly: its inner points a third and two thirds of the way."""
    for j, share in ((1, 1 / 3), (2, 2 / 3)):
        for d in range(3):
            v = fold(X.lift(q[j][d]) - (X.lift(q[0][d]) * (1 - share) + X.lift(q[3][d]) * share))
            if not is_expr(v):
                if abs(v) > 1e-9:
                    return False
                continue
            got = [_some(v, seed) for seed in range(3)]
            if any(g is None or abs(g) > 1e-9 for g in got):
                return False
    return True


def _some(v: Expr, seed: int) -> float | None:
    """`v` with some number for each thing it reads."""
    rng = np.random.default_rng(seed)
    kept: dict = {}

    def leaf(e):
        if e.op in (X.Op.Param, X.Op.Read, X.Op.Time) or not e.args and e.op not in (X.Op.Const, X.Op.LoopIndex, X.Op.LoopState):
            return X.const(kept.setdefault((int(e.op), e.index, id(e.owner) if e.owner is None else hash(e.owner)), rng.uniform(-3, 3)))
        return None

    out = fold(X.replace_leaves((v,), leaf)[0])
    return None if is_expr(out) else float(out)


def _of_plot(h, said: str) -> list[Way]:
    """A function's curve, by the formula that its node holds; one way for each piece between its breaks."""
    node = h.node
    a, b = node.t_range
    ends = [a, *node.cuts, b]
    out = []
    for low, high in zip(ends[::2], ends[1::2], strict=True):
        at = lambda u, low=low, high=high: _three(X.substitute(node.components, {0: low + (high - low) * u}))  # noqa: E731
        if any(e.has_time for e in node.components):
            out.append(Way(node, None, False, said, at, _KNOTS, of=h))
            continue
        t = np.linspace(low, high, _LOOKS + 1)
        got = starts(node.components, [t])
        p = np.column_stack([np.broadcast_to(g, t.shape) for g in (*got, np.zeros(1))[:3]])
        out.append(_still(node, p[np.isfinite(p).all(1)], said, of=h))
    return out


def _three(p) -> tuple:
    return (*p, X.const(0.0))[:3]


def _of_curve3d(h, said: str) -> Way:
    if h._line is not None:
        p, _, _, closed, _ = h._line
        p = np.asarray(p, float)
        return _still(h.node, np.vstack((p, p[:1])) if closed else p, said, closed or None, of=h)
    traced, low, high = h._curve
    if not is_expr(low) and not is_expr(high) and not any(e.has_time for e in traced):
        t = np.linspace(low, high, _LOOKS + 1)
        p = np.column_stack([np.broadcast_to(g, t.shape) for g in starts(traced, [t])])
        return _still(h.node, p, said, of=h)
    return Way(h.node, None, False, said, lambda u: X.substitute(traced, {0: X.lift(low) * (1 - X.lift(u)) + X.lift(high) * u}), _KNOTS, of=h)


__all__ = ["Way", "ways"]
