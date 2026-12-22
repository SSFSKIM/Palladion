"""The label of a marked point that moves (`CurveLabels`): it goes with its point.

The place of such a label is an offset from its point, found when the scene is built, on numbers, from
where the values the point follows are taken:
- wherever the point comes to rest while its label is on screen, the label stands as `beside` would have
  it, clear of everything drawn then;
- on the way it keeps off the curve its point runs along, and off the rest where it can. Where it has to
  change sides, between two rests, it goes round its point and passes the curve quickly.
Along one value the offset is a function of it (`_along_its_way`), so the picture at a value is the same
whenever and however the value gets there. A point that follows several keeps one offset. The labels
read the offset from stores, as the other labels read their places.
"""

from __future__ import annotations

import math
from itertools import product

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.values import fold

from .beside import CLOSER, FAR, OPEN, SPACING, Mark, NoPlace, Point, _around, _clear, _Places, to_curve, to_mark
from .ink import Reads, Unread, _base

GRID = 65           # values looked at along the way of one
TOUCH = .02         # units: nearer than this, two things touch
TURNS = .3          # what a label pays for each unit it goes about its point
STEP = .15, .3, .6, math.inf  # units it may go from one of the values to the next: more where that is not enough
OWN, OTHER, OUT = 10., 3., 6.  # and for the whole of the way on its own curve, on another thing, outside


class Follow:
    """What the label of a point that follows a value is placed by: the point, and the store of its offset."""

    def __init__(self, at):
        self.at = tuple(map(fold, at))
        self.by = Tracker(label="place")

    def place(self) -> tuple:
        return tuple(a + self.by.read("value", k) for k, a in enumerate(self.at))


class _At(Reads):
    """`reads` with some values held at numbers. What reads none of them is worked out once."""

    def __init__(self, reads: Reads, held: dict, memo: dict):
        self.__dict__.update(reads.__dict__)
        self._now, self._held, self._memo, self._hit = {**reads._now, **held}, held.keys(), memo, False

    def followed(self, exprs) -> list:
        found = super().followed(exprs)
        left = [k for k in found if (id(k[0]), k[1], k[2]) not in self._held]
        self._hit |= len(left) < len(found)
        return left

    def once(self, key, make):
        if key in self._memo:
            return self._memo[key]
        before, self._hit = self._hit, False
        got = make()
        if not self._hit:
            self._memo[key] = got
        self._hit |= before
        return got


def followed(plan, reads: Reads) -> list:
    """The values that move any of the labelled points."""
    found = {}
    for follow in plan.follow.values():
        for key in reads.followed(follow.at):
            low, high = reads.span(key)
            if high - low > 1e-9:
                found[id(key[0]), key[1], key[2]] = key
    return list(found.values())


def _route(compiler, reads: Reads, key, shown) -> tuple[list[float], list[tuple[float, float]]]:
    """Where a value rests while the labels are on screen (`shown`, a span of frames), and the moves
    it makes then, from one number to another."""
    node, prop, k = key
    n = getattr(type(node), prop).components
    now = [float(reads.over([_base(node, prop, j)]).ravel()[0]) for j in range(n)]
    stops, moves = [(now[k], -math.inf)], []
    for clip in node.clips(prop):
        if clip.additive or clip.kind not in ("tween", "progress"):
            raise Unread("the value it follows is moved by steps, which are not known before the scene plays")
        if clip.kind == "tween":
            rate = 1. if clip.rate is None else float(reads.over([clip.rate], np.array([1.])).ravel()[0])
            ends = [float(reads.over([v]).ravel()[0]) for v in clip.end[:n]]
            starts = now if not isinstance(clip.start, tuple) else [float(reads.over([v]).ravel()[0]) for v in clip.start[:n]]
            now = [a + rate * (b - a) for a, b in zip(starts, ends)]
        else:
            starts, p = np.array(now).reshape(n, 1, 1), np.array([[1.]])
            held = {(id(node), prop, j): starts[j] for j in range(n)}
            now = [float(reads.over([e], p, starts, held).ravel()[0]) for e in clip.expr[:n]]
        item = reads._items.get(id(clip.interval))
        start, end = _frame(compiler, item, "start"), _frame(compiler, item, "end")
        moves.append((stops[-1][0], now[k], start, end))
        stops.append((now[k], end))
    if any(math.isnan(v) for m in moves for v in m[2:]) or any(a[3] > b[2] for a, b in zip(moves, moves[1:])):
        shown = -math.inf, math.inf  # the order is not known: it may rest at each while they show
    leaves = [m[2] for m in moves] + [math.inf]
    rests = [v for (v, since), until in zip(stops, leaves) if since < shown[1] and until > shown[0]]
    return rests, [(a, b) for a, b, start, end in moves if start < shown[1] and end > shown[0] and a != b]


def _frame(compiler, item, at: str) -> float:
    try:
        return math.nan if item is None else float(compiler.solved_frame(item, at))
    except (DiagnosticError, NotImplementedError, RuntimeError, ValueError):
        return math.nan


def _shown(compiler, labels, nodes_of) -> tuple[float, float]:
    """The frames between which any of the labels is on screen, as far as the timeline says."""
    from palladion.timeline.animation import manim_flags

    first, last = [], []
    listed = {id(p) for m in getattr(compiler.s, "mobjects", ()) for p in m.get_family()}
    for label in labels:
        mine = nodes_of([label]).keys()
        on, off = [], []
        for item in compiler.items:
            introduces, removes = manim_flags(item)
            if (introduces or removes) and mine & nodes_of(item.mobjects).keys():
                (off if removes else on).append(_frame(compiler, item, "end" if removes else "start"))
        there = not on or any(id(p) in listed for p in label.get_family())
        first.append(-math.inf if there or any(map(math.isnan, on)) else min(on))
        last.append(max(off) if off and not any(map(math.isnan, off)) and (not on or max(off) > max(on)) else math.inf)
    return min(first), max(last)


class _Instant:
    """What is drawn when the values the points follow are at `values`."""

    def __init__(self, plan, reads: Reads, keys, values, memo):
        held = {(id(k[0]), k[1], k[2]): float(v) for k, v in zip(keys, values)}
        self.curves, self.marks, self.room = plan._look(_At(reads, held, memo))
        self.values = values
        self.placed: list[Mark] = []  # the labels already placed


def place(plan, compiler, reads: Reads, keys, who, nodes_of) -> tuple[list, float]:
    """Finds every place of a plan with a point that moves: the middles of the labels that stay, None for
    those that go, whose offsets are stored; and the scale of the ones that stay."""
    if len(keys) > 3:
        raise ValueError(f"{who}: the points follow {len(keys)} values at once: label them apart, a CurveLabels for each")
    shown = _shown(compiler, plan.labels, nodes_of)
    routes = [_route(compiler, reads, key, shown) for key in keys]
    rests = list(dict.fromkeys(product(*(r for r, _ in routes))))
    if len(rests) > 40:
        raise ValueError(f"{who}: the points come to rest at {len(rests)} places while their labels show: label them in "
                         "parts, and fade each out before the next")
    memo: dict = {}
    at_rest = [_Instant(plan, reads, keys, v, memo) for v in rests]
    movers = [k for k, f in plan.follow.items() if np.ptp(reads.over(list(f.at)).reshape(-1, 2), axis=0).max() > 1e-6]
    still = [k for k in range(len(plan.labels)) if k not in movers]
    ways = []  # where each label and its point go
    for k in movers:
        mine = {(id(node), prop, c) for node, prop, c in reads.followed(plan.follow[k].at)}
        own = [n for n, (node, prop, c) in enumerate(keys) if (id(node), prop, c) in mine]
        tries, clear = _clear_at_rest(plan, k, at_rest)
        if len(own) == 1 and routes[own[0]][1]:
            ways += _along_its_way(plan, k, reads, keys, own[0], routes, rests, tries, clear, at_rest, memo)
        else:
            _one_offset(plan, k, tries, clear, at_rest)
        for i in at_rest:
            i.placed.append(Mark(i.curves[k].name, i.curves[k].at[None], i.curves[k].reach))
    places, scale = [None] * len(plan.labels), 1.
    if still:
        curves, marks, room = plan._look(reads, drawn=False)
        curves, count = [curves[k] for k in still], len(marks)
        marks += [m for i in at_rest for m in (*i.marks[count:], *i.placed)]
        try:  # off all that goes by, or off where it rests
            got, scale = plan._choose(curves, [*marks, *ways], room, who, still)
        except ValueError:
            got, scale = plan._choose(curves, marks, room, who, still)
        for k, at in zip(still, got):
            places[k] = at
    return places, scale


def _box_mark(plan, k, at) -> Mark:
    """The label `k` with its middle at each of `at`."""
    from .columns import _named

    at, half = np.reshape(at, (-1, 2)), np.array(plan.sizes[k]) / 2
    return Mark(_named(plan.labels[k]), boxes=np.hstack([at - half, at + half]))


def _clear_at_rest(plan, k: int, at_rest) -> tuple[_Places, np.ndarray]:
    """Offsets of label `k` from its point to try, and what each costs at each rest, `(rests, offsets)`:
    infinite where it is not clear there."""
    half, wish = np.array(plan.sizes[k]) / 2, plan.wishes[k]
    for level, (share, nearer) in enumerate(CLOSER):
        buff = plan.buff * share
        point = Point("", [np.zeros((1, 2))], at_rest[0].curves[k].reach)
        tries = _around(point, half, buff, [plan.buff * f for f in FAR] if level == len(CLOSER) - 1 else ())
        tries = tries.keep(np.arange(len(tries.at)) % 2 == 0)
        own = to_curve(tries.at, half, point)
        tries.at = tries.at + tries.out * (buff + tries.extra - own)[:, None]  # a corner comes nearer
        costs, blocks = np.full((len(at_rest), len(tries.at)), math.inf), None
        for n, i in enumerate(at_rest):
            spot = i.curves[k].at
            here = _Places(spot + tries.at, np.tile(spot, (len(tries.at), 1)), tries.out, np.arange(len(tries.at)) * 1.,
                           tries.above, tries.extra, tries.cost)
            if wish.side is not None:
                here = here.keep(here.out @ np.asarray(wish.side, dtype=float)[:2] > .5)
            left, near, found = _clear(here, k, i.curves, half, i.room, [*i.marks, *i.placed], buff, nearer)
            if not len(left.at):
                blocks = [(name, c) for name, c in found.most_common() if c]
                at = ", ".join(f"{v:.4g}" for v in i.values)
                when = f"where the value it follows is {at}" if len(i.values) == 1 else f"where the values are {at}"
                break
            costs[n, left.along.astype(int)] = left.cost + 1. - np.minimum(near, OPEN) / OPEN + 2. * left.extra
        if blocks is None:
            return tries, costs
    raise NoPlace(k, blocks, when=when)


def _one_offset(plan, k: int, tries: _Places, costs, at_rest) -> None:
    """The offset that is clear at every rest and costs least."""
    total = costs.sum(axis=0)
    if not np.isfinite(total).any():
        raise NoPlace(k, [("one place beside it wherever it comes to rest", 1)])
    by = tries.at[int(np.argmin(total))]
    for i in at_rest:
        i.placed.append(_box_mark(plan, k, i.curves[k].at + by))
    plan.follow[k].by.value = tuple(map(float, by + plan.off[k]))


def _along_its_way(plan, k, reads, keys, own: int, routes, rests, tries, costs, at_rest, memo) -> list[Mark]:
    """The offset as a function of the one value the point follows: of those clear at each rest, and
    between them, the way round the point that costs least. Gives all that the label and its point pass."""
    half, (stops, moves) = np.array(plan.sizes[k]) / 2, routes[own]
    ends = [*stops, *(v for m in moves for v in m)]
    low, high = min(ends), max(ends)
    grid = np.linspace(low, high, GRID)
    step = grid[1] - grid[0]
    price, count = np.zeros((GRID, len(tries.at))), len(tries.at)
    walk = [_Instant(plan, reads, keys, [v if n == own else r for n, r in enumerate(rests[0])], memo) for v in grid]
    rides = _rides(k, walk)
    for n, i in enumerate(walk):
        at = i.curves[k].at + tries.at
        out = np.any((at - half < np.array(i.room[:2])) | (at + half > np.array(i.room[2:])), axis=1)
        price[n] = OUT * out + .3 * tries.cost + tries.extra
        for j, thing, find in _things(i, k):
            price[n] += np.where(find(at, half, thing) < TOUCH, OWN if j in rides else OTHER, 0.)
    price /= GRID
    held = np.zeros(GRID, dtype=bool)
    pairs = set()  # the values on either side of a rest have one place, the rest's
    for r, cost in zip(rests, costs):
        j = min(int((r[own] - low) / step), GRID - 2)
        price[[j, j + 1]] += cost / len(rests)
        held[[j, j + 1]] = True
        pairs.add(j)
    far = np.hypot(*(tries.at[:, None] - tries.at[None]).transpose(2, 0, 1))
    for most in STEP:
        go = np.where(far <= most + 1e-9, TURNS * far, math.inf)
        total, came = price[0], np.zeros((GRID, count), dtype=int)
        for n in range(1, GRID):
            way = total[:, None] + (np.where(np.eye(count) > 0, 0., math.inf) if n - 1 in pairs else go)
            came[n] = np.argmin(way, axis=0)
            total = way[came[n], np.arange(count)] + price[n]
        if np.isfinite(total).any():
            break
    else:
        raise NoPlace(k, [("one place beside it at rests this near each other", 1)])
    picked = [int(np.argmin(total))]
    for n in range(GRID - 1, 0, -1):
        picked.append(int(came[n][picked[-1]]))
    by = tries.at[picked[::-1]].copy()
    for _ in range(12):  # rounded off between the rests
        smooth = by.copy()
        smooth[1:-1] = .5 * by[1:-1] + .25 * (by[:-2] + by[2:])
        by = np.where(held[:, None], by, smooth)
    for i in at_rest:
        spot = np.array([np.interp(i.values[own], grid, by[:, c]) for c in (0, 1)])
        i.placed.append(_box_mark(plan, k, i.curves[k].at + spot))
    node, prop, c = keys[own]
    table = X.SampledTable(low, high, by + plan.off[k])
    v = node.read(prop, c)
    plan.follow[k].by.value = tuple(X.sampled(table, v, i) for i in (0, 1))
    spots = np.array([i.curves[k].at for i in walk])
    return [_box_mark(plan, k, spots + by), Mark(walk[0].curves[k].name, spots, walk[0].curves[k].reach)]


def _things(i: _Instant, k: int):
    """All that is drawn at an instant but the point itself, each with a name of its own."""
    for j, c in enumerate(i.curves):
        if j != k:
            yield ("curve", j), c, to_curve
    for j, m in enumerate(i.marks):
        yield ("mark", j), m, to_mark


def _rides(k: int, walk) -> set:
    """What the point is on all the way."""
    on = None
    for i in walk:
        here = {j for j, thing, find in _things(i, k) if find(i.curves[k].at[None], np.zeros(2), thing)[0] < SPACING}
        on = here if on is None else on & here
    return on or set()


__all__ = ["Follow", "followed", "place"]
