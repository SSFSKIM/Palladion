"""Where the things of a `Flow` are when the scene begins, in the measure of their ways (`course.py`): evenly, at random with
no two on one another, spread over a width, or as the author says. All of it is numbers, worked out once."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from .ways import _refuse

_MOST = 1 << 22  # things (the engine's `kMostCopies`)
_CLEAR = 1.02  # things at random keep this much of their size apart, from middle to middle


@dataclass(eq=False)
class Placed:
    """For each thing its way, how far from the start it is, and where across a width (0 the middle, 1 its left edge; in
    space two numbers); for each way the measure in which it comes round again, how much later than the first way's start its
    own is, and whether another's end or start is joined to its ends."""

    way: np.ndarray
    begins: np.ndarray
    across: np.ndarray | None
    period: np.ndarray
    phase: np.ndarray
    joined: np.ndarray  # ways by 2
    group: np.ndarray  # of ways that go on from one another


def joints(tracks: list) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Which ways go on from another: a way that begins on another is in step with it. Gives each one's group, how much later
    than that group's first start it begins, and whether its start, and its end, go on from or into another."""
    n = len(tracks)
    group, phase, joined = np.arange(n), np.zeros(n), np.zeros((n, 2), bool)
    if n == 1:
        return group, phase, joined
    first, last = (np.array([t.there[k] for t in tracks]) for k in (0, -1))
    near = 1e-3 * max(1.0, float(np.ptp(np.vstack((first, last)), 0).max()))
    lows, highs = (np.array([f(t.there, 0) for t in tracks]) for f in (np.min, np.max))
    onto: dict[int, tuple] = {}
    for k in range(n):
        if tracks[k].way.closed:
            continue
        for j in np.flatnonzero(((first[k] >= lows - near) & (first[k] <= highs + near)).all(1)):
            if j == k or k in onto:
                continue
            d = np.linalg.norm(tracks[j].there - first[k], axis=1)
            i = int(np.argmin(d))
            step = tracks[j].long / tracks[j].samples
            if d[i] > near + step / 2 or i == 0:  # two that begin at one place begin together, neither on the other
                continue
            onto[k] = int(j), i / tracks[j].samples * tracks[j].length, i >= tracks[j].samples - 1
    for k in range(n):
        at, late, seen = k, 0.0, {k}
        while at in onto and onto[at][0] not in seen:
            j, far, end = onto[at]
            late += far
            at = j
            seen.add(j)
        if at in onto:  # they go round one another: each by itself
            continue
        group[k], phase[k] = at, late
        if k in onto:
            joined[k, 0] = True
            joined[onto[k][0], 1] |= onto[k][2]
    same = {}
    for k in range(n):  # and those that begin where another does
        for j in same.get(tuple(np.round(first[k] / near)), ()):
            if group[k] == k and k not in onto:
                group[group == k] = group[j]
        same.setdefault(tuple(np.round(first[k] / near)), []).append(k)
    return group, phase, joined


def arrange(tracks: list, *, count, gap, at, evenly: bool, seed: int, size: float, size_across: float, width: bool, solid: bool, back: bool, margin: float) -> Placed:
    """`size`, `size_across`: of one thing, along the line and across it; `back`: they go from the end to the start;
    `margin`: scene units of an open line in which none is seen, between where one leaves and where it comes in again."""
    group, phase, joined = joints(tracks)
    long, length = np.array([t.long for t in tracks]), np.array([t.length for t in tracks])
    closed = np.array([t.way.closed for t in tracks])
    per = length / long  # of the measure in a scene unit, on the whole
    whole = np.where(closed, length, length + margin * per)
    if back:  # what comes in at the end: a way's end lies that much later than its group's last
        phase = -(phase + length)
        phase = phase - np.array([phase[group == g].min() for g in group])
        joined = joined[:, ::-1]
    if at is not None:
        return _as_said(at, tracks, group, phase, joined, whole, back)
    rng = np.random.default_rng(seed)
    if width:
        return _scattered(tracks, group, phase, joined, whole, count, gap, size, size_across, solid, rng)
    if count is None:
        g = (2 * size if gap is None else gap) * float(length.sum() / long.sum())
        if not g > 0:
            _refuse(f"gap={gap}: how far one is from the next, in scene units above 0.")
        each = np.where(closed, np.maximum(1, np.round(length / g)), np.maximum(1, np.ceil(whole / g - 1e-9))).astype(int)
        apart = np.where(closed, length / each, g)
    elif len(np.unique(group)) < len(tracks):  # some go on from others: one distance for all, that they stay in step
        g = float(whole.sum()) / count
        each, apart = np.maximum(1, np.ceil(whole / g - 1e-9)).astype(int), np.full(len(tracks), g)
    else:
        each = _shared(count, whole)
        apart = whole / np.maximum(each, 1)
    if each.sum() > _MOST:
        _refuse(f"{each.sum()} things, and at most {_MOST} are drawn.")
    period = each * apart
    if evenly:
        begins = [np.mod(np.arange(m) * a - f, max(p, 1e-300)) for m, a, f, p in zip(each, apart, phase, period, strict=True)]
        begins = [np.sort(b) for b in begins]
    else:
        begins, period = _at_random(tracks, group, phase, period, each, size, per, rng)
        each = np.array([len(b) for b in begins])
    return Placed(np.repeat(np.arange(len(tracks)), each), np.concatenate(begins), None, period, phase, joined, group)


def _shared(count: int, by: np.ndarray) -> np.ndarray:
    """`count` whole things, in the shares of `by`."""
    want = count * by / by.sum()
    each = np.floor(want).astype(int)
    each[np.argsort(each - want, kind="stable")[:count - each.sum()]] += 1
    return each


def _as_said(at, tracks, group, phase, joined, whole, back) -> Placed:
    at = np.asarray(at, dtype=float).reshape(-1)
    if not len(at) or not np.isfinite(at).all():
        _refuse("at= says how far from the start of the line each is when the scene begins, in scene units: numbers, one at least.")
    way, begins, period = [], [], np.empty(len(tracks))
    for k, t in enumerate(tracks):
        if (bad := at[(at < 0) | (at > t.long * (1 + 1e-9))]).size and k == 0:
            _refuse(f"at={bad[0]:g}: {t.way.said} is {t.long:.4g} long.", "Distances from its start, in scene units.")
        d, fine, *_ = t.fine
        far = np.interp(at, fine, d)
        period[k] = whole[k]
        far = np.mod((t.length - far if back else far) - (phase[k] if k else 0), period[k])
        way.append(np.full(len(at), k)), begins.append(far)
    return Placed(np.concatenate(way), np.concatenate(begins), None, period, phase, joined, group)


def _at_random(tracks, group, phase, period, each, size, per, rng) -> tuple[list, np.ndarray]:
    """At random along each way, no nearer to one another than their size wherever they come. Ways that go on from one
    another have the same things in the same order, so that what leaves one enters the next."""
    begins, period = [None] * len(tracks), period.copy()
    for g in np.unique(group):
        ks = np.flatnonzero(group == g)
        round_ = float(period[ks[0]] if len(ks) == 1 else max(period[ks].max(), float(np.max(np.abs(phase[ks]) + period[ks]))))
        n = int(round(round_ * each[ks].sum() / period[ks].sum()))
        least = _CLEAR * size * max(1 / tracks[k].slowest for k in ks)
        if n * least > round_:
            _refuse(f"{n} things {size:.3g} long at random along {tracks[ks[0]].way.said}, {tracks[ks[0]].long:.4g} long: they would "
                    f"lie on one another; at most {int(round_ // least)} have room.", "Fewer, smaller, or evenly spaced ones, which may overlap.")
        s = np.sort(rng.uniform(0, round_ - n * least, n)) + least * np.arange(n) + rng.uniform(0, least)
        for k in ks:
            begins[k] = np.sort(np.mod(s - phase[k], round_))
            period[k] = round_
    return begins, period


def _scattered(tracks, group, phase, joined, whole, count, gap, size, size_across, solid, rng) -> Placed:
    """Over the width of each way, no two on one another wherever they come: each keeps its share of the width."""
    room, looks = [], []
    for t in tracks:
        d, fine, slow, half = t.fine
        k = np.unique(np.linspace(0, len(d) - 1, 33).astype(int))
        half = half[k]
        if not (half > 0).all():
            _refuse(f"width= of {t.way.said} is not above 0 everywhere.")
        q = np.maximum(half - size_across / 2, 1e-6)  # the middle of a thing stays its half size from the wall
        looks.append((1 / slow[k], q, half))
        area = math.pi * q * q if solid else 2 * q
        room.append(float(np.trapezoid(area, fine[k])) * float(whole[len(room)] / t.length))
    room = np.array(room)
    one = math.pi / 6 * size * size_across**2 if solid else math.pi / 4 * size * size_across
    if count is None:
        each = np.maximum(1, room / (gap ** (3 if solid else 2)) if gap else .3 * room / max(one, 1e-12)).astype(int)
    else:
        each = _shared(count, room)
    if each.sum() > _MOST:
        _refuse(f"{each.sum()} things, and at most {_MOST} are drawn.")
    way, begins, across = [], [], []
    for k, (t, n) in enumerate(zip(tracks, each, strict=True)):
        at, q = _apart(int(n), float(whole[k]), looks[k], size, size_across, solid, rng)
        if len(at) < n:
            _refuse(f"{n} things {size:.3g} by {size_across:.3g} over the width of {t.way.said}: they would lie on one another; "
                    f"about {len(at)} have room.", "Fewer or smaller ones, or a wider way.")
        way.append(np.full(n, k)), begins.append(at)
        across.append(q)
    return Placed(np.concatenate(way), np.concatenate(begins), np.vstack(across), whole.copy(), phase, joined, group)


def _apart(n: int, period: float, looks, size: float, size_across: float, solid: bool, rng) -> tuple[np.ndarray, np.ndarray]:
    """`n` places at random, (how far, where across), so that no two come nearer than their size anywhere on the way: of many
    tried, each with a rank by lot, one stays unless a better one is too near."""
    fast, half, wall = looks
    near = float((1 / fast).max()) * size * _CLEAR  # of the measure: those further apart never meet
    at, q = np.zeros(0), np.zeros((0, 2 if solid else 1))
    inner = float((half / wall).min())
    for _ in range(12):
        m = max(64, 3 * (n - len(at)))
        a = np.concatenate((at, rng.uniform(0, period, m)))
        if solid:
            r, w = np.sqrt(rng.uniform(0, 1, m)), rng.uniform(0, 2 * math.pi, m)
            new = np.column_stack((r * np.cos(w), r * np.sin(w)))
        else:
            new = rng.uniform(-1, 1, (m, 1))
        b = np.vstack((q, new * inner))
        rank = np.concatenate((np.full(len(at), 2.0), rng.uniform(0, 1, m)))
        keep = _keeps(a, b, rank, period, near, fast, wall, size, size_across)
        at, q = a[keep], b[keep]
        if len(at) >= n:
            break
    pick = rng.permutation(len(at))[:n]
    pick = pick[np.argsort(at[pick], kind="stable")]
    return at[pick], q[pick]


def _keeps(a, b, rank, period, near, fast, wall, size, size_across) -> np.ndarray:
    order = np.argsort(a, kind="stable")
    a, b, rank = a[order], b[order], rank[order]
    n = len(a)
    ones, others = [], []
    for step in range(1, n):  # with the next one, the one after it, and so on, round the end
        j = np.arange(n) + step
        far = a[j % n] - a + np.where(j >= n, period, 0.0)
        i = np.flatnonzero(far < near)
        if not len(i):
            break
        k = (i + step) % n
        x, y = far[i, None] * fast / size, np.linalg.norm(b[i] - b[k], axis=1)[:, None] * wall / size_across
        hit = ((x * x + y * y) < _CLEAR**2).any(1)
        ones.append(i[hit]), others.append(k[hit])
    keep = np.ones(n, bool)
    if ones:
        i, k = np.concatenate(ones), np.concatenate(others)
        alive, kept = np.ones(n, bool), np.zeros(n, bool)
        while len(i):
            best = np.full(n, -1.0)
            np.maximum.at(best, i, rank[k]), np.maximum.at(best, k, rank[i])
            now = alive & (rank > best)
            kept |= now
            gone = np.zeros(n, bool)
            gone[i[now[k]]] = gone[k[now[i]]] = True
            alive &= ~now & ~gone
            left = alive[i] & alive[k]
            i, k = i[left], k[left]
            if not len(i):
                kept |= alive
        keep = kept
    out = np.zeros(n, bool)
    out[order] = keep
    return out


__all__ = ["Placed", "arrange"]
