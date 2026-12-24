"""A place beside each of several curves and points for its label: the arithmetic of `CurveLabels`, on numbers.

**A place** is a box that keeps `buff` from its curve, on one side of it or past its end, or
from its point, on any side. Every place along every curve and around every point is tried.
One is clear when its box
- is inside the room;
- keeps `buff` from everything drawn: its own curve as a whole, texts, lines, shapes;
- has every other curve and point half as far again from it as its own, so it can be read as no
  other's (a point's label only the other points: a curve runs through its point);
- has nothing between it and the point it stands beside.

A label with no such place, between curves that run close together, may stand nearer: `CLOSER`,
as far down as `choose` is told.

**The choice** is the clear places, one for each label and `buff` apart, that cost least. A place
costs by how far along its curve it is from where the family's labels want to stand (`_wanted`),
by what it has close to it, and by standing on another side than the rest of the family; one at a
point by its side of it (`_around`). The
search is exact up to `STEPS`, and has no chance in it: the same picture has the same labels.
"""

from __future__ import annotations

import math
from collections import Counter
from dataclasses import dataclass, field

import numpy as np

SPACING = .03  # units between two points of a curve as it is measured
ANCHORS = 160  # places tried along one curve, at most
CLOSER = (1., 1.5), (.75, 1.3), (.5, 1.2), (.35, 1.1)  # the share of `buff` kept, and how many times as far another curve is
OPEN = .5      # units: nothing nearer than this is open space
STEPS = 4000   # nodes of the search for places that are clear of each other
CLOSE = .02    # costs this near each other are alike


@dataclass
class Curve:
    """A curve as it is drawn: its unbroken pieces in order, each an (n, 2) array, and half the
    width of its stroke."""

    name: str
    runs: list[np.ndarray]
    reach: float = 0.


@dataclass
class Point(Curve):
    """A marked point, the one point of its one run; `reach` is the radius of its mark."""

    @property
    def at(self) -> np.ndarray:
        return self.runs[0][0]


@dataclass
class Mark:
    """Something a label keeps off: points along its lines (`reach` to each side of them), the
    outlines of what it fills, and the box of each of its texts, (x0, y0, x1, y1)."""

    name: str
    points: np.ndarray = field(default_factory=lambda: np.zeros((0, 2)))
    reach: float = 0.
    fills: list[np.ndarray] = field(default_factory=list)
    boxes: np.ndarray = field(default_factory=lambda: np.zeros((0, 4)))


class NoPlace(Exception):
    """No clear place for label `which`. `blocks` counts, by name, what is in the way at the places
    tried, most often first; `alone` says whether it has places and only the other labels take them;
    `when`, for a point that moves, where it is then; `why` says it where no one thing is in the way."""

    def __init__(self, which: int, blocks: list, alone: bool = False, when: str = "", why: str = ""):
        super().__init__(which)
        self.which, self.blocks, self.alone, self.when, self.why = which, blocks, alone, when, why


# -- lines as points -----------------------------------------------------------------------

def evenly(run: np.ndarray, room, spacing: float = SPACING) -> list[np.ndarray]:
    """A polyline as points `spacing` apart, in its parts inside `room` (x0, y0, x1, y1), a unit
    wider on each side: a curve with a pole is drawn far outside it."""
    run = np.asarray(run, dtype=float)
    if len(run) == 1:
        return [run]
    low, high = np.array(room[:2]) - 1., np.array(room[2:]) + 1.
    a, d = run[:-1], np.diff(run, axis=0)
    with np.errstate(all="ignore"):  # Liang-Barsky, on every segment at once
        first, last = (low - a) / d, (high - a) / d
    enter = np.where(d == 0, np.where((a < low) | (a > high), np.inf, -np.inf), np.minimum(first, last)).max(axis=1)
    leave = np.where(d == 0, np.inf, np.maximum(first, last)).min(axis=1)
    enter, leave = np.clip(enter, 0., None), np.clip(leave, None, 1.)
    if len(run) > 1 and not enter.any() and (leave == 1).all():
        return [_respaced(run[np.append(True, d.any(axis=1))], spacing)]
    out, part = [], []

    def close():
        if part:
            pts = np.concatenate(part)
            keep = np.append(True, np.any(np.diff(pts, axis=0) != 0, axis=1))
            out.append(_respaced(pts[keep], spacing))
            part.clear()

    for i in np.flatnonzero(enter <= leave):  # a finite segment that is inside at least in part
        if part and enter[i] > 0:
            close()
        part.append(a[i] + d[i] * np.array([[enter[i]], [leave[i]]]))
        if leave[i] < 1:
            close()
    close()
    return out


def _respaced(pts: np.ndarray, spacing: float) -> np.ndarray:
    along = _along(pts)
    n = max(1, math.ceil(along[-1] / spacing))
    at = np.linspace(0., along[-1], n + 1)
    return np.column_stack([np.interp(at, along, pts[:, i]) for i in (0, 1)])


def _along(pts: np.ndarray) -> np.ndarray:
    """How far along the line each of its points is."""
    return np.append(0., np.cumsum(np.hypot(*np.diff(pts, axis=0).T)))


def length(runs) -> float:
    return float(sum(_along(r)[-1] for r in runs))


def lies_on(runs, others, slack: float) -> bool:
    """Whether every point of `runs` is within `slack` of a point of `others`, both `evenly`."""
    if not runs:
        return True
    if not others:
        return False
    at = np.concatenate(others)
    return all(np.hypot(*(part[:, None] - at[None]).transpose(2, 0, 1)).min(axis=1).max() <= slack
               for run in runs for part in np.array_split(run, max(1, len(run) // 256)))


# -- distances -----------------------------------------------------------------------------

def _to_points(at, half, pts) -> np.ndarray:
    """From each box (middles `at`, half sizes `half`) to the nearest of `pts`; 0 inside."""
    if not len(pts):
        return np.full(len(at), np.inf)
    out = np.empty(len(at))
    for i in range(0, len(at), 256):
        off = np.maximum(np.abs(pts[None] - at[i:i + 256, None]) - half, 0.)
        out[i:i + 256] = np.sqrt((off * off).sum(axis=2).min(axis=1))
    return out


def _to_boxes(at, half, boxes) -> np.ndarray:
    if not len(boxes):
        return np.full(len(at), np.inf)
    middles, halves = (boxes[:, :2] + boxes[:, 2:]) / 2, (boxes[:, 2:] - boxes[:, :2]) / 2
    off = np.maximum(np.abs(middles[None] - at[:, None]) - halves[None] - half, 0.)
    return np.sqrt((off * off).sum(axis=2)).min(axis=1)


def _within(at, outline) -> np.ndarray:
    """Whether each point is inside a closed outline (even-odd)."""
    a, b = outline, np.roll(outline, -1, axis=0)
    inside = np.zeros(len(at), dtype=bool)
    for i in range(0, len(at), 256):
        x, y = at[i:i + 256, None, 0], at[i:i + 256, None, 1]
        with np.errstate(all="ignore"):
            cross = ((a[:, 1] > y) != (b[:, 1] > y)) & (x < (b[:, 0] - a[:, 0]) * (y - a[:, 1]) / (b[:, 1] - a[:, 1]) + a[:, 0])
        inside[i:i + 256] = cross.sum(axis=1) % 2 == 1
    return inside


def to_mark(at, half, mark: Mark) -> np.ndarray:
    gap = np.minimum(_to_points(at, half, mark.points) - mark.reach, _to_boxes(at, half, mark.boxes))
    for outline in mark.fills:
        gap = np.where(_within(at, outline), 0., gap)
    return gap


def to_curve(at, half, curve: Curve) -> np.ndarray:
    return _to_points(at, half, np.concatenate(curve.runs) if curve.runs else np.zeros((0, 2))) - curve.reach


# -- where a label may stand ---------------------------------------------------------------

@dataclass
class _Line:
    """A curve's points in the room, how far along it each is, and which way it runs there."""

    points: np.ndarray
    along: np.ndarray
    ways: np.ndarray
    starts: np.ndarray  # whether a point is the first of its piece
    ends: np.ndarray  # whether it is the last

    @classmethod
    def of(cls, curve: Curve, room, window: float) -> _Line:
        points, along, ways, starts, ends, start = [], [], [], [], [], 0.
        for run in curve.runs:
            if len(run) < 2:
                continue
            at = _along(run)
            k = max(1, round(window / max(at[-1] / (len(run) - 1), 1e-9)))
            i = np.arange(len(run))
            way = run[np.minimum(i + k, len(run) - 1)] - run[np.maximum(i - k, 0)]
            size = np.hypot(*way.T)
            way = np.where(size[:, None] > 1e-9, way / np.maximum(size, 1e-9)[:, None], (1., 0.))
            points.append(run), along.append(start + at), ways.append(way)
            starts.append(i == 0), ends.append(i == len(run) - 1)
            start += at[-1]
        if not points:
            return cls(np.zeros((0, 2)), np.zeros(0), np.zeros((0, 2)), *[np.zeros(0, dtype=bool)] * 2)
        points, along, ways, starts, ends = map(np.concatenate, (points, along, ways, starts, ends))
        inside = np.all((points >= room[:2]) & (points <= room[2:]), axis=1)
        return cls(points[inside], along[inside], ways[inside], starts[inside], ends[inside])

    def crest(self, height: float) -> float | None:
        """How far along the highest point is, where the curve comes down from it both ways by
        `height` or more."""
        if len(self.points) < 3:
            return None
        y = self.points[:, 1]
        top = int(np.argmax(y))
        if y[top] - y[:top + 1].min() < height or y[top] - y[top:].min() < height:
            return None
        return float(self.along[top])

    def any_crest(self, height: float) -> float | None:
        """The same where the ends of the curve may be as high or higher, as a cosine's are: how far
        along the highest point is that it comes down from both ways before it is higher."""
        if (found := self.crest(height)) is not None or len(self.points) < 3:
            return found
        y = self.points[:, 1]

        def falls(side) -> bool:  # `side`: the heights from the point on
            over = np.flatnonzero(side > side[0] + 1e-6)
            return side[0] - side[:over[0] if len(over) else None].min() >= height

        tops = np.flatnonzero((y[1:-1] >= y[:-2]) & (y[1:-1] >= y[2:])) + 1
        tops = [t for t in tops if falls(y[t::-1]) and falls(y[t:])]
        if not tops:
            return None
        most = max(y[t] for t in tops)
        return float(self.along[next(t for t in tops if y[t] >= most - 1e-3 * height)])


@dataclass
class _Places:
    at: np.ndarray      # the middle of each box
    beside: np.ndarray  # the point of the curve it stands beside
    out: np.ndarray     # the way from there to the box, of length 1
    along: np.ndarray   # how far along the curve that is
    above: np.ndarray   # 1 on the upper side of the curve, -1 on the lower
    extra: np.ndarray   # how far past `buff` it stands off
    cost: np.ndarray    # what its side costs, at a point

    def keep(self, which) -> _Places:
        return _Places(*(v[which] for v in (self.at, self.beside, self.out, self.along, self.above, self.extra, self.cost)))


def _places(line: _Line, half, off: float) -> _Places:
    """Every place to try beside a curve, `off` from its middle line."""
    n = len(line.points)
    picked = np.unique(np.linspace(0, n - 1, min(n, ANCHORS)).round().astype(int)) if n else np.zeros(0, dtype=int)
    p, way, along = line.points[picked], line.ways[picked], line.along[picked]
    parts = []

    def add(p, out, along, above, extra):
        reach = np.abs(out) @ half + off + extra
        parts.append((p + out * reach[:, None], p, out, along, above, np.full(len(p), extra), np.zeros(len(p))))

    upper = np.column_stack([-way[:, 1], way[:, 0]])
    upper *= np.where((upper[:, 1] < -1e-3) | ((np.abs(upper[:, 1]) <= 1e-3) & (upper[:, 0] < 0)), -1., 1.)[:, None]
    for extra in (0., .5 * off, 1.2 * off):
        for sign in (1., -1.):
            add(p, sign * upper, along, np.full(len(p), sign), extra)
    # Past the ends of the curve, straight on.
    for which, sign in ((np.flatnonzero(line.ends)[-1:], 1.), (np.flatnonzero(line.starts)[:1], -1.)):
        for d in ((1., 0.), (-1., 0.), (0., 1.), (0., -1.)):
            i = which[sign * line.ways[which] @ d > .5]
            add(line.points[i], np.tile(d, (len(i), 1)), line.along[i], np.zeros(len(i)), 0.)
    return _Places(*map(np.concatenate, zip(*parts)))


# What each way out from a point costs, from the right by eighths of a turn: over it first, then right.
_WAYS = .06, .05, 0., .07, .12, .13, .04, .1


FAR = 3.8, 5.2  # at the last of `CLOSER`, for a point: how many times the whole `buff` farther off to look too


def _around(point: Point, half, buff: float, far=()) -> _Places:
    """Every place to try around a point: a box straight over it, beside it, at a corner of it or between,
    `buff` off and a little more, and `far` past `buff` too."""
    turn = np.arange(48) / 48
    out = np.column_stack([np.cos(2 * np.pi * turn), np.sin(2 * np.pi * turn)])
    cost = np.interp(turn * 8, np.arange(9), (*_WAYS, _WAYS[0])) + .16 * np.abs(turn * 8 - np.round(turn * 8))
    off = point.reach + buff
    extra = np.repeat((0., .5 * buff, 1.2 * buff, 2.5 * buff, *far), len(turn))
    n = len(extra) // len(turn)
    out, cost = np.tile(out, (n, 1)), np.tile(cost, n)
    beside = np.tile(point.at, (len(extra), 1))
    return _Places(beside + out * (np.abs(out) @ half + off + extra)[:, None], beside, out, np.zeros(len(extra)),
                   np.zeros(len(extra)), extra, cost)


@dataclass
class Wish:
    """What the author says of one label: how far along its curve, as a share of its length or
    "start", "end" or "crest", and on which side, as a direction; None leaves it to the choice."""

    at: float | str | None = None
    side: tuple | None = None


def _asked(line: _Line, at, height: float) -> float | None:
    """How far along the author's `at` is; None for a crest the curve has not got."""
    if at == "crest":
        return line.any_crest(height)
    share = {"start": 0., "end": 1.}.get(at, at)
    return float(line.along[0] + share * (line.along[-1] - line.along[0]))


def _wanted(lines, heights) -> list[list[float]]:
    """Where along each curve the family's labels want to stand: the ways to say it, best first.
    Where most of the curves rise and come down, that is their crests, a curve without one at the
    share of its length where the others have theirs. Else, or as the second way, the ends."""
    ends = [float(line.along[-1]) for line in lines]
    crests = [line.crest(h) for line, h in zip(lines, heights)]
    shares = sorted((c - line.along[0]) / max(line.along[-1] - line.along[0], 1e-9)
                    for c, line in zip(crests, lines) if c is not None)
    if len(shares) * 2 <= len(lines):
        return [ends]
    middle = shares[len(shares) // 2]
    return [[float(line.along[0] + middle * (line.along[-1] - line.along[0])) if c is None else c
             for c, line in zip(crests, lines)], ends]


def _clear(places, i, curves, half, room, marks, buff, nearer) -> tuple[_Places, np.ndarray, Counter]:
    """The places that are clear, how near the nearest thing but its own curve is to each, and
    what is in the way at the others."""
    off, blocks = curves[i].reach + buff, Counter()
    slack = SPACING / 4  # a line is measured at its points
    own = to_curve(places.at, half, curves[i])
    for _ in range(2):  # a curve that bends comes nearer the box than the point it stands beside, or leaves it
        places.at += places.out * np.clip(buff + places.extra - own, -off, off)[:, None]
        own = to_curve(places.at, half, curves[i])
    inside = np.all((places.at - half >= np.array(room[:2]) - 1e-9) & (places.at + half <= np.array(room[2:]) + 1e-9), axis=1)
    places, own = places.keep(inside), own[inside]
    blocks[""] = int(np.sum(~inside))
    near = np.full(len(own), np.inf)
    spot = isinstance(curves[i], Point)
    things = [(c, 0. if spot and not isinstance(c, Point) else nearer, to_curve) for j, c in enumerate(curves) if j != i]
    things += [(m, 0., to_mark) for m in marks]

    def keep(ok, name):
        nonlocal places, own, near
        blocks[name] += int(np.sum(~ok))
        places, own, near = places.keep(ok), own[ok], near[ok]

    keep(own >= buff - slack, curves[i].name)
    if spot:  # all that is in the way at each place, of so few
        gaps = [(what.name, to(places.at, half, what), times * own) for what, times, to in things]
        oks = [(name, gap >= np.maximum(buff - slack, least)) for name, gap, least in gaps]
        for name, ok in oks:
            blocks[name] += int(np.sum(~ok))
        near = np.min([near, *(gap for _, gap, _ in gaps)], axis=0)
        ok = np.all([np.ones(len(own), dtype=bool), *(ok for _, ok in oks)], axis=0)
        places, own, near = places.keep(ok), own[ok], near[ok]
    for what, times, to in [] if spot else things:
        gap = to(places.at, half, what)
        near = np.minimum(near, gap)
        keep(gap >= np.maximum(buff - slack, times * own), what.name)
    # Nothing between the label and the point it stands beside: seen at points on the way.
    for share in (.7, 1.) if spot else (.35, .7, 1.):  # what runs through a point is near the way at its start
        for what, _, _ in things:
            way = places.at - places.beside
            size = np.maximum(np.hypot(*way.T), 1e-9)
            at = places.beside + way * np.minimum(1., share * (off + SPACING + places.extra) / size)[:, None]
            points = (np.concatenate(what.runs) if what.runs else np.zeros((0, 2))) if isinstance(what, Curve) else what.points
            keep(_to_points(at, 0., points) - what.reach >= SPACING, what.name)
    if len(blocks) > 1:
        del blocks[curves[i].name]
    return places, near, blocks


def choose(curves: list[Curve], sizes, room, marks: list[Mark], buff: float, wishes: list[Wish],
           closest: int = 2, more=None) -> list[np.ndarray]:
    """The middle of each label's box. Raises `NoPlace` where one has none, at `CLOSER[closest]`.
    `more` lists, for each label, the marks that it alone keeps off."""
    halves = [np.array(s, dtype=float) / 2 for s in sizes]
    lines = [_Line.of(c, room, window=max(.1, h.min())) for c, h in zip(curves, halves)]
    clear, levels = [None] * len(curves), [0] * len(curves)

    def find(i) -> None:
        """The clear places of label `i`, closer to its curve than before where it has none."""
        while True:
            share, nearer = CLOSER[levels[i]]
            got, blocks = one(i, buff * share, nearer, [buff * f for f in FAR] if levels[i] == len(CLOSER) - 1 else ())
            if len(got[0].at):
                clear[i] = got
                return
            if levels[i] == closest:
                raise NoPlace(i, blocks)
            levels[i] += 1

    def one(i, buff, nearer, far):
        line, half, wish = lines[i], halves[i], wishes[i]
        spot = isinstance(curves[i], Point)
        places = _around(curves[i], half, buff, far) if spot else _places(line, half, curves[i].reach + buff)
        ok = np.ones(len(places.at), dtype=bool)
        if wish.side is not None:
            ok &= places.out @ np.asarray(wish.side, dtype=float)[:2] > .5
        if wish.at is not None and len(places.at) and not spot:
            goal = _asked(line, wish.at, half[1] * 2)
            if goal is None:
                raise NoPlace(i, [("crest", 0)])
            ok &= np.abs(places.along - goal) <= 2 * half.max()  # it may slide by its own length
        *got, blocks = _clear(places.keep(ok), i, curves, half, room, [*marks, *(more[i] if more else ())], buff, nearer)
        return got, [(n, k) for n, k in blocks.most_common() if k]

    for i in range(len(curves)):
        find(i)
    while True:
        gaps = [buff * CLOSER[level][0] for level in levels]
        apart = [[_apart(clear[i][0].at, halves[i], clear[j][0].at, halves[j], min(gaps[i], gaps[j])) if i != j else None
                  for j in range(len(curves))] for i in range(len(curves))]
        best, stuck = _together(clear, apart, curves, lines, halves, wishes)
        if best is not None:
            return [places.at[k] for (places, _), k in zip(clear, best)]
        if levels[stuck] == closest:
            others = Counter({curves[j].name: int(np.sum(~apart[stuck][j])) for j in range(len(curves)) if j != stuck})
            raise NoPlace(stuck, [(n, k) for n, k in others.most_common() if k], alone=True)
        levels[stuck] += 1
        find(stuck)


def _together(clear, apart, curves, lines, halves, wishes) -> tuple:
    """The places of least cost that are clear of each other, one for each label, or None and the
    label that had none left."""
    best, stuck = None, None
    runs = [i for i, c in enumerate(curves) if not isinstance(c, Point)]
    for rank, goals in enumerate(_wanted([lines[i] for i in runs], [2 * halves[i][1] for i in runs])):
        goals = dict(zip(runs, goals))
        for above in (1., -1.):
            costs = []
            for i, ((places, near), line, wish, half) in enumerate(zip(clear, lines, wishes, halves)):
                if i not in goals:
                    costs.append(places.cost + 1. - np.minimum(near, OPEN) / OPEN + 2. * places.extra)
                    continue
                goal = goals[i] if wish.at is None else _asked(line, wish.at, half[1] * 2)
                costs.append(.5 * np.abs(places.along - goal) + 1. * (1. - np.minimum(near, OPEN) / OPEN)
                             + (0. if wish.side is not None else .5 * np.abs(places.above - above))
                             + 5. * places.extra + .4 * rank + (.05 if above < 0 else 0.))
            got, deepest = _least(costs, apart, None if best is None else best[0])
            if got is not None:
                best = got
            else:
                stuck = deepest if stuck is None else stuck
    return (None if best is None else best[1]), stuck


def _apart(at, half, other, half2, buff) -> np.ndarray:
    off = np.maximum(np.abs(at[:, None] - other[None]) - half - half2, 0.)
    return np.sqrt((off * off).sum(axis=2)) >= buff - 1e-9


def _least(costs, apart, bound=None):
    """The places of least cost that are apart, `(cost, which place for each)`, or None where
    none is found that costs less than `bound`; and the label that ran out of places most
    deeply. Branch and bound: the label with the fewest places first, each at its cheapest
    first, a branch left once what is still to place cannot come in under the best."""
    n = len(costs)
    order = [np.argsort(c, kind="stable") for c in costs]
    best, steps = [math.inf if bound is None else bound, None], [0]
    taken, stuck = [0] * n, [0, 0]

    def place(free: dict, spent: float) -> None:
        if not free:
            best[:] = spent, list(taken)
            return
        i = min(free, key=lambda k: (np.count_nonzero(free[k]), k))
        rest = [k for k in free if k != i]
        for k in order[i]:
            if not free[i][k]:
                continue
            steps[0] += 1
            cost = spent + costs[i][k]
            if cost >= best[0] - CLOSE or steps[0] > STEPS:
                return
            left = {j: free[j] & apart[i][j][k] for j in rest}
            out = next((j for j in rest if not left[j].any()), None)
            if out is not None:
                if n - len(rest) > stuck[0]:
                    stuck[:] = n - len(rest), out
                continue
            if cost + sum(costs[j][left[j]].min() for j in rest) >= best[0] - CLOSE:
                continue
            taken[i] = k
            place(left, cost)

    place({i: np.ones(len(c), dtype=bool) for i, c in enumerate(costs)}, 0.)
    return (None if best[1] is None else tuple(best)), stuck[1]
