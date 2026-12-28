"""A flat shape carried along a way (`P.Extrusion(shape, along=way)`): mouldings, rails, frames, gutters, roads, ribbons, horns. Its sections do not
twist of themselves, corners of the way are mitred, and it says u and v in metres."""

from __future__ import annotations

import math

import numpy as np

from . import outlines, shapes, tubes
from .shapes import Shape, join
from .tubes import _unit

CREASE = math.radians(30)  # a way that turns by more has a corner there, as `tubes` takes it
_TURN = math.radians(5)  # that the section turns or the way bends from one ring to the next, at most
_FINE = 96  # pieces of a way along which the size or the turn changes, at least


class Folds(ValueError):
    """The way bends more sharply than the shape is wide."""


def _stations(line: np.ndarray, closed: bool, vary: bool, most: float, crease: float) -> tuple:
    """The rings: where each stands, the ways in which the line comes to it and leaves it, and how far along it is. `line` ends where it began if
    it is closed."""
    step = np.diff(line, axis=0)
    size = np.linalg.norm(step, axis=1)
    way = step / size[:, None]
    before, short = np.roll(way, 1, 0), np.roll(size, 1)
    bends = (before * way).sum(1) >= math.cos(crease)
    if not closed:
        bends[0] = False
    along = _unit(before * size[:, None] + way * short[:, None])  # of the circle through a point and the two beside it
    leave, arrive = way.copy(), way.copy()
    leave[bends] = along[bends]
    arrive[np.roll(bends, -1)] = np.roll(along, -1, 0)[np.roll(bends, -1)]
    if not closed and len(way) > 1:  # an end goes on as the piece beside it bends
        if bends[1]:
            leave[0] = _unit(2 * (along[1] @ way[0]) * way[0] - along[1])
        if bends[-1]:
            arrive[-1] = _unit(2 * (along[-1] @ way[-1]) * way[-1] - along[-1])
    turn = np.arccos(np.clip((leave * arrive).sum(1), -1, 1))
    n = np.ceil(np.maximum(turn / _TURN, size / most if vary else 0)).clip(1).astype(int)
    first = np.concatenate([[0], np.cumsum(n)])
    k = np.repeat(np.arange(len(n)), n)
    t = ((np.arange(first[-1]) - first[k]) / n[k])[:, None]
    a, b = size[k, None] * leave[k], size[k, None] * arrive[k]
    at = line[k] + t * a + t**2 * (3 * step[k] - 2 * a - b) + t**3 * (a + b - 2 * step[k])
    goes = _unit(a + t * 2 * (3 * step[k] - 2 * a - b) + 3 * t**2 * (a + b - 2 * step[k]))
    comes = goes.copy()
    comes[first[:-1]] = np.roll(arrive, 1, 0)
    at, goes, comes = np.vstack([at, line[-1:]]), np.vstack([goes, leave[:1] if closed else arrive[-1:]]), np.vstack([comes, arrive[-1:]])
    if closed:
        comes[0] = comes[-1]
    else:
        comes[0] = goes[0]
    return at, comes, goes, np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(at, axis=0), axis=1))])


def _ups(at, comes, goes, gone, closed: bool, up, keep: bool) -> tuple[np.ndarray, np.ndarray]:
    """Which way is up in each ring, as the line comes to it and as it leaves it."""
    n = len(at)
    if keep:
        out = []
        for d in (comes, goes):
            u = up - (d @ up)[:, None] * d
            if (np.linalg.norm(u, axis=1) < .02 * np.linalg.norm(up)).any():
                raise ValueError("the way runs along `up` at a place, where nothing says how the shape stands: give another up=, or none")
            out.append(_unit(u))
        return out[0], out[1]
    # Carried along without turning (`tubes.frames`), each ring once as the line comes and once as it goes.
    across = tubes.frames(np.repeat(at, 2, 0), np.stack([comes, goes], 1).reshape(-1, 3))
    d0 = comes[0]
    u = up - (d0 @ up) * d0
    if np.linalg.norm(u) < 1e-3:
        other = np.array([0.0, 1.0, 0.0]) if abs(d0[1]) < .9 else np.array([1.0, 0.0, 0.0])
        u = other - (d0 @ other) * d0
    u = _unit(u)
    turn = math.atan2(float(np.cross(across[0], u) @ d0), float(across[0] @ u))
    ways = np.stack([comes, goes], 1).reshape(-1, 3)
    by = np.full(2 * n, turn)
    if closed:  # what it has turned by on its way round, given back along it
        rest = math.atan2(float(np.cross(across[-2], across[0]) @ d0), float(across[0] @ across[-2]))
        by = by + rest * np.repeat(gone, 2) / gone[-1]
    by = by[:, None]
    out = np.cos(by) * across + np.sin(by) * np.cross(ways, across)
    return out[0::2], out[1::2]


def _over(value, share: np.ndarray, what: str) -> np.ndarray:
    """A number, a list of them at even shares of the way, or a function of the share, along it."""
    if callable(value):
        v = np.array([float(value(float(s))) for s in share])
    else:
        v = np.asarray(value, float)
        if v.ndim == 0:
            v = np.full(len(share), float(v))
        elif v.ndim == 1 and len(v) > 1:
            v = _through(v, share)
        else:
            raise ValueError(f"{what}: a number, two or more of them along the way, or a function of how far along it is, from 0 to 1")
    if not np.isfinite(v).all():
        raise ValueError(f"{what}: finite numbers")
    return v


def _through(v: np.ndarray, share: np.ndarray) -> np.ndarray:
    """Smoothly through numbers at even shares, never beyond two neighbours (Fritsch and Carlson 1980)."""
    d = np.diff(v)
    m = np.concatenate([d[:1], (d[1:] + d[:-1]) / 2, d[-1:]])
    m[1:-1][d[1:] * d[:-1] <= 0] = 0
    low = np.minimum(np.abs(np.r_[d, d[-1]]), np.abs(np.r_[d[0], d]))
    m = np.sign(m) * np.minimum(np.abs(m), 3 * low)
    x = np.clip(share, 0, 1) * len(d)
    i = np.minimum(x.astype(int), len(d) - 1)
    t = x - i
    return v[i] + t * m[i] + t * t * (3 * d[i] - 2 * m[i] - m[i + 1]) + t**3 * (m[i] + m[i + 1] - 2 * d[i])


def _divided(line: outlines.Line) -> outlines.Line:
    p, ends = line.points, np.roll(line.points, -1, 0)
    long = np.linalg.norm(ends - p, axis=1)
    n = np.ceil(long / (np.linalg.norm(np.ptp(p, 0)) / 12)).clip(1).astype(int)
    k = np.repeat(np.arange(len(p)), n)
    t = ((np.arange(n.sum()) - (np.cumsum(n) - n)[k]) / n[k])[:, None]
    way, first = _unit(ends - p), t[:, 0] == 0
    return outlines.Line(p[k] + t * (ends - p)[k], np.where(first[:, None], line.arrive[k], way[k]), np.where(first[:, None], line.leave[k], way[k]), line.closed)


def smoothly(points: np.ndarray, closed: bool, crease: float) -> np.ndarray:
    """A way through points that has corners where it turns by more than `crease`, and none elsewhere."""
    from .forms import through

    p = np.vstack([points, points[:1]]) if closed else points
    way = _unit(np.diff(p, axis=0))
    corner = [i for i in range(1, len(way)) if way[i - 1] @ way[i] < math.cos(crease) - 1e-9]
    if closed and not way[-1] @ way[0] < math.cos(crease) - 1e-9:  # it begins and ends in a bend
        if not corner:
            wide = min(len(points), 3)
            around = through(np.vstack([points[-wide:], points, points[:wide + 1]]), 16)
            return around[16 * wide:16 * (wide + len(points)) + 1]
        i = corner[0]
        return smoothly(np.vstack([points[i:], points[:i]]), True, crease)
    ends = [0, *corner, len(p) - 1]
    return np.vstack([*(through(p[a:b + 1], 16)[:-1] for a, b in zip(ends[:-1], ends[1:])), p[-1:]])


def swept(pieces: list, line: np.ndarray, closed: bool, *, size=1.0, turn=0.0, up=None, crease: float = CREASE) -> Shape:
    """`outlines.nested` pieces carried along the straight pieces of `line`: the origin of their plane runs on it, their x lies to the right of one who
    goes along it and their y up."""
    line = np.vstack([line, line[:1]]) if closed else np.asarray(line, float)
    vary = [callable(v) or np.ndim(v) > 0 for v in (size, turn)]
    whole = np.linalg.norm(np.diff(line, axis=0), axis=1).sum()
    turns = 0.0
    if vary[1]:
        turns = np.abs(np.diff(_over(turn, np.linspace(0, 1, 257), "turn"))).sum()
    at, comes, goes, gone = _stations(line, closed, any(vary), whole / max(_FINE, math.ceil(turns / _TURN)), crease)
    if (back := (comes * goes).sum(1) < math.cos(math.radians(165))).any():  # no mitre joins two pieces that lie on one another
        raise Folds(at[np.nonzero(back)[0][0]])
    corner = (comes * goes).sum(1) < math.cos(crease) - 1e-9
    if not closed:
        corner[[0, -1]] = False
    share = gone / gone[-1]
    if any(vary) and corner.any():
        # At a corner what changes along the way holds still as far as the shape reaches: the mitre is flat, and both sides end on it alike.
        i = np.nonzero(corner)[0]
        half = np.arccos(np.clip((comes[i] * goes[i]).sum(1), -1, 1)) / 2
        wide = max(float(np.linalg.norm(one.points, axis=1).max()) for piece in pieces for one in piece) * float(np.max(_over(size, np.linspace(0, 1, 257), "size")))
        room = np.diff(np.concatenate([[0], gone[i], gone[-1:]]))
        reach = np.minimum(1.05 * wide * np.tan(np.minimum(half, 1.5)), .45 * np.minimum(np.where(room[:-1] > 0, room[:-1], np.inf), np.where(room[1:] > 0, room[1:], np.inf)))
        knots, held = np.stack([gone[i] - reach, gone[i] + reach], 1).ravel(), np.repeat(gone[i], 2)
        inner = (knots > 0) & (knots < gone[-1])
        share = np.interp(gone, np.concatenate([[0], knots[inner], gone[-1:]]), np.concatenate([[0], held[inner], gone[-1:]])) / gone[-1]
    s, by = _over(size, share, "size"), _over(turn, share, "turn")
    if not (s >= 0).all() or not (s > 0).any():
        raise ValueError("size: numbers from 0, not all of them 0")
    if closed and (abs(s[-1] - s[0]) > 1e-6 * s.max() or abs(math.remainder(by[-1] - by[0], shapes.TAU)) > 1e-6):
        raise ValueError("a closed way ends as it begins: its size too, and its turn, up to whole turns")
    ups = _ups(at, comes, goes, gone, closed, np.array([0.0, 0.0, 1.0]) if up is None else np.asarray(up, float), up is not None)
    if up is not None and corner.any():
        # As a mitre joins them, what is up before a corner turns with the way into what is up after it.
        a, b, u = comes[corner], goes[corner], ups[0][corner]
        axis, c = np.cross(a, b), (a * b).sum(1)[:, None]
        met = c * u + np.cross(axis, u) + axis * (axis * u).sum(1)[:, None] / np.maximum(1 + c, 1e-9)
        if (off := np.linalg.norm(met - ups[1][corner], axis=1)).max() > .02:
            where = at[np.nonzero(corner)[0][off.argmax()]]
            raise ValueError(f"at ({', '.join(f'{v:.3g}' for v in where)}) the way turns and climbs in one corner, where two pieces that both keep `up` don't "
                             "meet: turn on the level and climb a little later, or leave up= out")
    slope = np.gradient(s, gone, edge_order=1) if vary[0] else np.zeros(len(s)), np.gradient(by, gone, edge_order=1) if vary[1] else np.zeros(len(s))

    # Each ring once, and twice where the way has a corner: as it comes, and as it goes.
    ring = np.repeat(np.arange(len(at)), np.where(corner, 2, 1))
    second = np.concatenate([[False], ring[1:] == ring[:-1]])
    way = np.where((second | ~corner[ring])[:, None], goes[ring], comes[ring])
    way = np.where(corner[ring][:, None], way, _unit(comes[ring] + goes[ring]))
    u = np.where((second | ~corner[ring])[:, None], ups[1][ring], ups[0][ring])
    u = _unit(u - (u * way).sum(1)[:, None] * way)
    right = np.cross(way, u)
    c, d = np.cos(by[ring])[:, None], np.sin(by[ring])[:, None]
    right, u = c * right + d * u, c * u - d * right
    cut = _unit(comes[ring] + goes[ring])  # across which a corner is mitred

    def placed(q):  # points of the shape (m x 2) in every ring
        off = s[ring][:, None, None] * (q[None, :, :1] * right[:, None] + q[None, :, 1:] * u[:, None])
        slide = np.einsum("rmk,rk->rm", off, cut) / np.einsum("rk,rk->r", way, cut)[:, None]
        p = at[ring][:, None] + off - np.where(corner[ring][:, None], slide, 0)[..., None] * way[:, None]
        # What a ring near a corner has beyond its mitre is held on that.
        held = np.zeros(p.shape[:2], int)
        reach = 1.5 * float(np.linalg.norm(q, axis=1).max()) * float(s.max())
        for i in np.nonzero(corner)[0]:
            plane, half = _unit(comes[i] + goes[i]), math.acos(float(np.clip(comes[i] @ goes[i], -1, 1))) / 2
            there = gone[i] - gone[ring]
            for side in (1.0, -1.0):
                d = there * side
                if closed:
                    d = np.where(d < -gone[-1] / 2, d + gone[-1], d)
                near = np.nonzero((d > 0) & (d < reach * math.tan(min(half, 1.5))) & ~corner[ring])[0]
                if len(near):
                    over = np.maximum(side * ((p[near] - at[i]) @ plane), 0) / np.maximum(way[near] @ plane, .1)[:, None]
                    p[near] -= side * over[..., None] * way[near][:, None]
                    held[near] += over > 1e-9 * whole
        p[1:][second[1:]] = p[:-1][second[1:]]  # both sides of a mitre are one ring
        if (held > 1).any() or not closed and held[[0, -1]].any():
            raise Folds(at[ring[np.nonzero((held > 1).any(1) | held.any(1) & ((ring == 0) | (ring == ring[-1])))[0][0]]])  # two corners, or one and an end, are nearer to each other than the shape is wide
        return p, held > 0

    k = len(ring)
    joins = np.nonzero(ring[1:] != ring[:-1])[0]
    middle = _unit(at[ring[joins + 1]] - at[ring[joins]])
    parts, uvs = [], []
    if vary[1]:  # a flat side that turns is no longer flat: in narrow strips its triangles lie on what it is
        pieces = [[_divided(one) for one in piece] for piece in pieces]
    for piece in pieces:
        flat = np.vstack([one.points for one in piece])
        found = shapes._fill([one.points for one in piece], "it")
        if not closed:
            for r, sign in ((0, -1.0), (k - 1, 1.0)):
                if s[ring[r]] > 0:
                    parts.append((placed(flat)[0][r], found[:, ::-1] if sign > 0 else found, np.tile(sign * way[r], (len(flat), 1))))
                    uvs.append(flat * s[ring[r]])
        for one in piece:
            smooth = one.smooth()
            arrive, leave = (np.stack([t[:, 1], -t[:, 0]], 1) for t in (one.arrive, one.leave))
            both = arrive + leave
            both /= np.linalg.norm(both, axis=1, keepdims=True).clip(1e-12)
            twice = np.where(smooth, 1, 2)
            of = np.repeat(np.arange(len(smooth)), twice)
            starts = np.cumsum(twice) - twice
            ends = starts + twice - 1
            normal = np.empty((len(of), 2))
            normal[starts] = np.where(smooth[:, None], both, arrive)
            normal[ends] = np.where(smooth[:, None], both, leave)
            # The seam stands twice, for u and v.
            of, normal, last = np.append(of, of[0]), np.vstack([normal, normal[:1]]), len(of)
            pairs = np.stack([ends, np.append(starts[1:], last)], 1)
            q = one.points[of]
            p, held = placed(q)
            # Where the way bends more sharply than the shape is wide its inner side would run back through itself: it stays where it is instead.
            for r, ahead in zip(joins, middle):
                back = np.where(held[r] | held[r + 1], 0, np.minimum((p[r + 1] - p[r]) @ ahead, 0))
                if back.min() < -1e-9 * whole:
                    fixed = corner[ring[r + 1]] or ring[r + 1] == ring[-1]  # a mitre and an end stay where they are
                    if fixed or -back.min() > .5 * np.ptp(q, 0).max() * s[ring[r]]:
                        raise Folds(at[ring[r]])
                    p[r + 1] -= back[:, None] * ahead
            # As it grows or turns along the way its skin leans.
            lean = slope[0][ring][:, None, None] * q[None] + (s * slope[1])[ring][:, None, None] * np.stack([-q[:, 1], q[:, 0]], 1)[None]
            n = normal[None, :, :1] * right[:, None] + normal[None, :, 1:] * u[:, None] - (lean * normal[None]).sum(2)[..., None] * way[:, None]
            m = len(of)
            i = joins[:, None] * m
            a, b = (i + pairs[:, 0]).ravel(), (i + pairs[:, 1]).ravel()
            t = np.stack([a, b + m, b, a, a + m, b + m], -1).reshape(-1, 3)
            p, n, t = p.reshape(-1, 3), _unit(n.reshape(-1, 3)), shapes._solid_triangles(p.reshape(-1, 3), t)
            face = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
            wrong = (face * n[t].sum(1)).sum(1) < 0
            if (area := np.linalg.norm(face, axis=1))[wrong].sum() > 1e-3 * area.sum():
                raise Folds(p[t[wrong][area[wrong].argmax(), 0]])
            parts.append((p, t, n))
            around = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))])
            uvs.append(np.stack([np.repeat(gone[ring], m), np.tile(around, k)], 1))
    return Shape(*join(*parts), np.vstack(uvs), (True, True))
