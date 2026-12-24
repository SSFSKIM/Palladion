"""When the labels of a `LabelColumn` change places, because their marks do.

The marks' levels at each frame of the film are numbers once its moves are solved (`moving_points._Route`), so
the frames at which their order changes are found at the build. Each turn then takes `SWAP` seconds about its
frame, in which the labels go from their places in the one order to those in the next: both are worked out at
every instant, so nothing jumps, and turns that come together add up (`weights`). At any instant few orders
have a share of the places; those that never have one at once share the stores of one `Layer`.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.core import PLACING, Flex, Grid
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import Expr
from palladion.mobject.handle import Mobject
from palladion.mobject.plain_reads import Off
from palladion.theme.constants import DL, DR, UL, UR

from .ink import Reads, Unread, _base
from .moving_points import _route, frame_of

SWAP, LEAST = .5, .1  # seconds a turn takes, and that it takes at the least where many come at once
JOINED = 1.           # seconds: the longest that turns which come at once may take as one
LAYERS = 3            # orders that may have a share of the places at one instant, before turns are joined or shortened
SHAPE = "geometry", "trim_start", "trim_end", "dash_offset"


@dataclass
class Turn:
    """`order` holds from here on: the labels go to it from `start` to `end`, in seconds."""

    order: list
    start: float
    end: float


# -- where the marks are ------------------------------------------------------------------------------

class _Ways(Reads):
    """The levels of marks at frames of the film. Raises `Unread` where one is not known before the film is drawn.
    `before`, a clip and the frame it starts at, is where only what is moved ahead of it counts."""

    def __init__(self, compiler, reads: Reads, axis: int, marks: list):
        self.__dict__.update(reads.__dict__)
        self.axis, self.made, self.frames, self.before = axis, {}, np.zeros(1), None
        self.outlines = {id(h.node): h for m in marks if isinstance(m.mark, Mobject) for h in m.mark.get_family()
                         if h.node is not None}
        self.starts, self.boxes = {}, {}

    def route(self, key):
        count, before = None, self.before
        if before is not None:
            clips = key[0].clips(key[1])
            count = next((i for i, c in enumerate(clips) if not (self._start(c) < before[1] or self._in_turn(c, before[0]))),
                         len(clips))
        try:
            self.before = None  # each of its clips has its own
            route = _route(self._compiler, self, key, self.made, count)
        finally:
            self.before = before
        if not route.known:
            raise Unread("a value it follows moves at times that are not known")
        return route

    def _start(self, clip) -> float:
        key = id(clip.interval)
        if key not in self.starts:
            self.starts[key] = frame_of(self._compiler, self._items.get(key), "start")
        return self.starts[key]

    def along(self, exprs, frames) -> np.ndarray:
        """`exprs` at `frames`, `(frames, exprs)`."""
        held = {(id(n), prop, k): self.route((n, prop, k)).along(frames) for n, prop, k in self.followed(exprs)}
        return self.over(list(exprs), frames, held=held)[0]

    def property(self, node, prop: str, frames) -> np.ndarray:
        n = getattr(type(node), prop).components
        if node.clips(prop):
            return np.stack([self.route((node, prop, k)).along(frames) for k in range(n)], axis=-1)
        return self.along([_base(node, prop, k) for k in range(n)], frames)

    def levels(self, mark) -> np.ndarray:
        if not isinstance(mark.mark, Mobject):
            return self.along([mark.live[0]], self.frames)[:, 0]
        if mark.reads is not mark.live:  # nothing moves it but the values it is placed by
            return self.along([mark.reads[0]], self.frames)[:, 0]
        mob = mark.mark
        nodes = [mob.node] if mob.node is not None else [m.node for m in mob._carriers()]
        if any(hasattr(type(n), prop) and n.clips(prop) for n in nodes for prop in SHAPE):
            raise Unread("its shape changes")
        with Off():
            at = self._first(mob.get_center()[:2])
        ways = [self._out(n, self._into(n, at), self.frames) for n in nodes]
        if not ways or any(np.abs(w - ways[0]).max() > 1e-6 for w in ways):
            raise Unread("its parts move apart")
        return ways[0][:, self.axis]

    def _first(self, exprs) -> np.ndarray:
        """Numbers, or values at the first frame."""
        exprs = list(exprs)
        return self.along(exprs, np.zeros(1))[0] if any(isinstance(v, Expr) for v in exprs) else np.array(exprs, dtype=float)

    def _into(self, node, at) -> np.ndarray:
        """The point `at` of the scene in the coordinates of `node`, where its author put that."""
        for n in reversed(_chain(node)):
            linear, by = _placing([self._first(_base(n, p, k) for k in range(getattr(type(n), p).components))[None]
                                   for p in PLACING])
            at = np.linalg.solve(linear[0], at - by[0])
        return at

    def _out(self, node, points, frames, own=None) -> np.ndarray:
        """Where a point, or one for each frame, of `node` is in the scene. `own` are values of its own properties."""
        at = np.broadcast_to(points, (len(frames), 2))
        for n in _chain(node):
            linear, by = _placing([own[p] if own is not None and n is node and p in own else self.property(n, p, frames)
                                   for p in PLACING])
            at = np.einsum("fij,fj->fi", np.broadcast_to(linear, (len(at), 2, 2)), at) + by
        return at

    def at_start(self, node, prop, now, clip, frame):
        """The boxes of the marks, and what else a move reads as it starts (`Node.read_box(captured=True)`)."""
        frames, own, since = np.array([frame]), {prop: np.array([now])}, (id(clip.interval), frame)

        def box(of, anchors: bool) -> list:
            mob = self.outlines.get(id(of))
            if mob is None or of.children or any(hasattr(type(of), prop) and of.clips(prop) for prop in SHAPE):
                raise Unread("it moves by where another object is")
            if hasattr(mob, "_local_points"):
                points = np.asarray(mob._local_points(anchors), dtype=float)[:, :2]
            else:  # type, by the corners of its box
                with Off():
                    points = np.array([self._into(of, self._first(mob.get_corner(d)[:2])) for d in (UL, UR, DL, DR)])
            at = self._out(of, points, np.repeat(frames, len(points)), own if of is node else None)
            return [*at.min(axis=0), 0., *at.max(axis=0), 0.]

        def number(e):
            t = e.owner if e.op == X.Op.Read else None
            if t is None or not t.captured:
                return None
            if math.isnan(frame):
                raise Unread("it moves by where it is at a time that is not known")
            before, self.before = self.before, (clip, frame)
            try:
                if t.channel == "property":
                    p = t.node.property_names()[t.property]
                    return now[t.component] if t.node is node and p == prop else float(
                        self.property(t.node, p, frames)[0, t.component])
                if t.channel not in ("anchor_box", "points_box"):
                    raise Unread("it moves by the ink of an object")
                key = id(t.node), t.channel, *(since if t.node is not node else (id(clip),))
                if key not in self.boxes:
                    self.boxes[key] = box(t.node, t.channel == "anchor_box")
                return float(self.boxes[key][t.component])
            finally:
                self.before = before

        return lambda exprs: X.replace_leaves(tuple(map(X.lift, exprs)), number)


def _chain(node) -> list:
    out = []
    while node is not None:
        if isinstance(node, (Flex, Grid)):
            raise Unread("a layout places it")
        out.append(node)
        node = node.parent
    return out


def _placing(values) -> tuple[np.ndarray, np.ndarray]:
    """The linear part in the plane, `(frames, 2, 2)`, and the place of a node at each frame."""
    by, rotation, angle, skew, scale = values
    if np.abs(rotation[:, :2]).max() > 1e-9:
        raise Unread("it turns in space")
    a = angle[:, 0] + 2 * np.arctan2(rotation[:, 2], rotation[:, 3])
    turn = np.stack([np.stack([np.cos(a), -np.sin(a)], axis=-1), np.stack([np.sin(a), np.cos(a)], axis=-1)], axis=-2)
    turn[..., 1] += skew[:, :1] * turn[..., 0]  # a lean, `x` by `y`, before the turn
    return turn * scale[:, None, :2], by[:, :2]


# -- the turns -------------------------------------------------------------------------------------------

def turns(plan, compiler, reads: Reads, spans, given: list) -> list[Turn]:
    """The order the labels start in and each one after it, of those shown in `spans` of frames. `given` is the
    order for marks that never part. Raises `Unread`."""
    ways = _Ways(compiler, reads, plan.axis, plan.marks)
    for m in plan.marks:  # each asks for the routes it goes by
        ways.levels(m)
    clips = {(start, end) for t in ways.made.values() for start, end, _ in t.clips}
    if not clips:
        return []
    if any(math.isnan(v) for span in clips for v in span):
        raise Unread("a value it follows moves at times that are not known")
    moves = [np.arange(math.floor(start) - 1., math.ceil(end) + 2.) for start, end in clips]
    cuts = {start for start, end in clips if start == end}
    known = [f for span in spans for f in span if math.isfinite(f)]
    frames = np.unique(np.concatenate([*moves, known, [0.]]))
    shown = np.array([any(a <= f <= b for a, b in spans) for f in frames])
    ways.frames = frames = frames[shown]
    if not len(frames):
        return []
    levels = np.round(np.stack([np.broadcast_to(ways.levels(m), frames.shape) for m in plan.marks]), 6)
    second = FLICKS_PER_SECOND / compiler.core.frame  # in frames
    out = [Turn(_first(levels, 0, given), -math.inf, -math.inf)]
    which = np.sign(levels[:, None] - levels[None])  # is above which
    stops = [off / second for _, off in spans]  # no turn goes on past one of these
    for i in 1 + np.flatnonzero((which[..., 1:] != which[..., :-1]).any(axis=(0, 1))):
        now = sorted(out[-1].order, key=lambda k: levels[k, i])  # those level with each other stay as they are
        if now != out[-1].order:
            at = (frames[i] + frames[i - 1]) / 2 / second
            out.append(Turn(now, at, at))
            if any(frames[i - 1] <= off < frames[i] for _, off in spans) or any(frames[i - 1] < cut <= frames[i] for cut in cuts):
                stops.append(at)  # while the labels are away, or as the marks jump
    for turn in out[1:]:
        at = turn.start
        turn.start = max(at - SWAP / 2, *(t for t in stops if t <= at), -math.inf)
        turn.end = min(at + SWAP / 2, *(t for t in stops if t >= at), math.inf)
    return out


def _first(levels, i: int, given: list) -> list:
    """The order at frame `i`, of marks that are level by where they go from there."""
    out = []
    for level in np.unique(levels[given, i]):
        level_with = [k for k in given if levels[k, i] == level]
        apart = np.flatnonzero(np.ptp(levels[level_with, i:], axis=0) > 0) if len(level_with) > 1 else ()
        out += _first(levels, i + int(apart[0]), level_with) if len(apart) else level_with
    return out


@dataclass
class Layer:
    """Orders that are never in force at once: each from one of `times` to the next."""

    turns: list
    times: list


def layers(found: list[Turn]) -> list[Layer]:
    """The turns in as few layers as hold them. Where those would be many, `found` is made shorter: turns that come
    close after one another are one, straight to the last one's order, and all of them are quicker."""
    while True:
        out = []
        for j, turn in enumerate(found):
            ends = found[j + 1].end if j + 1 < len(found) else math.inf
            free = next((layer for layer in out if layer[-1][1] <= turn.start), None)
            if free is None:
                out.append([(j, ends)])
            else:
                free.append((j, ends))
        moving = [t for t in found[1:] if t.end > t.start]
        if len(out) <= LAYERS or max((t.end - t.start for t in moving), default=0.) <= LEAST:
            return [Layer([j for j, _ in layer], [(end + found[j].start) / 2 for (_, end), (j, _) in zip(layer, layer[1:])])
                    for layer in out]
        close = [(b.start + b.end - a.start - a.end, k) for k, (a, b) in enumerate(zip(found, found[1:]))
                 if a.end > a.start > -math.inf and b.end > b.start and b.end - a.start <= JOINED]
        if close:
            _, k = min(close)
            first = found.pop(k)
            found[k].start = first.start
            continue
        for t in moving:
            middle, half = (t.start + t.end) / 2, (t.end - t.start) * .35
            t.start, t.end = middle - half, middle + half


def during(values: list, times: list):
    """The one of `values` that holds at the instant: each to one of `times`, seconds of the scene."""
    out = values[-1]
    for v, t in zip(values[-2::-1], times[::-1]):
        if v is not out and not (not isinstance(v, Expr) and not isinstance(out, Expr) and v == out):
            out = X.where(X.time() < t, v, out)
    return out


def share(found: list[Turn], j: int):
    """How much of the places are those of order `j` at the instant: all of it but about its turns."""
    return _done(found[j]) - (_done(found[j + 1]) if j + 1 < len(found) else 0.)


def _done(turn: Turn):
    if turn.start == -math.inf:
        return 1.
    if turn.start == turn.end:
        return X.where(X.time() < turn.start, 0., 1.)
    u = X.minimum(X.maximum((X.time() - turn.start) / (turn.end - turn.start), 0.), 1.)
    return u * u * (3. - 2. * u)


__all__ = ["Layer", "Turn", "during", "layers", "share", "turns"]
