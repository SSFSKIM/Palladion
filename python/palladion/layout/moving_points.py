"""The label of a marked point that moves (`CurveLabels`): it goes with its point.

The place of such a label is an offset from its point, found when the scene is built, on numbers, from
where the values the point follows are taken:
- wherever the point comes to rest while its label is on screen (`_rests`: the moments the film has, by the
  solved frames of the moves), the label stands as `beside` would have it, clear of everything drawn then;
- on the way it keeps off the curve its point runs along, and off the rest where it can. Where it has to
  change sides, between two rests, it goes round its point and passes the curve quickly.
Along one value the offset is a function of it (`_along_its_way`), so the picture at a value is the same
whenever and however the value gets there. A point that follows several keeps one offset. The labels
read the offset from stores, as the other labels read their places.

What is drawn is measured once for all the values looked at (`_Film`).
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from functools import cached_property
from itertools import product

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.values import fold

from .beside import CLOSER, FAR, OPEN, SPACING, Mark, NoPlace, Point, _around, _clear, _Places, _within, to_curve
from .ink import Reads, Unread, _base, mark_of

GRID = 65           # values looked at along the way of one
TOUCH = .02         # units: nearer than this, two things touch
BY = 3.             # what it costs a label at rest to have something go by over it
EDGE = 1e-6         # frames: a solved time this near a frame is on it
TURNS = .3          # what a label pays for each unit it goes about its point
PARTS = np.linspace(0., 1., 257)  # of a move, at which a value is read
STEP = .15, .3, .6, math.inf  # units it may go from one of the values to the next: more where that is not enough
OWN, OTHER, OUT = 10., 3., 6.  # and for the whole of the way on its own curve, on another thing, outside


class Follow:
    """What the label of a point that follows a value is placed by: the point, and the store of its offset."""

    def __init__(self, at, by=None):
        self.at = tuple(map(fold, at))
        self.by = Tracker(label="place") if by is None else by

    def place(self) -> tuple:
        return tuple(a + self.by.read("value", k) for k, a in enumerate(self.at))


def followed(plan, reads: Reads) -> list:
    """The values that move any of the labelled points."""
    found = {}
    for follow in plan.follow.values():
        for key in reads.followed(follow.at):
            low, high = reads.span(key)
            if high - low > 1e-9:
                found[id(key[0]), key[1], key[2]] = key
    return list(found.values())


# -- when ------------------------------------------------------------------------------------

@dataclass
class _Move:
    """A value on its way from one rest to the next, from a time to a time, in frames and parts of one; `way` is
    what it is at even steps."""

    start: float
    end: float
    way: np.ndarray


class _Track:
    """What a property of a node does in the film, all of its components: the numbers it starts at and its clips, worked
    out one after another as far as they are asked for (`upto`). `made` are the tracks there are: a clip may read other
    values on its way (`b.animate.set_value(a.value)`)."""

    def __init__(self, compiler, reads: Reads, node, prop, made: dict):
        self._compiler, self._reads, self._node, self._prop, self._made = compiler, reads, node, prop, made
        self.n = getattr(type(node), prop).components
        self.first = [self._number(_base(node, prop, j)) for j in range(self.n)]
        self.clips, self.legs = [], []  # each clip's start, end and way of each component, and its moves by component
        self.sure = [[True] * self.n]  # whether the times of the first so many, of each component, are known and in turn
        self._last, self._busy = [-math.inf] * self.n, False

    def _number(self, v) -> float:
        got = self._reads.over([v]).ravel()
        if np.ptp(got) > 1e-9:
            raise Unread("a value it follows is another value until it is moved by itself, so where it moves from is not "
                         "known. Give it a number to start at")
        return float(got[0])

    def upto(self, count: int) -> None:
        while len(self.clips) < count:
            if self._busy:
                raise Unread("a value it follows is worked out from itself")
            self._busy = True
            try:
                self._add(self._node.clips(self._prop)[len(self.clips)])
            finally:
                self._busy = False

    def _add(self, clip) -> None:
        compiler, reads, node, prop, n = self._compiler, self._reads, self._node, self._prop, self.n
        if clip.additive or clip.kind not in ("tween", "progress"):
            raise Unread("the value it follows is moved by steps, which are not known before the scene plays")
        now = [float(way[-1]) for way in self.clips[-1][2]] if self.clips else self.first
        item = reads._items.get(id(clip.interval))
        start, end = frame_of(compiler, item, "start"), frame_of(compiler, item, "end")
        then = reads.at_start(node, prop, now, clip, start)  # what the clip reads as it starts
        if clip.kind == "tween":
            rate = PARTS if clip.rate is None else reads.over([clip.rate], PARTS).reshape(-1, len(PARTS))[0]
            starts = now if not isinstance(clip.start, tuple) else [self._number(v) for v in then(clip.start[:n])]
            ways = [a + rate * (self._number(b) - a) for a, b in zip(starts, then(clip.end[:n]))]
        else:
            exprs = then(clip.expr[:n])
            starts = np.array(now).reshape(n, 1, 1)
            held = {(id(node), prop, j): starts[j] for j in range(n)}
            for other in reads.followed(exprs):
                if (name := (id(other[0]), other[1], other[2])) not in held:
                    its = _route(compiler, reads, other, self._made)
                    if not its.known or math.isnan(start + end):
                        raise Unread("a value it follows moves to where another value is then, at a time that is not known "
                                     "before the scene plays")
                    held[name] = np.array([[its.at(f) for f in start + (end - start) * PARTS]])
            ways = [reads.over([e], PARTS[None, :], starts, held).reshape(-1, len(PARTS))[0] for e in exprs]
        legs, sure = [_legs(way, start, end) for way in ways], []
        for k, moves in enumerate(legs):
            known = self.sure[-1][k]
            for m in moves:
                known = known and not math.isnan(m.start + m.end) and self._last[k] <= m.start + EDGE
                self._last[k] = m.end
            sure.append(known)
        self.clips.append((start, end, ways))
        self.legs.append(legs)
        self.sure.append(sure)


class _Route:
    """What a value does in the film, or as far as the first `count` clips of it go: the number it starts at, and its
    moves in turn. `known` says whether their order is."""

    def __init__(self, track: _Track, k: int, count: int):
        self._track, self._k, self._count = track, k, count
        self.first, self.known = track.first[k], track.sure[count][k]

    @cached_property
    def moves(self) -> list:
        return [m for legs in self._track.legs[:self._count] for m in legs[self._k]]

    def at(self, frame: float) -> float:
        for start, end, ways in reversed(self._track.clips[:self._count]):
            if frame > start or frame >= end:
                way = ways[self._k]
                return float(way[-1] if frame >= end else np.interp((frame - start) / (end - start), PARTS, way))
        return self.first

    def along(self, frames: np.ndarray) -> np.ndarray:
        """`at` of each of `frames`."""
        if len(frames) == 1:
            return np.array([self.at(float(frames[0]))])
        now = np.full(len(frames), self.first)
        for start, end, ways in self._track.clips[:self._count]:
            on, way = (frames > start) | (frames >= end), ways[self._k]
            now[on] = np.where(frames[on] >= end, way[-1], np.interp((frames[on] - start) / max(end - start, 1e-9), PARTS, way))
        return now

    def stops(self, spans) -> list[float]:
        """The numbers it rests at in `spans` of frames, or at any time where their order is not known."""
        values = [self.first, *(float(m.way[-1]) for m in self.moves)]
        if not self.known:
            return values
        since, until = [-math.inf, *(m.end for m in self.moves)], [*(m.start for m in self.moves), math.inf]
        return [v for v, a, b in zip(values, since, until) if together([(a, b)], spans)]

    def passes(self, spans) -> list[float]:
        """The ends of each of its moves in `spans`, and as far as it goes past them (`there_and_back`)."""
        out = []
        for m in self.moves:
            if not self.known or any(m.start < b and m.end > a for a, b in spans):
                ends, slack = sorted((float(m.way[0]), float(m.way[-1]))), 1e-9 * np.ptp(m.way)
                low, high = float(m.way.min()), float(m.way.max())
                out += [low if low < ends[0] - slack else ends[0], high if high > ends[1] + slack else ends[1]]
        return out


def _route(compiler, reads: Reads, key, made: dict, count: int | None = None) -> _Route:
    node, prop, k = key
    if (track := made.get((id(node), prop))) is None:
        track = made[id(node), prop] = _Track(compiler, reads, node, prop, made)
    count = len(node.clips(prop)) if count is None else count
    track.upto(count)
    return _Route(track, k, count)


def _legs(way: np.ndarray, start: float, end: float) -> list[_Move]:
    """A move, or several where the value stays for a while on the way: at the far end of a
    `there_and_back_with_pause`, or before and after its own part of a `LaggedStart`."""
    n = len(way) - 1
    stays = np.concatenate([[0], np.abs(np.diff(way)) <= 1e-9 * np.ptp(way), [0]]).astype(int)
    out, at = [], 0
    for a, b in [*np.flatnonzero(np.diff(stays)).reshape(-1, 2), (n, n)]:
        if b - a < 4 and a < n:
            continue
        if a > at:
            out.append(_Move(start + (end - start) * at / n, start + (end - start) * a / n, way[at:a + 1]))
        at = b
    return out


def frame_of(compiler, item, at: str) -> float:
    """The solved frame of an animation's "start" or "end", nan where it is not known."""
    try:
        return math.nan if item is None else float(compiler.solved_frame(item, at))
    except (DiagnosticError, NotImplementedError, RuntimeError, ValueError):
        return math.nan


def together(a, b) -> bool:
    """Whether a span of frames of `a` meets one of `b`; one frame alone is a span too."""
    return any(p[0] < max(q[1], q[0] + .5) and q[0] < max(p[1], p[0] + .5) for p in a for q in b)


def _rests(routes, own, spans) -> tuple[dict[tuple, list], dict[tuple, tuple]]:
    """The values, one for each of `routes`, at every moment of the film at which none of those `own`
    moves and the label shows (`spans` of frames), as another value comes to rest or it does; and the
    frames that is so for. The label is to be clear at each. Then, for the moments at which another value is
    on its way, the values with that one where it goes: what it moves only goes by."""
    if not all(r.known for r in routes):  # any may meet any
        return dict.fromkeys(product(*(r.stops(spans) for r in routes)), [(-math.inf, math.inf)]), {}
    ends, out, by = sorted({math.ceil(m.end - EDGE) for r in routes for m in r.moves}), {}, {}  # the frames it is there
    for on, off in spans:
        for t in [on, *(f for f in ends if on < f < off)]:
            leaves = min((m.start for n in own for m in routes[n].moves if m.end > t + EDGE), default=math.inf)
            if leaves < t - EDGE or leaves <= t + EDGE and t == on:
                continue
            until = min(leaves, off, *(f for f in ends if f > t))
            row = tuple(r.at(t) for r in routes)
            out.setdefault(row, []).append((t, until))
            goes = [next((float(m.way[-1]) for m in r.moves if m.start < t - EDGE and m.end > t + EDGE), v)
                    for r, v in zip(routes, row)]
            by.setdefault(row, []).append(tuple(goes))
    return out, {row: goes[0] for row, goes in by.items() if row not in goes}


# -- what is drawn ---------------------------------------------------------------------------

class _Rows(Reads):
    """`reads` with some values held at a row of numbers each, for all rows at once."""

    class Mixed(Exception):
        """It follows another value too."""

    def __init__(self, reads: Reads, held: dict):
        self.__dict__.update(reads.__dict__)
        self._others, self._held = reads._now, held

    def followed(self, exprs) -> list:
        if any((id(node), prop, k) not in self._held for node, prop, k in super().followed(exprs)):
            raise _Rows.Mixed
        return []

    def over(self, exprs, along=None, starts=(), held=None, counts=None) -> np.ndarray:
        lead = [1] * (1 if along is None else np.ndim(along))
        self._now = {**self._others, **{key: v.reshape(-1, *lead) for key, v in self._held.items()}}
        return super().over(exprs, along, starts, held, counts)

    def swept(self, exprs, along=None, room=None) -> tuple[np.ndarray, float]:
        got = self.over(exprs, along)
        return got.reshape(len(got), -1, 2), 0.


class _Row(Reads):
    """The same for one row. What was measured for all is taken from there, what follows none of them is
    measured once, and what they only shift is measured once and shifted."""

    def __init__(self, film: _Film, row: int):
        self.__dict__.update(film.reads.__dict__)
        self._film, self._row, self._hit, self._many = film, row, False, False
        self._now = {**film.reads._now, **{key: float(v[row]) for key, v in film.held.items()}}

    def followed(self, exprs) -> list:
        found = super().followed(exprs)
        left = [(node, prop, k) for node, prop, k in found if (id(node), prop, k) not in self._film.held]
        self._hit |= len(left) < len(found)
        return left

    def rows(self, key, make):
        kept = self._film.kept
        if key not in kept:
            try:
                kept[key] = make(self._film.all)
            except _Rows.Mixed:
                kept[key] = None
        if kept[key] is None:
            return make(self)
        arrays, more = kept[key]
        self._many |= any(len(a) > 1 for a in arrays)
        return [a[min(self._row, len(a) - 1)][None] for a in arrays], more

    def once(self, key, make):
        kept = self._film.once
        if key in kept:
            return kept[key]
        self._hit = self._many = False
        got = make()
        if not (self._hit or self._many):
            kept[key] = got
        return got

    def mark(self, key, name: str, parts, room) -> Mark:
        kept = self._film.once
        if key not in kept:
            kept[key] = self._sorted(parts, room)
        still, shifts, which, rest = kept[key]
        by = shifts[:, min(self._row, shifts.shape[1] - 1)]
        points, boxes = still.points + by[which[0]], still.boxes + np.tile(by[which[1]], 2)
        fills, reach = [f + by[n] for f, n in zip(still.fills, which[2])], still.reach
        if rest:
            more = mark_of(name, rest, self, room)
            points, boxes = np.concatenate([points, more.points]), np.concatenate([boxes, more.boxes])
            fills, reach = fills + more.fills, max(reach, more.reach)
        return Mark(name, points, reach, fills, boxes)

    def _sorted(self, parts, room) -> tuple:
        """The parts that no value changes but by a shift: one mark of them as they are in the first row,
        their shifts in each, `(parts, rows, 2)`, and which of them each point, box and outline is of; and
        the parts that are left."""
        from palladion.plot.functions import ParametricFunction

        marks, shifts, rest, first = [], [], [], _Row(self._film, 0)
        for part in parts:
            first._hit = first._many = False
            mark, by = mark_of("", [part], first, room), np.zeros((1, 2))
            if first._many:  # (the room says where the poles of a curve are: it is measured in each row)
                by = None if isinstance(part, ParametricFunction) else _shift(self._film.kept[part][0])
            if first._hit or by is None:
                rest.append(part)
                continue
            if first._many:  # whole: what is outside in the first row may come in
                mark = mark_of("", [part], first, (-math.inf, -math.inf, math.inf, math.inf))
            marks.append(mark), shifts.append(by)
        rows = max(map(len, shifts), default=1)
        which = [np.repeat(np.arange(len(marks)), [len(of(m)) for m in marks]).astype(int) for of in (
            lambda m: m.points, lambda m: m.boxes, lambda m: m.fills)]
        still = Mark("", np.concatenate([np.zeros((0, 2)), *(m.points for m in marks)]), max((m.reach for m in marks), default=0.),
                     [f for m in marks for f in m.fills], np.concatenate([np.zeros((0, 4)), *(m.boxes for m in marks)]))
        return still, np.array([np.broadcast_to(by, (rows, 2)) for by in shifts]).reshape(-1, rows, 2), which, rest


def _shift(arrays) -> np.ndarray | None:
    """How far a part is shifted in each row from where it is in the first; None where it is more than a shift."""
    rows, by = max(map(len, arrays)), None
    for a in arrays:
        at = np.flatnonzero(np.isfinite(a).all(axis=(0, 2)))
        if not a.shape[1]:
            continue
        if len(a) < rows or not len(at):
            return None
        by = a[:, at[0]] - a[0, at[0]] if by is None else by
        off = a - a[0] - by[:, None]
        if (np.isfinite(a) != np.isfinite(a[0])).any() or np.abs(off[np.isfinite(off)]).max() > 1e-9:
            return None
    return by


class _Instant:
    """What is drawn at one row of the values."""

    def __init__(self, curves: list, marks: list[Mark], room: tuple):
        self.curves, self.marks, self.room, self._boxes = curves, marks, room, None

    def touched(self, at, half, than: float) -> np.ndarray:
        """Which of the boxes (middles `at`, half sizes `half`) are nearer than this to each thing drawn,
        `(boxes, things)`: the curves in their order, then the marks."""
        if self._boxes is None:  # each point is a box of no size
            things = [*(Mark("", np.concatenate(c.runs), c.reach) for c in self.curves), *self.marks]
            sizes = [len(t.points) for t in things], [len(t.boxes) for t in things]
            points, boxes = np.concatenate([t.points for t in things]), np.concatenate([t.boxes for t in things])
            which = np.concatenate([np.repeat(np.arange(len(things)), n) for n in sizes])
            self._boxes = (np.concatenate([points, (boxes[:, :2] + boxes[:, 2:]) / 2]),
                           np.concatenate([np.zeros_like(points), (boxes[:, 2:] - boxes[:, :2]) / 2]),
                           np.concatenate([np.repeat([t.reach for t in things], sizes[0]), np.zeros(len(boxes))]), which)
            self._fills = [(n, f, f.min(axis=0), f.max(axis=0)) for n, t in enumerate(things) for f in t.fills]
        middles, halves, reach, which = self._boxes
        low, high = at.min(axis=0) - half - than, at.max(axis=0) + half + than
        far = halves + reach[:, None]
        near = np.flatnonzero(((middles + far >= low) & (middles - far <= high)).all(axis=1))
        off = np.maximum(np.abs(middles[near] - at[:, None]) - halves[near] - half, 0.)
        hit = np.sqrt((off * off).sum(axis=2)) - reach[near] < than
        out = np.zeros((len(at), len(self.curves) + len(self.marks)), dtype=bool)
        for n in np.unique(which[near]):
            out[:, n] = hit[:, which[near] == n].any(axis=1)
        for n, outline, least, most in self._fills:
            if (most >= low).all() and (least <= high).all():
                out[:, n] |= _within(at, outline)
        return out


def _alike(a: list, b: list) -> bool:
    return len(a) == len(b) and all(p.shape == q.shape and np.allclose(p, q, rtol=0., atol=1e-6, equal_nan=True)
                                    for p, q in zip(a, b))


class _Film:
    """What is drawn at each of `rows`, numbers for `keys`, the values the points follow. Each part is
    measured once, for all rows (`_Rows`), and an instant is put together from that (`_Row`)."""

    def __init__(self, plan, compiler, reads: Reads, keys, rows, spans, on_screen):
        self.plan, self.reads, self.keys, self.index = plan, reads, keys, {row: n for n, row in enumerate(rows)}
        self.held = {(id(node), prop, k): v for (node, prop, k), v in zip(keys, np.array(rows, dtype=float).T)}
        self.all, self.kept, self.once, self.instants = _Rows(reads, self.held), {}, {}, {}
        self.offsets = {}  # of the labels already placed: the offset from its point at a row
        self._spans = {id(label): span for label, span in zip(plan.labels, spans)}
        self._on_screen = lambda mob: on_screen(compiler, mob)
        self._seen = [None if (much := getattr(plan._mark(k), "_plot_opacity", None)) is None or k not in plan.follow
                      else self._opacity(much) for k in range(len(plan.labels))]

    def _opacity(self, much) -> np.ndarray | None:
        try:
            return self.all.over([much]).ravel()
        except _Rows.Mixed:
            return None

    def __getitem__(self, row) -> _Instant:
        if row not in self.instants:
            self.instants[row] = _Instant(*self.plan._look(_Row(self, self.index[row])))
        return self.instants[row]

    def seen(self, k: int, row) -> bool:
        """Whether point `k` is inside the live plot it is on."""
        much = self._seen[k]
        return much is None or much[min(self.index[row], len(much) - 1)] > 1e-6

    def shows(self, mob, frames) -> bool:
        """Whether `mob` may be on screen at some of `frames`, spans of them."""
        if id(mob) not in self._spans:
            self._spans[id(mob)] = self._on_screen(mob)
        return together(self._spans[id(mob)], frames)

    def stays(self, row, goes) -> list[bool]:
        """Which of the curves, then the marks, of a row are where they are at the row `goes`."""
        i = self[row]
        if goes is None:
            return [True] * (len(i.curves) + len(i.marks))
        there = self[goes]
        return [*(_alike([*a.runs], [*b.runs]) for a, b in zip(i.curves, there.curves)),
                *(_alike([a.points, a.boxes, *a.fills], [b.points, b.boxes, *b.fills]) for a, b in zip(i.marks, there.marks))]

    def around(self, k: int, row, frames, goes=None) -> tuple[list[Point], list[Mark]]:
        """What label `k` keeps off at a row, at `frames`, beside what is named: the other points whose names
        show then, and the marks of the rest that shows, those names among it. Without what is elsewhere at the
        row `goes`, if one is given: that goes by."""
        i, plan = self[row], self.plan
        stays = self.stays(row, goes)
        points, marks = [], [m for n, (m, mob) in enumerate(zip(i.marks[len(i.marks) - len(plan.drawn):], plan.drawn),
                                                            len(i.curves) + len(i.marks) - len(plan.drawn))
                             if stays[n] and self.shows(mob, frames)]
        for j, c in enumerate(i.curves):
            if j == k or not isinstance(c, Point) or not self.seen(j, row) or not stays[j]:
                continue
            if self.shows(plan.labels[j], frames):
                points.append(c)
                if j in self.offsets:
                    marks.append(_box_mark(plan, j, c.at + self.offsets[j](row)))
            elif plan._mark(j) is plan.curves[j] and self.shows(plan.curves[j], frames) and not (
                    isinstance(own := i.curves[k], Point) and np.hypot(*(c.at - own.at)) + c.reach <= own.reach + TOUCH):
                marks.append(Mark(c.name, c.at[None], c.reach))  # a dot that is not named, and not under this one
        return points, marks


# -- the places ------------------------------------------------------------------------------

def place(plan, compiler, reads: Reads, keys, who, spans, on_screen) -> tuple[list, float]:
    """Finds every place of a plan with a point that moves: the middles of the labels that stay, None for
    those that go, whose offsets are stored; and the scale of the ones that stay. `spans` are those of the
    frames each label shows in, and `on_screen(compiler, mob)` those of another object."""
    if len(keys) > 3:
        raise ValueError(f"{who}: the points follow {len(keys)} values at once: label them apart, a CurveLabels for each")
    made = {}
    routes = [_route(compiler, reads, key, made) for key in keys]
    movers = [k for k, f in plan.follow.items() if np.ptp(reads.over(list(f.at)).reshape(-1, 2), axis=0).max() > 1e-6]
    still = [k for k in range(len(plan.labels)) if k not in movers]
    rests, passed, walks, rows = {}, {}, {}, {}
    for k in range(len(plan.labels)):
        mine = {(id(node), prop, c) for node, prop, c in reads.followed(plan.follow[k].at)} if k in movers else ()
        own = [n for n, (node, prop, c) in enumerate(keys) if (id(node), prop, c) in mine]
        rests[k], passed[k] = _rests(routes, own, spans[k])
        if k in movers and len(rests[k]) > 40:
            raise ValueError(f"{who}: the points come to rest at {len(rests[k])} places while their labels show: label them "
                             "in parts, and fade each out before the next")
        first = next(iter(rests[k]), None) or tuple(r.at(spans[k][0][0] if spans[k] else -math.inf) for r in routes)
        if len(own) == 1 and (passes := routes[own[0]].passes(spans[k])):
            n, ends = own[0], [*(row[own[0]] for row in rests[k]), *passes]
            walks[k] = n, [(*first[:n], float(v), *first[n + 1:]) for v in np.linspace(min(ends), max(ends), GRID)]
        elif not rests[k]:  # on the way all the time it shows: where it comes on, and where it goes
            rests[k] = {tuple(r.at(f) for r in routes): [(f, f)] for span in spans[k] for f in span}
        rows |= dict.fromkeys([first, *rests[k], *passed[k].values(), *(walks[k][1] if k in walks else ())])
    film, ways = _Film(plan, compiler, reads, keys, list(rows), spans, on_screen), []  # where each label and its point go
    for k in movers:
        at_rest = {row: frames for row, frames in rests[k].items() if film.seen(k, row)}
        for goes in ({}, passed[k]):  # off what goes by while it rests, or as far off that as it can
            try:
                tries, costs = _clear_at_rest(film, k, at_rest, goes)
                if k in walks:
                    ways += [(k, way) for way in _along_its_way(film, k, *walks[k], at_rest, tries, costs)]
                else:
                    _one_offset(film, k, tries, costs)
                break
            except NoPlace:
                if goes or not passed[k]:
                    raise
    places, scale = [None] * len(plan.labels), 1.
    if still:
        curves, marks, room = plan._look(reads, drawn=False)
        curves, by = [curves[k] for k in still], []
        for k in still:
            by.append([])
            for row, frames in rests[k].items():
                points, more = film.around(k, row, frames, passed[k].get(row))
                by[-1] += [*more, *(Mark(p.name, p.at[None], p.reach) for p in points)]
        passing = [[way for j, way in ways if together(spans[j], spans[k])] for k in still]
        try:  # off all that goes by, or off where it rests
            got, scale = plan._choose(curves, marks, room, who, still, [a + b for a, b in zip(by, passing)])
        except ValueError:
            got, scale = plan._choose(curves, marks, room, who, still, by)
        for k, at in zip(still, got):
            places[k] = at
    return places, scale


def _box_mark(plan, k, at) -> Mark:
    """The label `k` with its middle at each of `at`."""
    from .columns import _named

    at, half = np.reshape(at, (-1, 2)), np.array(plan.sizes[k]) / 2
    return Mark(_named(plan.labels[k]), boxes=np.hstack([at - half, at + half]))


def _clear_at_rest(film: _Film, k: int, rests, goes) -> tuple[_Places, np.ndarray]:
    """Offsets of label `k` from its point to try, and what each costs at each rest, `(rests, offsets)`:
    infinite where it is not clear there. At the rests in `goes`, what is elsewhere at the row that has only costs."""
    plan = film.plan
    half, wish, reach = np.array(plan.sizes[k]) / 2, plan.wishes[k], film[next(iter(film.index))].curves[k].reach
    pictures = []
    for row, frames in rests.items():
        i, all_of_it = film[row], []
        for there in dict.fromkeys((goes.get(row), None)):
            (points, marks), stays = film.around(k, row, frames, there), film.stays(row, there)
            named = [c for j, c in enumerate(i.curves) if not isinstance(c, Point) and stays[j]]
            fixed = [m for m, s in zip(i.marks[:len(i.marks) - len(plan.drawn)], stays[len(i.curves):]) if s]
            all_of_it.append(([i.curves[k], *named, *points], [*fixed, *marks]))
        pictures.append((row, i, all_of_it))
    for level, (share, nearer) in enumerate(CLOSER):
        buff = plan.buff * share
        point = Point("", [np.zeros((1, 2))], reach)
        tries = _around(point, half, buff, [plan.buff * f for f in FAR] if level == len(CLOSER) - 1 else ())
        tries = tries.keep(np.arange(len(tries.at)) % 2 == 0)
        own = to_curve(tries.at, half, point)
        tries.at = tries.at + tries.out * (buff + tries.extra - own)[:, None]  # a corner comes nearer
        costs, blocks = np.full((len(rests), len(tries.at)), math.inf), None
        for n, (row, i, (now, *more)) in enumerate(pictures):
            spot = i.curves[k].at

            def clear(curves, marks):
                here = _Places(spot + tries.at, np.tile(spot, (len(tries.at), 1)), tries.out, np.arange(len(tries.at)) * 1.,
                               tries.above, tries.extra, tries.cost)
                if wish.side is not None:
                    here = here.keep(here.out @ np.asarray(wish.side, dtype=float)[:2] > .5)
                return _clear(here, 0, curves, half, i.room, marks, buff, nearer)

            left, near, found = clear(*now)
            if not len(left.at):
                blocks = [(name, c) for name, c in found.most_common() if c]
                at = ", ".join(f"{v:.4g}" for v in row)
                when = f"where the value it follows is {at}" if len(row) == 1 else f"where the values are {at}"
                break
            costs[n, left.along.astype(int)] = left.cost + 1. - np.minimum(near, OPEN) / OPEN + 2. * left.extra
            for all_of_it in more:
                costs[n] += np.where(np.isin(np.arange(len(tries.at)), clear(*all_of_it)[0].along.astype(int)), 0., BY)
        if blocks is None:
            return tries, costs
    raise NoPlace(k, blocks, when=when)


def _one_offset(film: _Film, k: int, tries: _Places, costs) -> None:
    """The offset that is clear at every rest and costs least."""
    total = costs.sum(axis=0) if len(costs) else tries.cost
    if not np.isfinite(total).any():
        raise NoPlace(k, [], why="its point follows more than one value, so the label keeps to one side of it, and no side is "
                      "clear wherever it comes to rest. Label the parts of its way apart, each in a CurveLabels of its own "
                      "that fades out before the next")
    by = tries.at[int(np.argmin(total))]
    film.offsets[k] = lambda row: by
    film.plan.follow[k].by.value = tuple(map(float, by + film.plan.off[k]))


def _along_its_way(film: _Film, k: int, own: int, walk, rests, tries, costs) -> list[Mark]:
    """The offset as a function of the one value the point follows, over the rows of `walk`: of those clear
    at each rest, and between them, the way round the point that costs least. Gives all that the label and
    its point pass."""
    plan, rows, walk = film.plan, walk, [film[row] for row in walk]
    half, grid, count = np.array(plan.sizes[k]) / 2, np.array([row[own] for row in rows]), len(tries.at)
    low, high, step = grid[0], grid[-1], grid[1] - grid[0]
    price = np.zeros((GRID, count))
    rides = np.all([i.touched(i.curves[k].at[None], np.zeros(2), SPACING)[0] for i in walk], axis=0)  # is on all the way
    for n, i in enumerate(walk):
        if not film.seen(k, rows[n]):
            continue
        at = i.curves[k].at + tries.at
        out = np.any((at - half < np.array(i.room[:2])) | (at + half > np.array(i.room[2:])), axis=1)
        price[n] = OUT * out + .3 * tries.cost + tries.extra
        touched = i.touched(at, half, TOUCH)
        for j in np.flatnonzero(touched.any(axis=0)):
            if j != k:
                price[n] += np.where(touched[:, j], OWN if rides[j] else OTHER, 0.)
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
        raise NoPlace(k, [], why="it comes to rest at places so near each other that the label cannot change sides between "
                      "them, and no side is clear at both")
    picked = [int(np.argmin(total))]
    for n in range(GRID - 1, 0, -1):
        picked.append(int(came[n][picked[-1]]))
    by = tries.at[picked[::-1]].copy()
    for _ in range(12):  # rounded off between the rests
        smooth = by.copy()
        smooth[1:-1] = .5 * by[1:-1] + .25 * (by[:-2] + by[2:])
        by = np.where(held[:, None], by, smooth)
    film.offsets[k] = lambda row: np.array([np.interp(row[own], grid, by[:, c]) for c in (0, 1)])
    (node, prop, c), store = film.keys[own], plan.follow[k].by
    table = X.SampledTable(low, high, by + plan.off[k])
    store.value = tuple(X.sampled(table, node.read(prop, c), i) for i in (0, 1))
    spots = np.array([i.curves[k].at for i in walk])
    return [_box_mark(plan, k, spots + by), Mark(walk[0].curves[k].name, spots, walk[0].curves[k].reach)]


__all__ = ["Follow", "followed", "frame_of", "place", "together"]
