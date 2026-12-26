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
    net: Net
    which: np.ndarray | None = None  # of `at=`, which of the things said each is: one has a row on every way that it comes along
    spare: np.ndarray | None = None  # those that are never seen, where the things of ways in step don't come out at the count said


@dataclass(eq=False)
class Net:
    """Which ways go on from another: a way that begins on another is in step with it. Of each way its group, the first way of its own
    route, how much later than that one's start it begins, in the measure and in scene units, how far what leaves it still goes on
    others, and whether its start, and its end, go on from or into another."""

    group: np.ndarray
    root: np.ndarray
    phase: np.ndarray
    late: np.ndarray
    after: np.ndarray
    joined: np.ndarray  # ways by 2

    @classmethod
    def apart(cls, n: int) -> Net:
        """Ways of which each is by itself."""
        return cls(np.arange(n), np.arange(n), np.zeros(n), np.zeros(n), np.zeros(n), np.zeros((n, 2), bool))

    def turned(self, length: np.ndarray) -> Net:
        """The same for what goes the other way: it comes in at a way's end, that much later than at its group's last."""
        phase = -(self.phase + length)
        phase = phase - np.array([phase[self.group == g].min() for g in self.group])
        return Net(self.group, self.root, phase, self.late, self.phase, self.joined[:, ::-1])


def joints(tracks: list) -> Net:
    n = len(tracks)
    net = Net.apart(n)
    if n == 1:
        return net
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
            if d[i] > near + step / 2 or i == 0 and not tracks[j].way.closed:  # two that begin at one place begin together, neither on the other
                continue
            onto[k] = int(j), _beside(tracks[j].there, first[k], i), i >= tracks[j].samples - 1
    for k in range(n):
        at, seen, above = k, {k}, []
        while at in onto and onto[at][0] not in seen:
            above.append(onto[at][:2])
            at = onto[at][0]
            seen.add(at)
        if at in onto:  # they go round one another: each by itself
            continue
        net.group[k] = net.root[k] = at
        so_far = tracks[k].length
        for j, i in above:  # and how far those before it reach through this one
            net.phase[k] += i / tracks[j].samples * tracks[j].length
            net.late[k] += float(np.interp(i, np.arange(tracks[j].samples + 1), tracks[j].distance))
            so_far += i / tracks[j].samples * tracks[j].length
            net.after[j] = max(net.after[j], so_far - tracks[j].length)
        if k in onto:
            net.joined[k, 0] = True
            net.joined[onto[k][0], 1] |= onto[k][2]
    same = {}
    for k in (k for k in range(n) if not tracks[k].way.closed):  # and those that begin where another does
        for j in same.get(tuple(np.round(first[k] / near)), ()):
            if net.group[k] == k and k not in onto:
                net.group[net.group == k] = net.group[j]
        same.setdefault(tuple(np.round(first[k] / near)), []).append(k)
    return net


def _beside(points: np.ndarray, at: np.ndarray, i: int) -> float:
    """How many samples along a line the point `at` is, that is nearest to the sample `i` of them."""
    found = []
    for a in (i - 1, i):
        if 0 <= a < len(points) - 1:
            d = points[a + 1] - points[a]
            share = float(np.clip((at - points[a]) @ d / max(float(d @ d), 1e-300), 0, 1))
            found.append((float(np.linalg.norm(points[a] + share * d - at)), a + share))
    return min(found)[1]


def arrange(tracks: list, *, count, gap, at, evenly: bool, seed: int, size: float, size_across: float, width: bool, solid: bool, back: bool,
            margin: float, paced: bool) -> Placed:
    """`size`, `size_across`: of one thing, along the line and across it; `back`: they go from the end to the start; `margin`: scene
    units of an open line in which none is seen, between where one leaves and where it comes in again; `paced`: each has a speed of its
    own."""
    count = None if count is None else int(count)
    net = Net.apart(len(tracks)) if paced and at is None else joints(tracks)  # those of many speeds are in no step
    long, length = np.array([t.long for t in tracks]), np.array([t.length for t in tracks])
    closed = np.array([t.way.closed for t in tracks])
    per = length / long  # of the measure in a scene unit, on the whole
    whole = np.where(closed, length, length + margin * per)
    if back:
        net = net.turned(length)
    if at is not None:
        return _as_said(at, tracks, net, whole, closed, back)
    rng = np.random.default_rng(seed)
    if width:
        return _scattered(tracks, net, whole, count, gap, size, size_across, solid, rng)
    groups = [np.flatnonzero(net.group == g) for g in np.unique(net.group)]
    if count is None:
        g = (2 * size if gap is None else gap) * float(length.sum() / long.sum())
        if not g > 0:
            _refuse(f"gap={gap}: how far one is from the next, in scene units above 0.")
        many = [None] * len(groups)
    else:
        g, many = None, _shares(count, [whole[ks].sum() for ks in groups], [len(ks) if len(ks) > 1 else 0 for ks in groups], tracks, groups)
    way, begins, period, spare = [], [], np.ones(len(tracks)), []
    for ks, n in zip(groups, many, strict=True):
        if n == 0:
            continue
        rounds, s, left = _in_step(whole[ks], closed[ks], n, g) if evenly else _at_random(tracks, ks, whole, closed, n, g, size, rng)
        if (total := sum(r * len(s) for r in rounds[0]) + sum(way_.size for way_ in way)) > _MOST:
            _refuse(f"{total} things, and at most {_MOST} are drawn.")
        for k, r in zip(ks, rounds[0], strict=True):
            period[k] = r * rounds[1]
            b = np.mod((s + rounds[1] * np.arange(r)[:, None]).reshape(-1) - net.phase[k], max(period[k], 1e-300))
            way.append(np.full(len(b), k)), begins.append(np.sort(b)), spare.append(np.zeros(len(b), bool))
        if left:
            way.append(np.full(left, ks[-1])), begins.append(np.zeros(left)), spare.append(np.ones(left, bool))
    spare = np.concatenate(spare)
    return Placed(np.concatenate(way), np.concatenate(begins), None, period, net, spare=spare if spare.any() else None)


def _shared(count: int, by: np.ndarray) -> np.ndarray:
    """`count` whole things, in the shares of `by`."""
    by = np.asarray(by, float)
    want = count * by / by.sum()
    each = np.floor(want).astype(int)
    each[np.argsort(each - want, kind="stable")[:count - each.sum()]] += 1
    return each


def _shares(count: int, by: list, least: list, tracks, groups) -> list:
    """`count` things for groups of ways, in the shares of how long those are; ways in step have one each at `least`."""
    if count < sum(least):
        said = tracks[groups[int(np.argmax(least))][0]].way.said
        _refuse(f"count={count}: {max(least)} strokes go on from one another at {said}, and what flows needs one for each of them, "
                f"{sum(least)} in all.", "Say more of them, or where they are as the scene begins, `at=[0]`: that one goes all the way.")
    each = _shared(count, by)
    while (short := np.flatnonzero(each < least)).size:
        each[short[0]] += 1
        each[np.argmax(each - least)] -= 1
    return each.tolist()


def _in_step(whole: np.ndarray, closed: np.ndarray, count, gap) -> tuple:
    """Evenly over ways that go on from one another, `count` in all or with `gap` between: ((how many rounds of one distance each
    way has, that distance), the one thing in it, 0)."""
    def each(g) -> np.ndarray:
        return np.where(closed, np.round(whole / g), np.maximum(1, np.ceil(whole / g - 1e-9))).astype(int)

    ring = float(whole[closed][0]) if closed.any() else None  # a closed way comes round by whole steps
    if count is None:
        g = gap if ring is None else ring / max(1, round(ring / gap))
        return (each(g), g), np.zeros(1), 0
    if len(whole) == 1:
        return (np.array([count]), float(whole[0]) / count), np.zeros(1), 0
    steps = np.unique((np.array([ring]) if ring is not None else whole)[:, None] / np.arange(1, count + 1))
    low, high = 0, len(steps) - 1  # the more apart the fewer: the nearest at which there are no more than said
    while low < high:
        at = (low + high) // 2
        low, high = (low, at) if each(steps[at]).sum() <= count else (at + 1, high)
    n = each(steps[low])
    still = np.flatnonzero(~closed)
    for i in range(count - int(n.sum())):  # what is over waits outside, one more to come on ways that are open
        n[still[i % len(still)]] += 1
    return (n, float(steps[low])), np.zeros(1), 0


def _at_random(tracks, ks, whole, closed, count, gap, size, rng) -> tuple:
    """At random along ways that go on from one another, no nearer to one another than their size wherever they come. All of them
    have the same things in the same order, so that what leaves one enters the next: ((how many rounds of these each way has, how long
    one is), where they are in it, how many are left over)."""
    round_ = float(whole[ks][closed[ks]][0] if closed[ks].any() else whole[ks].max())
    if gap is not None and len(ks) == 1 and not closed[ks[0]]:
        round_ = math.ceil(round_ / gap - 1e-9) * gap
    rounds = np.maximum(1, np.ceil(whole[ks] / round_ - 1e-9)).astype(int)
    n = max(1, round(round_ / gap)) if count is None else count // int(rounds.sum())
    if n == 0:
        _refuse(f"count={count}: strokes that go on from one another have the same things, {rounds.sum()} at least here.",
                "Say more of them, or where they are as the scene begins, `at=[0]`: that one goes all the way.")
    least = _CLEAR * size * max(1 / tracks[k].slowest for k in ks)
    if n * least > round_:
        _refuse(f"{n} things {size:.3g} long at random along {tracks[ks[0]].way.said}, {tracks[ks[0]].long:.4g} long: they would "
                f"lie on one another; at most {int(round_ // least)} have room.", "Fewer, smaller, or evenly spaced ones, which may overlap.")
    s = np.sort(rng.uniform(0, round_ - n * least, n)) + least * np.arange(n) + rng.uniform(0, least)
    return (rounds, round_), s, 0 if count is None else count - n * int(rounds.sum())


def _as_said(at, tracks, net: Net, whole, closed, back) -> Placed:
    """Each where it is said to be. One goes all along the ways that go on from the first, and comes in again at that one's start when
    the longest of them is behind it; so it has a row on each, of which that is seen where it is."""
    at = np.asarray(at, dtype=float).reshape(-1)
    if not len(at) or not np.isfinite(at).all():
        _refuse("at= says how far from the start of the line each is when it comes on the scene, in scene units: numbers, one at least.")
    way, begins, which, period = [], [], [], np.empty(len(tracks))
    for g in np.unique(net.group):
        its = np.flatnonzero(net.group == g)
        ring = its[closed[its]]
        round_ = float(whole[ring[0]] if ring.size else (net.phase[its] + whole[its]).max())
        for r in np.unique(net.root[its]):
            ks = its[net.root[its] == r]
            s = np.full(len(at), np.nan)
            for k in (r, *ks[ks != r]):  # the first of them that is so far from the start
                d, fine, *_ = tracks[k].fine
                here = np.isnan(s) & (at >= net.late[k] - 1e-9) & (at <= (net.late[k] + tracks[k].long) * (1 + 1e-9))
                far = np.interp(at[here] - net.late[k], fine, d)
                s[here] = net.phase[k] + (tracks[k].length - far if back else far)
            if np.isnan(s).any():
                longest = max(net.late[k] + tracks[k].long for k in ks)
                _refuse(f"at={at[np.isnan(s)][0]:g}: {tracks[r].way.said} is {longest:.4g} long{', with what goes on from it' if len(ks) > 1 else ''}.",
                        "Distances from its start, in scene units.")
            for k in ks:
                rounds = max(1, math.ceil(whole[k] / round_ - 1e-9))
                period[k] = rounds * round_
                for i in range(rounds):
                    way.append(np.full(len(at), k)), which.append(np.arange(len(at)))
                    begins.append(np.mod(s + i * round_ - net.phase[k], period[k]))
    return Placed(np.concatenate(way), np.concatenate(begins), None, period, net, which=np.concatenate(which))


def _scattered(tracks, net: Net, whole, count, gap, size, size_across, solid, rng) -> Placed:
    """Over the width of each way, no two on one another wherever they come: each keeps its share of the width. A crowd is no other's:
    where a way goes on from another its own grow in as those shrink."""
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
    net.joined[:] = False
    return Placed(np.concatenate(way), np.concatenate(begins), np.vstack(across), whole.copy(), net)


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
