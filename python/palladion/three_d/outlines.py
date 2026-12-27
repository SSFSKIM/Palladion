"""Flat outlines as solids need them (C5): the curves of a 2D shape cut into short sides, which loop is a hole in which,
the triangles that fill them, and a loop drawn in by a bevel's width. numpy alone."""

from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

from palladion.ir import builder

from .shapes import OUTLINE_ERROR, PIXELS_PER_UNIT

_CORNER = math.cos(math.radians(30))  # sides that turn by less are a curve cut up, as `Mesh`'s smooth normals take them
_MOST_SIDES = 200  # of one curve


class Line(NamedTuple):
    """A line of straight sides. `arrive` and `leave` are the curve's own directions into and out of each point, unit
    vectors that differ at a corner."""

    points: np.ndarray  # n x 2
    arrive: np.ndarray
    leave: np.ndarray
    closed: bool

    def reversed(self) -> Line:
        return Line(self.points[::-1], -self.leave[::-1], -self.arrive[::-1], self.closed)

    def smooth(self) -> np.ndarray:
        """Which points are no corners: there both sides share one normal."""
        s = (self.arrive * self.leave).sum(1) > _CORNER
        if not self.closed:
            s[0] = s[-1] = True
        return s


def _unit(v: np.ndarray) -> np.ndarray:
    size = np.linalg.norm(v, axis=-1, keepdims=True)
    return np.divide(v, size, out=np.zeros_like(v), where=size > 0)


def straight(points, closed: bool) -> Line:
    """The line through `points`, whose corners are its points."""
    p = np.asarray(points, float)
    keep = np.r_[True, np.linalg.norm(np.diff(p, axis=0), axis=1) > 1e-9]
    p = p[keep]
    if closed and len(p) > 1 and np.linalg.norm(p[0] - p[-1]) <= 1e-9:
        p = p[:-1]
    side = _unit(np.roll(p, -1, 0) - p)
    leave, arrive = side.copy(), np.roll(side, 1, 0)
    if not closed and len(p):
        leave[-1], arrive[0] = arrive[-1], leave[0]
    return Line(p, arrive, leave, closed)


def curved(cubics: np.ndarray, closed: bool, scale: float = 1.0) -> Line:
    """A run of cubics (k x 4 x 2), each cut into sides nowhere further from it than a tenth of a pixel of a 4K picture
    eight units high, drawn `scale` times its size."""
    cubics = np.asarray(cubics)
    if len(cubics):
        cubics = cubics[~(np.linalg.norm(np.diff(cubics, axis=1), axis=-1).max(1) <= 1e-9)]
    if not len(cubics):
        return Line(np.zeros((0, 2)), np.zeros((0, 2)), np.zeros((0, 2)), closed)
    bends = np.linalg.norm(np.diff(cubics, 2, axis=1), axis=-1).max(1) * 6
    sides = np.array([min(_MOST_SIDES, max(1, math.ceil(math.sqrt(bend * scale * PIXELS_PER_UNIT / (8 * OUTLINE_ERROR))))) for bend in bends.tolist()])
    # All the curves' points in one array, those where two of them meet twice.
    last = np.cumsum(sides + 1) - 1
    first = last - sides
    even = {n: np.linspace(0, 1, n + 1) for n in set(sides.tolist())}
    t = np.concatenate([even[n] for n in sides.tolist()])[:, None]
    of = np.repeat(np.arange(len(cubics)), sides + 1)
    c = [cubics[of, k] for k in range(4)]
    s = 1 - t
    p = s**3 * c[0] + 3 * s * s * t * c[1] + 3 * s * t * t * c[2] + t**3 * c[3]
    p[first], p[last] = cubics[:, 0], cubics[:, 3]
    d = 3 * (s * s * (c[1] - c[0]) + 2 * s * t * (c[2] - c[1]) + t * t * (c[3] - c[2]))
    flat = np.linalg.norm(d, axis=1) <= 1e-9 * np.linalg.norm(np.ptp(cubics, 1), axis=-1)[of]
    if flat.any():  # a handle of no length: the way to the next point of the curve
        chord = np.empty_like(p)
        chord[:-1] = p[1:] - p[:-1]
        chord[last] = chord[last - 1]
        d[flat] = chord[flat]
    d = _unit(d)
    ends, starts = np.ones(len(p), bool), np.ones(len(p), bool)
    ends[last[:-1]] = starts[first[1:]] = False
    arrive = d[starts]
    p, leave = p[ends], d[ends]
    if closed:
        gap = np.linalg.norm(p[0] - p[-1]) > 1e-6
        if gap:  # closed by a straight side, as a fill closes it
            across = _unit(p[0] - p[-1])
            arrive[0], leave[-1] = across, across
        else:
            arrive[0] = arrive[-1]
            p, arrive, leave = p[:-1], arrive[:-1], leave[:-1]
    keep = _needed(p, (arrive * leave).sum(1) < 1 - 1e-6, OUTLINE_ERROR / PIXELS_PER_UNIT / scale)
    return Line(p[keep], arrive[keep], leave[keep], closed)


def _needed(p: np.ndarray, corner: np.ndarray, error: float) -> np.ndarray:
    """The points without which the line would be more than `error` from where it goes (Douglas and Peucker), so that a
    graph drawn by hundreds of short curves becomes no more sides than it is bent."""
    keep = corner.copy()
    keep[[0, len(p) // 3, 2 * len(p) // 3, -1]] = True  # a closed line without corners has three of them
    if (compiled := builder.compiled("outline_needed")) is not None:
        compiled(np.ascontiguousarray(p, float), keep, error)
        return keep
    known = np.nonzero(keep)[0]
    todo = list(zip(known[:-1], known[1:]))
    while todo:
        a, b = todo.pop()
        if b - a < 2:
            continue
        d, q = p[b] - p[a], p[a + 1:b] - p[a]
        size = np.sqrt(d[0] * d[0] + d[1] * d[1])
        off = np.abs(d[0] * q[:, 1] - d[1] * q[:, 0]) / size if size > 0 else np.sqrt(q[:, 0] * q[:, 0] + q[:, 1] * q[:, 1])
        k = int(np.argmax(off))
        if off[k] > error:
            keep[a + 1 + k] = True
            todo += [(a, a + 1 + k), (a + 1 + k, b)]
    return keep


def area(p: np.ndarray) -> float:
    q = np.roll(p, -1, 0)
    return float((p[:, 0] * q[:, 1] - q[:, 0] * p[:, 1]).sum() / 2)


def around(lines: list) -> list[list[int]]:
    """For each closed line which of the others its first point lies in."""
    x, y = np.array([line.points[0] for line in lines]).reshape(-1, 2).T
    within = np.zeros((len(lines), len(lines)), bool)
    for j, line in enumerate(lines):
        p, q = line.points, np.roll(line.points, -1, 0)
        i, k = np.nonzero((p[:, 1] > y[:, None]) != (q[:, 1] > y[:, None]))
        a, b = p[k], q[k]
        passes = a[:, 0] + (y[i] - a[:, 1]) / (b[:, 1] - a[:, 1]) * (b[:, 0] - a[:, 0]) > x[i]
        within[:, j] = np.bincount(i[passes], minlength=len(lines)) % 2
    np.fill_diagonal(within, False)
    return [np.flatnonzero(row).tolist() for row in within]


def crossing(loops: list) -> bool:
    """Whether any two sides of closed loops cross."""
    a = np.vstack(loops)
    b = np.vstack([np.roll(p, -1, 0) for p in loops])
    size = float(np.ptp(a, 0).max())
    tol = 1e-12 * size * size
    if (compiled := builder.compiled("outline_crossing")) is not None:
        return compiled(np.ascontiguousarray(a, float), np.ascontiguousarray(b, float), tol)
    lo, hi = np.minimum(a, b), np.maximum(a, b)
    for first in range(0, len(a), 256):  # in blocks, so that a long outline takes no gigabyte
        i = slice(first, first + 256)
        near = ((lo[i, None] < hi[None]) & (hi[i, None] > lo[None])).all(-1)
        r, c = np.nonzero(near)
        r = r + first
        r, c = r[r < c], c[r < c]
        side = lambda p, q, s: (q[:, 0] - p[:, 0]) * (s[:, 1] - p[:, 1]) - (q[:, 1] - p[:, 1]) * (s[:, 0] - p[:, 0])  # noqa: E731
        s1, s2, s3, s4 = side(a[r], b[r], a[c]), side(a[r], b[r], b[c]), side(a[c], b[c], a[r]), side(a[c], b[c], b[r])
        if (((s1 > tol) & (s2 < -tol) | (s1 < -tol) & (s2 > tol)) & ((s3 > tol) & (s4 < -tol) | (s3 < -tol) & (s4 > tol))).any():
            return True
    return False


def apart(lines: list) -> list:
    """The lines without those drawn twice (a filled shape and its outline)."""
    out = []
    for line in lines:
        if not any(line.points.shape == o.points.shape and np.allclose(line.points, o.points, atol=1e-9) for o in out):
            out.append(line)
    return out


def edges(found: list) -> list:
    """Of the closed lines of filled shapes, `(line, its shape, whether that is filled even-odd)`, those where what is
    filled, by any of them, ends. No two lines cross."""
    about = around([line for line, *_ in found])
    way = [1 if area(line.points) > 0 else -1 for line, *_ in found]

    def filled(shape, lines):
        mine = [j for j in lines if found[j][1] == shape]
        return bool(mine) and (len(mine) % 2 == 1 if found[mine[0]][2] else sum(way[j] for j in mine) != 0)

    out = []
    for i, (line, shape, _) in enumerate(found):
        others = {found[j][1] for j in about[i]} - {shape}
        if filled(shape, about[i]) != filled(shape, [*about[i], i]) and not any(filled(k, about[i]) for k in others):
            out.append(line)
    return out


def nested(lines: list) -> list[list[Line]]:
    """The filled pieces of closed lines: `[outside, hole, hole, ...]` each, material on the left of every line. What lies
    in a hole is a piece of its own."""
    deep = around(lines)
    pieces = {i: [line if area(line.points) > 0 else line.reversed()] for i, line in enumerate(lines) if len(deep[i]) % 2 == 0}
    for i, line in enumerate(lines):
        if len(deep[i]) % 2:
            outer = max((j for j in deep[i] if j in pieces), key=lambda j: len(deep[j]))
            pieces[outer].append(line if area(line.points) < 0 else line.reversed())
    return list(pieces.values())


def inwards(line: Line) -> tuple[np.ndarray, np.ndarray]:
    """Where the points of a closed line go as it is drawn in towards its left, each along the line that halves its corner: how
    far for a width of 1, as a way to be divided by a number."""
    p = line.points
    side = _unit(np.roll(p, -1, 0) - p)
    before = np.roll(side, 1, 0)
    left = lambda v: np.stack([-v[:, 1], v[:, 0]], 1)  # noqa: E731
    share = 1 + (side * before).sum(1, keepdims=True)
    return left(side) + left(before), np.maximum(share, 1e-3)


def inset(line: Line, by: float, ways: tuple | None = None) -> np.ndarray:
    """The points of a closed line drawn in towards its left by `by`; `ways`: its `inwards`, where that is known."""
    way, share = ways or inwards(line)
    return line.points + by * way / share


def fits(pieces: list, by: float) -> bool:
    """Whether every piece drawn in by `by` keeps all of its sides, none turned round and none across another."""
    drawn = []
    for piece in pieces:
        for line in piece:
            q = inset(line, by)
            along = (np.roll(q, -1, 0) - q) * (np.roll(line.points, -1, 0) - line.points)
            if (along.sum(1) <= 0).any():
                return False
            drawn.append(q)
    return not crossing(drawn)


def triangles(loops: list) -> np.ndarray:
    """The triangles (m x 3 numbers of `np.vstack(loops)`) that fill the outside `loops[0]` but for the holes after it,
    by cutting ears; the holes are first joined to the outside by a cut each."""
    p = np.vstack(loops)
    first = np.cumsum([0] + [len(q) for q in loops])
    ring = list(range(len(loops[0])))
    for k in sorted(range(1, len(loops)), key=lambda k: -loops[k][:, 0].max()):
        hole = list(range(first[k], first[k + 1]))
        at = int(np.argmax(loops[k][:, 0]))
        hole = hole[at:] + hole[:at]
        to = _seen_from(p, ring, p[hole[0]])
        ring = ring[:to + 1] + hole + [hole[0]] + ring[to:]
    return np.array(_ears(p, ring), dtype=np.int64).reshape(-1, 3)


def _cross(o, a, b):
    return (a[..., 0] - o[..., 0]) * (b[..., 1] - o[..., 1]) - (a[..., 1] - o[..., 1]) * (b[..., 0] - o[..., 0])


def _seen_from(p, ring: list, m) -> int:
    """Where in `ring` a corner stands that a straight cut to the right of `m` reaches. A corner that cuts have reached
    before stands there more than once: the one whose material `m` looks into."""
    a = p[ring]
    k = _nearest(a, m)
    same = np.nonzero((a == a[k]).all(1))[0]
    if len(same) > 1:
        before, after = a[(same - 1) % len(a)], a[(same + 1) % len(a)]
        c = a[same]
        in_first, in_second = _cross(before, c, m[None]) > 0, _cross(c, after, m[None]) > 0
        bulges = _cross(before, c, after) > 0
        sees = np.where(bulges, in_first & in_second, in_first | in_second)
        if sees.any():
            return int(same[np.argmax(sees)])
    return k


def _nearest(a, m) -> int:
    """Eberly's way: the side that a line to the right of `m` meets first, and of the corners that stand before its end
    the one nearest that line."""
    b = np.roll(a, -1, 0)
    rows = (a[:, 1] <= m[1]) & (b[:, 1] >= m[1]) & (a[:, 1] != b[:, 1])  # sides that rise: material lies to their left
    x = np.full(len(a), np.inf)
    x[rows] = a[rows, 0] + (m[1] - a[rows, 1]) / (b[rows, 1] - a[rows, 1]) * (b[rows, 0] - a[rows, 0])
    x[x < m[0] - 1e-12] = np.inf
    i = int(np.argmin(x))
    if not np.isfinite(x[i]):
        return int(np.argmin(((a - m) ** 2).sum(1)))
    hit = np.array((x[i], m[1]))
    j = (i + 1) % len(a)
    best = i if a[i, 0] > b[i, 0] else j
    if np.allclose(hit, a[i]):
        return i
    if np.allclose(hit, b[i]):
        best = j
        return best
    # A corner that turns inwards within the triangle m, hit, best stands before `best`: the one nearest the cut's line.
    c = a[best]
    t = (m, hit, c) if _cross(m, hit, c) > 0 else (m, c, hit)
    within = np.ones(len(a), bool)
    for u, v in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
        within &= _cross(u, v, a) >= 0
    within &= _cross(np.roll(a, 1, 0), a, b) < 0
    within &= ~(a == c).all(1)
    k = np.nonzero(within)[0]
    if not len(k):
        return best
    d = a[k] - m
    angle = np.abs(d[:, 1]) / np.maximum(np.hypot(d[:, 0], d[:, 1]), 1e-300)
    return int(k[np.lexsort((np.hypot(d[:, 0], d[:, 1]), angle))[0]])


def _ears(p, ring: list):
    n = len(ring)
    ids = np.array(ring)
    q = p[ids]
    size = float(np.ptp(q, 0).max())
    tol = 1e-13 * size * size
    if (compiled := builder.compiled("outline_ears")) is not None:
        return ids[np.frombuffer(compiled(np.ascontiguousarray(q, float), tol), np.int64)]
    after, before = np.roll(np.arange(n), -1), np.roll(np.arange(n), 1)
    alive = np.ones(n, bool)
    turn = _cross(q[before], q, q[after])
    out, i, since, left = [], 0, 0, n
    while left > 3:
        a, c = before[i], after[i]
        ear = turn[i] > tol
        if ear:  # no corner that turns inwards stands in it
            u, v, w = q[a], q[i], q[c]
            r = np.nonzero(alive & (turn <= tol))[0]
            s = q[r]
            lo, hi = np.minimum(np.minimum(u, v), w), np.maximum(np.maximum(u, v), w)
            near = ((s >= lo) & (s <= hi)).all(1)
            s = s[near]
            if len(s):
                on = (s == u).all(1) | (s == v).all(1) | (s == w).all(1)
                ear = not ((_cross(u, v, s) >= 0) & (_cross(v, w, s) >= 0) & (_cross(w, u, s) >= 0) & ~on).any()
        if ear or abs(turn[i]) <= tol and since > left or since > 2 * left:  # or a point on a straight side, or all but one
            if abs(turn[i]) > tol:
                out.append((ids[a], ids[i], ids[c]))
            after[a], before[c], alive[i] = c, a, False
            for k in (a, c):
                turn[k] = _cross(q[before[k]], q[k], q[after[k]])
            left -= 1
            since = 0
            i = after[c] if ear else c
        else:
            since += 1
            i = c
    if left == 3:
        out.append((ids[before[i]], ids[i], ids[after[i]]))
    return out


def covers(loops: list, found: np.ndarray) -> bool:
    """Whether the triangles are the loops' fill: as large, and none turned round."""
    p = np.vstack(loops)
    each = _cross(p[found[:, 0]], p[found[:, 1]], p[found[:, 2]]) / 2
    whole = sum(area(q) for q in loops)
    return bool((each >= -1e-12 * abs(whole)).all() and abs(each.sum() - whole) <= 1e-9 * abs(whole))


class Arc(NamedTuple):
    """A stretch of a line without corners as a pair of polynomials in `t` from -1 to 1, lowest power first, and how many
    straight sides draw it."""

    x: tuple
    y: tuple
    sides: int


def arcs(line: Line, a: int, b: int) -> list[Arc]:
    """The line from its point `a` to its point `b` (counted on past the end of a closed one), which has no corner
    between, as few polynomials within a tenth of a pixel of it."""
    k = np.arange(a, b + 1) % len(line.points)
    p, out, back = line.points[k], line.leave[k], line.arrive[k]
    s = np.r_[0, np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]
    return _fitted(p, out, back, s, OUTLINE_ERROR / PIXELS_PER_UNIT)


def _fitted(p, out, back, s, error) -> list[Arc]:
    f = np.linspace(0, 1, 9)[:, None]
    rows = []
    for i in range(len(p) - 1):  # the curve through the points along their directions
        h = s[i + 1] - s[i]
        rows.append((1 + 2 * f) * (1 - f) ** 2 * p[i] + f * (1 - f) ** 2 * h * out[i] + f * f * (3 - 2 * f) * p[i + 1]
                    + f * f * (f - 1) * h * back[i + 1])
    dense = np.vstack([r[:-1] for r in rows] + [p[-1:]])
    at = np.r_[np.concatenate([s[i] + f[:-1, 0] * (s[i + 1] - s[i]) for i in range(len(p) - 1)]), s[-1]]
    t = 2 * (at - s[0]) / (s[-1] - s[0]) - 1
    for degree in (1, 2, 3, 5, 8, 11):
        if degree >= len(t):
            break
        c = np.polynomial.polynomial.polyfit(t, dense, degree)
        for end, sign in ((dense[0], -1), (dense[-1], 1)):  # its ends exactly where its neighbours begin
            miss = end - np.polynomial.polynomial.polyval(float(sign), c).T
            c[0] += miss / 2
            c[1] += sign * miss / 2
        if np.linalg.norm(np.polynomial.polynomial.polyval(t, c).T - dense, axis=1).max() <= error:
            bend = np.polynomial.polynomial.polyval(np.linspace(-1, 1, 33), np.polynomial.polynomial.polyder(c, 2))
            most = float(np.linalg.norm(bend, axis=0).max())
            return [Arc(tuple(map(float, c[:, 0])), tuple(map(float, c[:, 1])),
                        min(_MOST_SIDES, max(1, math.ceil(math.sqrt(most / (2 * error))))))]
    if len(p) < 3:
        middle = len(dense) // 2
        way = _unit(dense[middle + 1:middle + 2] - dense[middle - 1:middle])[0]
        p, out, back = np.stack([p[0], dense[middle], p[1]]), np.stack([out[0], way, out[1]]), np.stack([back[0], way, back[1]])
        s = np.array([s[0], at[middle], s[1]])
    m = len(p) // 2
    return _fitted(p[:m + 1], out[:m + 1], back[:m + 1], s[:m + 1], error) + _fitted(p[m:], out[m:], back[m:], s[m:], error)
