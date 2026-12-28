"""What touches a figure: limbs and other things as capsules, and how a bone or a chain keeps off them.

**A bone kept to one side** (`beside`) is a formula of what it is given and has no memory: a skirt's front before the thigh, a sleeve over a
wrist. **What falls on something and lies there** has a memory, and is worked out in steps (`landing`).

**A drawing's capsules** (`capsules`) are those that throw its shadow (`light.form.limbs`): few, which fill its outline, and go as it does, on a joint, along an arm that
bends or by itself."""

from __future__ import annotations

import contextlib
import math
from dataclasses import dataclass
from typing import Iterable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core.nodes import ReadTarget
from palladion.expr import read
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.light import form as F
from palladion.mobject.membership import owner_of
from palladion.mobject.values import fold

from .reads import a_reader, as_it_begins

#: The most capsules that stand for one drawing on which something lies.
MOST = 4
#: And of all that one chain lies on: `landing` keeps a bit of each in one number. Beyond that the thickest stay.
ALL = 40
#: They follow its outline to so much of how thick what lies there is, and at least to so much of its size.
CLOSE, SIZE = .3, .008
#: So thin a thing, of how thick what lies there is, and no longer than that is wide, holds nothing by itself.
SMALL = .8
#: An edge that something lies on is straight, and at least so long, of the drawing's size.
EDGE, STRAIGHT = .2, .002
#: A drawing that bends does so between the ends of a capsule where what moves its middle strays so far from what moves them.
BENDS = .2


class Capsule(NamedTuple):
    """A limb, a head, a table's edge: two ends and how thick it is there; numbers or expressions, in one space with what touches it."""

    a: tuple
    b: tuple
    ra: object
    rb: object


def nearest(a, b, c, d, m=X) -> tuple:
    """Where two straight lines, a to b and c to d, are nearest one another: how far along each. Where they run beside each other, the middle of the first."""
    ux, uy, vx, vy, rx, ry = b[0] - a[0], b[1] - a[1], d[0] - c[0], d[1] - c[1], a[0] - c[0], a[1] - c[1]
    uu, vv, uv, ur, vr = ux * ux + uy * uy + 1e-18, vx * vx + vy * vy + 1e-18, ux * vx + uy * vy, ux * rx + uy * ry, vx * rx + vy * ry
    even = 1e-3 * uu * vv
    s = m.clip((uv * vr - ur * vv + .5 * even) / (uu * vv - uv * uv + even), 0.0, 1.0)
    f = m.clip((uv * s + vr) / vv, 0.0, 1.0)
    return m.clip((uv * f - ur) / uu, 0.0, 1.0), f


def _least(bx, by, long, x, y, r, m) -> tuple:
    """How far to either side of the way to a ball a bone from (`bx`, `by`) has to go to pass it, and whether it gets there."""
    dx, dy = x - bx, y - by
    d = m.sqrt(dx * dx + dy * dy + 1e-18)
    r = m.minimum(r, d)  # from inside it the bone goes straight out of its way, and nothing jumps as its root comes in
    by_side = m.arcsin(m.minimum(r / d, 1.0))
    by_tip = m.arccos(m.clip((d * d + long * long - r * r) / (2 * d * long), -1.0, 1.0))
    return m.where(d * d - r * r <= long * long, by_side, by_tip), d < long + r, dx, dy


def beside(at, angle, long, body: Capsule, side: int, thick=0.0, m=X):
    """The way (radians) of a bone `long` from the place `at` that would go by `angle`, turned so far to its `side`, 1 against the clock and -1 with it, that it
    and what is drawn `thick` to that side of it clear the capsule. Where it is clear already it goes as it would. The body is before it: less than a half
    turn from its way. `m`: with what it is worked out, expressions or numbers (`numpy`)."""
    s, (bx, by), out = float(side), at, angle

    def past(limit, there) -> None:
        nonlocal out
        off = limit - angle
        off = off - math.tau * m.floor(off / math.tau + .5)  # the nearer way round
        out = m.where(there & (s * off > s * (out - angle)), angle + off, out)

    for (x, y), r in ((body.a, body.ra), (body.b, body.rb)):
        half, there, dx, dy = _least(bx, by, long, x, y, r + thick, m)
        past(m.arctan2(dy, dx) + s * half, there)
    # Its tip against the straight side between the two ends.
    ux, uy = body.b[0] - body.a[0], body.b[1] - body.a[1]
    size = m.sqrt(ux * ux + uy * uy + 1e-18)
    ux, uy = ux / size, uy / size
    along, high = (bx - body.a[0]) * ux + (by - body.a[1]) * uy, (by - body.a[1]) * ux - (bx - body.a[0]) * uy
    r = thick + body.ra + (body.rb - body.ra) * m.clip(along / size, 0.0, 1.0)
    left = m.where(high >= 0, 1.0, -1.0)
    v = left * (m.minimum(r, abs(high)) - abs(high)) / long
    lean = m.arcsin(m.clip(v, -1.0, 1.0))
    turn = m.where(left * s > 0, lean, math.pi - lean)
    tip = along + long * m.cos(turn)
    past(m.arctan2(uy, ux) + turn, (abs(v) <= 1.0) & (tip >= 0) & (tip <= size))
    return out


_FIRSTS: list = [None]


@contextlib.contextmanager
def firsts():
    """While held, what values are made of is worked out once for `at_first`, however many share it: nothing they read is changed meanwhile."""
    before, _FIRSTS[0] = _FIRSTS[0], _FIRSTS[0] or a_reader()
    try:
        yield
    finally:
        _FIRSTS[0] = before


def at_first(value, instead=None):
    """What a value is as the film begins, `instead` where that isn't known as it is written."""
    try:
        return as_it_begins(X.lift(value), of_all=True, before=_FIRSTS[0])
    except (DiagnosticError, NotImplementedError, ValueError, TypeError):
        if _FIRSTS[0] is not None:
            _FIRSTS[0] = a_reader()  # it was left in the middle of something
        return instead


class Lies(NamedTuple):
    """A capsule of a drawing, in the scene as expressions: its two ends, how far it has turned, how thick it is there; whether it is seen, of several drawings one; which body it is of; and whether that is a figure's limb."""

    a: tuple
    b: tuple
    turn: object
    ra: object
    rb: object
    seen: object
    of: int
    limb: bool = False


@dataclass(frozen=True, eq=False, repr=False)
class _Whose(ReadTarget):
    """A read of where a thing stands that knows whose it is: asked at a line of the script, it is answered as the script has that thing there."""

    group: object = None

    def _key(self):
        return (*super()._key(), id(self.group))


def stands(h, element: int) -> X.Expr:
    """An element of an object's place in the scene."""
    return read(_Whose(h.node, "world", fb.PropertyId.Translation, element, False, group=h))


def capsules(paths: Iterable, thick: float = 0.0, small: bool = True, off: bool = False) -> list[Lies]:
    """Those of drawn paths, on figures or not. What goes together is one body: a head with its hair. `thick`: how thick what lies there is, in the scene; `small`: with what
    is so much smaller than that that nothing would lie on it, a button or the bow of a pair of glasses; `off`: with what nobody has put on the scene yet."""
    from .parts import Carried, ImageMobject, edge_of, half_stroke
    from .sheet import lying

    groups: dict = {}
    for h in paths:
        if getattr(h.node, "points", None) is None or not h._has_own_points() or h._owns_members():
            continue
        if (seen := _shown(h.node, off)) is None:
            continue
        on, joint, top = lying(h), None, h
        limb = on is not None
        while (top := owner_of(top)) is not None:
            limb = limb or isinstance(top, Carried)
            if joint is None and on is not None and on.sheet is None and isinstance(top, Carried):
                joint = top._joint
        if on is not None:
            if on.points is None:
                continue
            by, sheet, verbs, points, M, t = on.by, on.sheet, on.verbs, on.points, on.M, on.t
        else:
            try:
                verbs, points = np.asarray(h.node.verbs), np.asarray(h.node.points, float).reshape(-1, 2)
            except (TypeError, ValueError, AttributeError):
                raise TypeError(f"{h!r} can't be lain on: its outline goes by values") from None
            by, sheet, M, t = h, None, np.eye(2), np.zeros(2)
        lines = F.flattened(verbs, points)
        if isinstance(h, ImageMobject) and (edge := edge_of(h, M, t)) is not None:
            lines = [_hull(edge)]
        if not lines:
            continue
        key = id(by), sheet, None if joint is None else joint.name, tuple(seen), limb
        groups.setdefault(key, (by, sheet, joint, seen.values(), limb, []))[5].append((lines, bool(getattr(h.node, "fill_rule", 0)), _empty(h), half_stroke(h, None)))
    out = [c for g in groups.values() for c in _of_group(*g, thick, small)]
    if len(out) > ALL:
        out = sorted(out, key=lambda c: -at_first(X.maximum(c.ra, c.rb), 0.0))[:ALL]
    return out


def _shown(node, off: bool = False) -> dict | None:
    """What says whether a path is on the scene and seen there, now: each by whose it is, for those that change; None for one that never is. Asked when the film is written, whose plays
    have by then said when a thing comes and goes."""
    out: dict = {}
    while node.type_name != "Scene":
        seen = fold(node.base("visible"))
        if node.clips("visible"):
            out[id(node)] = node.read("visible") > .5
        elif isinstance(seen, X.Expr):
            out[id(node)] = seen if seen.type == X.Type.Bool else seen > .5
        elif seen <= .5:
            return None
        if (node := node.parent) is None:
            return out if off else None  # nobody has put it on the scene
    return out


def _empty(h) -> bool:
    seen = fold(h.node.base("fill_opacity"))
    return not isinstance(seen, X.Expr) and seen <= 0


def _hull(points: np.ndarray) -> np.ndarray:
    from scipy.spatial import ConvexHull

    return points[ConvexHull(points).vertices]


def _of_group(by, sheet, joint, seen: Iterable, limb: bool, outlines: list, thick: float, small: bool) -> list[Lies]:
    a, b, c, d, x, y = (stands(by, i) for i in (0, 1, 4, 5, 12, 13))
    size = X.sqrt(abs(a * d - b * c) + 1e-18)
    thick = thick / at_first(size, 1.0)
    ways = _ways([o[:2] for o in outlines if not o[2]], CLOSE * thick, None if sheet is None else lambda p: np.asarray(by._sheet(sheet).way.weights(p), float))
    for lines, _, empty, half in outlines:
        if empty and half > 0:  # a line by itself is as thick as its stroke
            ways += [((*p, half), (*q, half)) for line in lines for p, q in zip(*(lambda k: (line[k[:-1]], line[k[1:]]))(_few(line, half)))][:LINE]
    if not small:
        ways = [w for w in ways if max(w[0][2], w[1][2]) > SMALL * thick or math.dist(w[0][:2], w[1][:2]) > 4 * thick]
    if not ways:
        return []
    out = []
    there = _goes(by, sheet, joint, np.array([end[:2] for way in ways for end in way]))
    there = [(a * p + c * q + x, b * p + d * q + y) for p, q in there]
    shows = True
    for one in seen:
        shows = one if shows is True else shows & one
    for k, ((*_, ra), (*_, rb)) in enumerate(ways):
        p, q = there[2 * k:2 * k + 2]
        apart = math.hypot(ways[k][1][0] - ways[k][0][0], ways[k][1][1] - ways[k][0][1]) > .05 * (ra + rb)
        if apart:
            turn = X.arctan2(q[1] - p[1], q[0] - p[0])
        else:  # a ball turns with what it is on
            turn = X.arctan2(b, a) + (joint.node.read("angle") if joint is not None else 0.0)
        out.append(Lies(p, q, turn, ra * size, rb * size, shows, id(by), limb))
    return out


LINE = 6


def _few(line: np.ndarray, off: float) -> list[int]:
    """The places of a line, in however many dimensions, straight between which it goes no farther `off`."""
    out, todo = {0, len(line) - 1}, [(0, len(line) - 1)]
    while todo:
        i, j = todo.pop()
        if j - i < 2:
            continue
        way, q = line[j] - line[i], line[i + 1:j] - line[i]
        f = np.clip(q @ way / max(float(way @ way), 1e-300), 0, 1)
        far = np.linalg.norm(q - f[:, None] * way, axis=1)
        k = int(far.argmax())
        if far[k] > off:
            out.add(i + 1 + k)
            todo += [(i, i + 1 + k), (i + 1 + k, j)]
    return sorted(out)


def _ways(outlines: list, fine: float = 0.0, weights=None) -> list[tuple]:
    """The capsules of a body, each (x, y, radius) at both its ends: the few that follow its outline to about `fine`, and one under each long straight edge, which these
    would leave round. `weights`: by what the places of one that bends go: a capsule is cut where it does."""
    outlines = [(lines, evenodd) for lines, evenodd in outlines if min(np.ptp(np.vstack(lines), 0)) > 1e-6]
    if not outlines:
        return []
    size = float(np.ptp(np.vstack([line for lines, _ in outlines for line in lines]), 0).max())
    fine = max(fine, SIZE * size)
    out = _fitted(outlines, fine, weights)
    if len(outlines) == 1:
        edges = []
        for line in outlines[0][0]:
            ring = np.vstack([line, line[:1]])
            ring = ring[_few(ring, STRAIGHT * size)]
            turns = np.sign(np.sum(ring[:-1, 0] * ring[1:, 1] - ring[1:, 0] * ring[:-1, 1]))
            for u, v in zip(ring, ring[1:]):
                way = v - u
                long = float(np.hypot(*way))
                if long < EDGE * size:
                    continue
                way = way / long
                r = min(.25 * long, .06 * size)
                into = np.array([-way[1], way[0]]) * turns * r
                a, b = u + way * r + into, v - way * r + into
                edges.append((long, ((*map(float, a), r), (*map(float, b), r))))
        for _, way in sorted(edges, reverse=True)[:4]:
            out += [w for w in ([way] if weights is None else _cut(way, weights)) if _beyond(w, out) > fine]
    return out


def _fitted(outlines: list, fine: float, weights=None) -> list[tuple]:
    """Those that follow outlines: begun as the one that throws the most of its shadow (`light.form.limbs`), then moved and widened until the outline runs along it, cut where
    the drawing bends, and one more as long as the outline is off by more than `fine`."""
    from scipy import ndimage
    from scipy.optimize import least_squares

    p = np.vstack([line for lines, _ in outlines for line in lines])
    grid = F.Grid((*p.min(0), *p.max(0)), 64, 3)
    inside = np.zeros((grid.rows, grid.cols), bool)
    for lines, evenodd in outlines:
        inside |= grid.inside(lines, evenodd)
    rings = [np.vstack([line, line[:1]]) for lines, _ in outlines for line in lines]
    p = np.vstack([_even(ring, 1.5 * grid.cell) for ring in rings])
    room, beyond = ndimage.distance_transform_edt(inside), ndimage.distance_transform_edt(~inside) * grid.cell
    p = p[grid.seen(room, *p.T) < 2]  # the outline of all of them together
    ways, out = F.limbs(grid, inside), []
    if not len(p) or not ways:
        return ways[:1]
    (x0, y0), (x1, y1), turn = p.min(0), p.max(0), np.linspace(0, math.tau, 16, endpoint=False)
    around, most = np.stack([np.cos(turn), np.sin(turn)], 1), room.max() * grid.cell

    def off(q):  # the drawing's outline from theirs, and theirs where it is outside the drawing
        ends = q.reshape(-1, 2, 3)
        theirs = (ends[:, :, None, :2] + ends[:, :, None, 2:] * around).reshape(-1, 2)
        return np.concatenate([_off(p, ends), grid.seen(beyond, *theirs.T)])

    def fitted(to: list) -> tuple[list, float]:
        low, high = np.tile((x0, y0, 0), 2 * len(to)), np.tile((x1, y1, 1.02 * most), 2 * len(to))
        q = np.array(to, float)
        long = (y1 - y0, x1 - x0)
        for way in q:  # a ball would find no way to grow long
            if math.dist(way[0, :2], way[1, :2]) < .2 * most:
                way[0, int(long[0] > long[1])] -= .1 * most
                way[1, int(long[0] > long[1])] += .1 * most
        q = least_squares(off, np.clip(q.ravel(), low + 1e-9, high - 1e-9), bounds=(low, high), x_scale=max(grid.size), max_nfev=40).x
        return [(tuple(map(float, a)), tuple(map(float, b))) for a, b in q.reshape(-1, 2, 3)], float(np.quantile(np.abs(off(q)[:len(p)]), .95))  # corners stay round

    cut = lambda out: out if weights is None else [piece for way in out for piece in _cut(way, weights)]  # noqa: E731
    out, far = fitted([ways.pop(0)])
    while far > fine and len(out) < MOST:
        if len(more := cut(out)) == len(out):
            if not ways:
                break
            more = out + [ways.pop(max(range(len(ways)), key=lambda k: _beyond(ways[k], out) * math.sqrt(ways[k][0][2] + ways[k][1][2])))]
        out, far = fitted(more[:MOST])
    return cut(out)


def _even(line: np.ndarray, step: float) -> np.ndarray:
    """Places along a line, `step` apart."""
    long = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(line, axis=0).T))])
    at = np.linspace(0, long[-1], max(int(long[-1] / step), 1), endpoint=False)
    return np.stack([np.interp(at, long, line[:, a]) for a in (0, 1)], 1)


def _off(p: np.ndarray, ways) -> np.ndarray:
    """How far places are outside capsules, less than 0 in one."""
    a, b = (np.asarray(ways, float)[:, k] for k in (0, 1))
    d = (b - a)[:, None, :2]
    q = p - a[:, None, :2]
    f = np.clip((q * d).sum(2) / np.maximum((d * d).sum(2), 1e-300), 0, 1)
    return (np.hypot(*np.moveaxis(q - f[..., None] * d, 2, 0)) - a[:, None, 2] - f * (b - a)[:, None, 2]).min(0)


def _cut(way: tuple, weights) -> list[tuple]:
    """A capsule in pieces, three at the most, each of which goes about as its two ends do."""
    a, b = (np.array(end) for end in way)
    w, ends = weights((a + np.linspace(0, 1, 17)[:, None] * (b - a))[:, :2]), [0, 16]
    while len(ends) < 4:
        strays = {}
        for i, j in zip(ends, ends[1:]):
            for k in range(i + 1, j):
                strays[k] = float(np.linalg.norm(w[k] - w[i] - (k - i) / (j - i) * (w[j] - w[i])))
        k = max(strays, key=strays.get)
        if strays[k] < BENDS:
            break
        ends = sorted([*ends, k])
    at = [tuple(map(float, a + k / 16 * (b - a))) for k in ends]
    return list(zip(at, at[1:]))


def _beyond(way: tuple, others: Sequence[tuple]) -> float:
    """How far a capsule comes out of others."""
    a, b = (np.array(end) for end in way)
    q, turn = (a + np.linspace(0, 1, 9)[:, None] * (b - a))[:, None], np.linspace(0, math.tau, 16, endpoint=False)
    return float(_off((q[..., :2] + q[..., 2:] * np.stack([np.cos(turn), np.sin(turn)], 1)).reshape(-1, 2), others).max())


def _goes(by, sheet, joint, points: np.ndarray) -> list[tuple]:
    """Where places of a figure as it was drawn are now, in its own coordinates."""
    if sheet is not None:
        s, out = by._sheet(sheet), []
        for p, w in zip(points, np.asarray(s.way.weights(points), float)):
            out.append(tuple(float(p[a]) + sum((float(w[k]) * s.values[k][a] for k in np.nonzero(np.abs(w) > 1e-3)[0]), 0.0) for a in (0, 1)))
        return out
    if joint is None:
        return [tuple(map(float, p)) for p in points]
    (rx, ry), (x, y), turn = by._rest(joint.name), (joint.node.read("translation", 0), joint.node.read("translation", 1)), joint.node.read("angle")
    co, si = X.cos(turn), X.sin(turn)
    return [(x + co * (p - rx) - si * (q - ry), y + si * (p - rx) + co * (q - ry)) for p, q in points.tolist()]
