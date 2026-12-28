"""When each thing of a tree begins and is over, in whole frames, as the compile lays it: the script's walk (`ScriptState.played`) and what the tree
proves (`order.Order`) go by this account.

What a group makes of its members is worked out in one place for both, once for each length a group is given: `Succession.clock`, the frames at which
one member hands over to the next, and `AnimationGroup.branch_frames`, those of what a group plays on intervals of its own. Here the tree round them
is laid: a `Sequential` one after another, a `Parallel` side by side, what is held to a moment there.

An item without an interval of its own, a member of a group that has one clip for all, begins as that group does: what it takes, it takes then. When its
own time starts there is another thing (`When.own`), and so it is in a `Succession` whose members overlap: the next one begins as the one before is
over, on its way already.

What is held to a moment starts there, or as soon as what comes before it is over (`late_cues`)."""

from __future__ import annotations

import math
from collections.abc import Callable
from numbers import Real

from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError

from .animation import _STAND_INS, Animation, Parallel, Sequential, TimePoint, played

_UNLAID = AttributeError, NotImplementedError, TypeError, ValueError  # of a group that the build refuses
#: By how many frames what comes after something that can stretch may come later: so far that it is told from a frame more or less, of which there
#: are a few. It stretches as far as the next thing that is held to a moment, which comes then.
_STRETCH = 10 ** 12


def gone_by(begins: float, over: float, at: float, near: float) -> float:
    """How much of what goes from `begins` to `over` has gone `at` a moment: all of it from the end on, less `near`. What takes no time, a cut, has gone or hasn't."""
    return 1.0 if at >= over - near else max((at - begins) / (over - begins), 0.0) if at > begins else 0.0


class When:
    """The frames after its own begin at which a tree's items begin and are over, each with how many frames later it may be (`math.inf`: nobody knows).
    So much is open where a word is not bound yet, where a length can stretch, where one that is no whole number of frames can go either way, and
    after any of these; then the least is what is said. `begins`: the scene's frame at which the tree begins, or what gives the frames of the play
    before it (None: there is none before it); `before(item)`: the scene's frames of what was played before the tree, by which it may be held too."""

    def __init__(self, tree, core, begins: Callable | int | None = None, before: Callable | None = None):
        self.tree, self.core, self._begins, self._before = tree, core, begins, before
        self._frames: dict[int, tuple] = {}  # id(item) -> (begins, over, how much later it may begin, and be over)
        self._up: dict[int, tuple] = {}  # id(member) -> (the group, as it is played, its index there)
        self._stands: dict[int, tuple] = {}  # as the compile has them (`animation._STAND_INS`)
        self._given: dict[int, object] = {}  # id(what is played for an item) -> the item
        self._all: list = []  # what the ids are of, which a play may hold only while it is taken (`delays.settled`)
        self._held = False  # whether anything is held to a moment
        self._gives = False  # whether something has to give way for what ends at a moment and is as long as it is: the solve says what
        self.on_grid = True  # whether every length up to its end, from the scene's begin, is a whole number of frames
        self._near = True  # whether each length is the whole number of frames nearest to it: the solve gives one more or less to what must meet
        kept = _STAND_INS.set(self._stands)
        try:
            self._index(tree, None, 0)
            self._near = not self._held
            for _ in range(8):  # one may be held to what comes after it in the tree
                was, near, self._gives = dict(self._frames), self._near, False
                self._lay(tree, 0, 0)
                if near == self._near and (not self._held or was == self._frames):
                    break
            else:  # it goes round, or is pushed on and on
                self._gives = True
            if self._gives:
                self._frames = {k: (b, o, math.inf, math.inf) for k, (b, o, *_) in self._frames.items()}
        finally:
            _STAND_INS.reset(kept)

    # -- what is asked -----------------------------------------------------------------------------
    def __contains__(self, item) -> bool:
        return id(item) in self._frames

    def frames(self, item) -> tuple[int, int]:
        """The frames at which `item` begins, when it takes what it finds, and is over, at the least."""
        return self._frames[id(item)][:2]

    def later(self, item) -> tuple[float, float]:
        """How many frames later than those it may begin, and be over."""
        return self._frames[id(item)][2:]

    def apart(self, a, b) -> bool:
        """Whether it is known that `a` is over as `b` begins."""
        return a in self and b in self and self.frames(a)[1] + self.later(a)[1] <= self.frames(b)[0]

    def overlap(self, a, b) -> bool:
        """Whether it is known that `a` isn't over as `b` begins."""
        return a in self and b in self and self.frames(a)[1] > self.frames(b)[0] + self.later(b)[0]

    def own(self, item) -> tuple[float, float]:
        """The frames, whole or not, at which the item's own time starts and ends."""
        group, k = self._up.get(id(item), (None, 0))
        if group is None or not hasattr(group, "timings") or _in_turn(group) and group.lag_ratio >= 1:
            return self.frames(item)
        starts, ends = self.own(group)
        return tuple(starts + (ends - starts) * group.share_at(t) for t in group.timings[k])

    def share(self, item, frame: float) -> float:
        """How much of an item's own time has gone by a frame after the tree's begin, at the pace of all that it is in: 0 until it begins, 1 as it is over."""
        group, k = self._up.get(id(item), (None, 0))
        if not hasattr(group, "timings") or _in_turn(group) and group._linear():
            return gone_by(*self.frames(item), frame, 1e-6)
        gone = self.share(group, frame)
        if not 0.0 < gone < 1.0:
            return gone  # a group that is over leaves each of its members at its end, whatever its rate came to
        (begins, over), at = map(float, group.timings[k]), float(group.rate_func(gone)) * float(group.max_end_time)
        return gone_by(begins, over, at, 1e-9)

    def when(self, item, share: float) -> float:
        """The frame after the tree's begin, whole or not, by which so much of an item's own time has gone."""
        group, k = self._up.get(id(item), (None, 0))
        if not hasattr(group, "timings") or _in_turn(group) and group._linear():
            begins, over = self.frames(item)
            return begins + (over - begins) * share
        begins, over = map(float, group.timings[k])
        return self.when(group, group.share_at(begins + (over - begins) * share))

    def point(self, p) -> tuple[int, float]:
        """The frame of a point that something is held to, and how much later it may be; 0 where nothing is known of it."""
        f = self.core.frame
        if isinstance(p, Real):
            begins = self.begins()
            return (0, math.inf) if begins is None else (self._whole(T.to_flicks(p)) - begins, int(not self.on_grid))
        if isinstance(p, TimePoint):
            of, k, after = p.item, 0 if p.which == "start" else 1, p._reach(int(f))
        else:  # a word of a narration, which is not bound where nobody has spoken it yet
            of, k = p.narration, 0
            if p.offset is None:
                return 0, math.inf
            after = tuple(p.offset + n for n in p._reach(int(f)))
        off, most = (int(self.core.frame_offset(n)) // f for n in after)  # two, where it is later by a share of how long something lasts
        got = self._frames.get(id(of))
        if got is None and self._before is not None and self.begins() is not None and (was := self._before(of)) is not None:
            got = was[0] - self.begins(), was[1] - self.begins(), *was[2:]
        return (0, math.inf) if got is None else (got[k] + off, got[2 + k] + most - off)

    def begins(self) -> int | None:
        """The scene's frame at which the tree begins; None where only the build knows how long something before it lasts."""
        if callable(self._begins):
            before, self._begins = self._begins(), 0
            if before is not None:
                first, (_, over, _, later) = before.begins(), before._frames[id(before.tree)]
                self._begins = None if first is None or later >= _STRETCH else first + over
                self.on_grid &= before.on_grid and not later
        return self._begins

    # -- the tree as it is played -------------------------------------------------------------------
    def _index(self, item, group, k: int) -> None:
        """Has every group of the tree stand as the compile plays it (`Compiler._index`)."""
        stand = played(item)
        if hasattr(stand, "_native_intervals"):
            try:
                native = stand._native_intervals()
            except NotImplementedError:
                native = stand
            if native is not stand:
                self._stands[id(stand)] = stand, native
                stand = native
        for x in (item, stand):
            self._up[id(x)] = group, k
            self._all.append(x)
        self._given[id(stand)] = item
        self._held |= item._at is not None or item._until is not None
        for i, c in enumerate(getattr(stand, "items", ())):
            self._index(c, stand, i)
        for i, c in enumerate(stand.animations if hasattr(stand, "timings") else ()):
            self._index(c, stand, i)

    def _is(self, stand, *said) -> None:
        self._frames[id(stand)] = said
        if (given := self._given.get(id(stand))) is not None:
            self._frames[id(given)] = said

    def _whole(self, flicks) -> int:
        """The frame nearest to a second of the scene, the later of two."""
        f = int(self.core.frame)
        return (2 * int(flicks) + f) // (2 * f)

    def _lasts(self, flicks: int) -> tuple[int, int]:
        """How many frames the solve gives a length, the nearest and the lesser of two (`cpp/eval`'s `timing.h`), and how many more it may: it gives
        one more or less where that has things meet that must (`_near`)."""
        f = int(self.core.frame)
        self.on_grid &= not flicks % f
        return ((2 * flicks + f - 1) // (2 * f), 0) if self._near else (flicks // f, int(flicks % f > 0))

    # -- laying it ------------------------------------------------------------------------------------
    def _lay(self, item, at: int, later: float) -> tuple[int, float, int]:
        """Lays `item`, which is come to at the frame `at`, or `later` by so many. Gives when it is over, by how much later that may be, and the
        flicks from `at` that it asks for."""
        from palladion.narration.narration import Narration

        stand, f = played(item), int(self.core.frame)
        if item._at is not None:
            at, later = _later((at, later if later == math.inf else later % _STRETCH), self.point(item._at))
        over, more, asks = at, later, 0
        if isinstance(stand, Sequential):
            for c in stand.items:
                over, more, asked = self._lay(c, over, more)
                asks += asked
        elif isinstance(stand, Parallel):
            named = at
            for c in stand.items:
                last, by, asked = self._lay(c, at, later)
                if asked > asks:
                    named, asks = last, asked
                over, more = _later((over, more), (last, by))
            self._near &= named == over  # else the longest is made longer by a frame, or another shorter, before the group would wait for that one
        elif isinstance(stand, Narration):
            if stand.entry is None:
                more = math.inf
            else:
                over += -(-stand.duration_flicks // f)
                asks = (over - at) * f
        elif isinstance(stand, Animation):
            n, by, asks = self._animation(stand, at, later)
            over, more = at + n, later + by
        if item._until is not None:
            moment, by = self.point(item._until)
            if stretches := self._stretches(stand):
                more = 0
            # Else what is before it is longer, or, where it ends later than another thing that it has to end with, that one is.
            self._gives |= not stretches and (over < moment + by or isinstance(item._until, TimePoint) and over + more > moment)
            over, more = _later((over, more), (moment, by))
        self._is(stand, at, over, later, more)
        return over, more, asks

    @staticmethod
    def _stretches(stand) -> bool:
        """Whether it is as long as what it is held to has it."""
        try:
            return isinstance(stand, Animation) and stand.length[0] != "fixed"
        except DiagnosticError:
            return False

    def _animation(self, stand, at: int, later: float) -> tuple[int, float, int]:
        """How many frames it lasts, how many more it may, and the flicks that it asks for."""
        try:
            kind, lo, *_ = stand.length
        except DiagnosticError:  # as long as an equation that is not compiled has glyphs
            return 0, math.inf, 0
        n, more = self._lasts(asks := T.to_flicks(lo))
        if kind != "fixed":
            more = _STRETCH
        if hasattr(stand, "timings"):
            try:
                last, more = self._members(stand, at, later, n if stand._native_beat else None, n, more)
                if last != n:
                    n, asks = last, last * int(self.core.frame)
            except _UNLAID:  # the build says why
                self._with(stand, at, at + n, math.inf, math.inf)
        return n, more, asks

    def _members(self, g, at: int, later: float, given: int | None, n: int, more: float) -> tuple[int, float]:
        """Lays the members of the group `g`, which begins at the frame `at`, on `given` frames, or as many as its own clock has; `n`: how long its own
        interval is, or by how many frames `more`. Gives how many frames it lasts, what it holds included, and how many more it may."""
        f, turns = int(self.core.frame), _in_turn(g)
        if turns:
            n, bounds = g.clock(f, frames=given)
            spans = [(a, bounds[k], bounds[k + 1]) for k, a in enumerate(g._played())]
        else:
            self._with(g, at, at + n, later, later + more)
            if not (found := g._branches()):
                return n, more
            _, spans = g.branch_frames(f, found, frames=given)
        if given is not None:
            for a, first, end in spans:
                begins, ends = later + (more if first else 0), later + more
                if hasattr(a, "timings") and (_in_turn(a) or a._branches()):
                    self._members(a, at + first, begins, end - first, end - first, more)
                else:
                    self._with(a, at + first, at + end, begins, ends)
                self._is(a, at + first, at + end, begins, ends)
            return n, more
        # Its members have intervals of their own: in whole frames, but for one with the length that it was given.
        last, by, asks, named = (0, 0, 0, 0) if turns else (n, more, T.to_flicks(g.run_time), n)
        for a, first, end in spans:
            long, longer = end - first, 0
            begins, first = (by, max(first, last)) if turns else (0, first)
            if hasattr(a, "timings") and (_in_turn(a) or a._branches()):
                if a._native_beat:
                    long, longer = self._lasts(T.to_flicks(a.run_time))
                long, longer = self._members(a, at + first, later + begins, long if a._native_beat else None, long, longer)
                if not turns and (asked := first * f + T.to_flicks(a.run_time)) > asks:
                    asks, named = asked, first + long
            else:
                self._with(a, at + first, at + first + long, later + begins, later + begins)
            self._is(a, at + first, at + first + long, later + begins, later + begins + longer)
            last, by = _later((last, by), (first + long, begins + longer))
        if not turns:
            self._near &= named == last  # as in a `Parallel`, which it is
        return last, by

    def _with(self, g, at: int, over: int, begins: float, ends: float) -> None:
        """All in the group `g` goes by its one clip."""
        stack = [g]
        while stack:
            x = stack.pop()
            if hasattr(x, "timings"):
                for a in x._played():
                    self._is(a, at, over, begins, ends)
                    stack.append(a)


def _later(a: tuple, b: tuple) -> tuple:
    """The later of two frames that may each be later by so much, and by how much it may."""
    least = max(a[0], b[0])
    return least, max(a[0] + a[1], b[0] + b[1]) - least


def _in_turn(group) -> bool:
    from .composition import Succession

    return isinstance(group, Succession)


__all__ = ["When"]
