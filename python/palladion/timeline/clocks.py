"""When each thing of a tree begins and is over, in whole frames, as the compile lays it: the script's walk (`ScriptState.played`) and what the tree
proves (`order.Order`) go by this account.

What a group makes of its members is worked out in one place for both, once for each length a group is given: `Succession.clock`, the frames at which
one member hands over to the next, and `AnimationGroup.branch_frames`, those of what a group plays on intervals of its own. Here the tree round them
is laid: a `Sequential` one after another, a `Parallel` side by side, what is held to a moment there.

An item without an interval of its own, a member of a group that has one clip for all, begins as that group does: what it takes, it takes then. When its
own time starts there is another thing (`When.own`), and so it is in a `Succession` whose members overlap: the next one begins as the one before is
over, on its way already."""

from __future__ import annotations

import math
from collections.abc import Callable
from numbers import Real

from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError

from .animation import _STAND_INS, Animation, Parallel, Sequential, TimePoint, played

_UNLAID = AttributeError, NotImplementedError, TypeError, ValueError  # of a group that the build refuses


class When:
    """The frames after its own begin at which a tree's items begin and are over, at the least; `sure` says where it is that frame, and none later: not
    where a word is not bound yet, where a length can stretch, where one that is no whole number of frames can go either way, or after one of these.
    `begins`: the scene's frame at which the tree begins, or what gives the frames of the play before it (None: there is none before it);
    `before(item)`: the scene's frames of what was played before the tree, by which it may be held too."""

    def __init__(self, tree, core, begins: Callable | int | None = None, before: Callable | None = None):
        self.tree, self.core, self._begins, self._before = tree, core, begins, before
        self._frames: dict[int, tuple] = {}  # id(item) -> (begins, over, whether it is sure to begin then, and to be over)
        self._up: dict[int, tuple] = {}  # id(member) -> (the group, as it is played, its index there)
        self._stands: dict[int, tuple] = {}  # as the compile has them (`animation._STAND_INS`)
        self._given: dict[int, object] = {}  # id(what is played for an item) -> the item
        self._held = False  # whether anything is held to a moment
        self.on_grid = True  # whether every length up to its end, from the scene's begin, is a whole number of frames
        self._near = True  # whether each length is the whole number of frames nearest to it: the solve gives one more or less to what must meet
        kept = _STAND_INS.set(self._stands)
        try:
            self._index(tree, None, 0)
            self._near = not self._held
            for _ in range(8):  # one may be held to what comes after it in the tree
                was, near = dict(self._frames), self._near
                self._lay(tree, 0, True)
                if near == self._near and (not self._held or was == self._frames):
                    break
            else:  # it goes round, or is pushed on and on
                self._frames = {k: (b, o, False, False) for k, (b, o, *_) in self._frames.items()}
        finally:
            _STAND_INS.reset(kept)

    # -- what is asked -----------------------------------------------------------------------------
    def __contains__(self, item) -> bool:
        return id(item) in self._frames

    def frames(self, item) -> tuple[int, int]:
        """The frames at which `item` begins, when it takes what it finds, and is over, at the least."""
        return self._frames[id(item)][:2]

    def sure(self, item) -> tuple[bool, bool]:
        """Whether those are the frames themselves."""
        return self._frames[id(item)][2:]

    def apart(self, a, b) -> bool:
        """Whether it is known that `a` is over as `b` begins."""
        return a in self and b in self and self.sure(a)[1] and self.sure(b)[0] and self.frames(a)[1] <= self.frames(b)[0]

    def overlap(self, a, b) -> bool:
        """Whether it is known that `a` isn't over as `b` begins."""
        if a not in self or b not in self:
            return False
        near = 0 if self.sure(b)[0] else 1 if isinstance(b._at, Real) and self.begins() is not None else math.inf  # a second of the scene is known but for its rounding
        return self.frames(a)[1] > self.frames(b)[0] + near

    def own(self, item) -> tuple[float, float]:
        """The frames, whole or not, at which the item's own time starts and ends."""
        group, k = self._up.get(id(item), (None, 0))
        if group is None or not hasattr(group, "timings") or _in_turn(group) and group.lag_ratio >= 1:
            return self.frames(item)
        starts, ends = self.own(group)
        return tuple(starts + (ends - starts) * group.share_at(t) for t in group.timings[k])

    def point(self, p) -> tuple[int, bool]:
        """The frame of a point that something is held to, and whether it is known; 0 where nothing is."""
        f = self.core.frame
        if isinstance(p, Real):
            begins = self.begins()
            return (0, False) if begins is None else (self._whole(T.to_flicks(p)) - begins, self.on_grid)
        if isinstance(p, TimePoint):
            of, k, after = p.item, 0 if p.which == "start" else 1, T.to_flicks(p.later)
        else:  # a word of a narration, which is not bound where nobody has spoken it yet
            of, k = p.narration, 0
            if p.offset is None:
                return 0, False
            after = p.offset + T.to_flicks(p.later)
        got, off = self._frames.get(id(of)), int(self.core.frame_offset(after)) // f
        if got is None and self._before is not None and self.begins() is not None and (was := self._before(of)) is not None:
            got = was[0] - self.begins(), was[1] - self.begins(), *was[2:]
        return (0, False) if got is None else (got[k] + off, got[2 + k])

    def begins(self) -> int | None:
        """The scene's frame at which the tree begins; None where only the build knows how long something before it lasts."""
        if callable(self._begins):
            before, self._begins = self._begins(), 0
            if before is not None:
                first, over = before.begins(), before.frames(before.tree)[1]
                self._begins = first + over if first is not None and before.sure(before.tree)[1] else None
                self.on_grid &= before.on_grid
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

    def _lasts(self, flicks: int) -> tuple[int, bool]:
        """How many frames the solve gives a length, the nearest and the lesser of two (`cpp/eval`'s `timing.h`), and whether it is sure to: it gives
        one more or less where that has things meet that must (`_near`)."""
        f = int(self.core.frame)
        self.on_grid &= not flicks % f
        return ((2 * flicks + f - 1) // (2 * f), True) if self._near else (flicks // f, not flicks % f)

    # -- laying it ------------------------------------------------------------------------------------
    def _lay(self, item, at: int, sure: bool) -> tuple[int, bool, int]:
        """Lays `item`, which is come to at the frame `at`, `sure` whether that is known. Gives when it is over, whether that is, and the flicks from
        `at` that it asks for."""
        from palladion.narration.narration import Narration, NarrationCue

        stand, f = played(item), int(self.core.frame)
        if item._at is not None:
            there, known = self.point(item._at)
            if known and sure and there < at and not isinstance(item._at, NarrationCue):
                known = False  # a word may be late; for another the solve moves something else, or refuses it
            at, sure = max(at, there), known
        over, ends, asks = at, sure, 0
        if isinstance(stand, Sequential):
            for c in stand.items:
                over, ends, more = self._lay(c, over, ends)
                asks += more
        elif isinstance(stand, Parallel):
            named = at
            for c in stand.items:
                last, known, long = self._lay(c, at, sure)
                if long > asks:
                    named, asks = last, long
                over, ends = max(over, last), ends and known
            self._near &= named == over  # else the longest is made longer by a frame, or another shorter, before the group would wait for that one
        elif isinstance(stand, Narration):
            if stand.entry is None:
                ends = False
            else:
                over += -(-stand.duration_flicks // f)
                asks = (over - at) * f
        elif isinstance(stand, Animation):
            over, ends, asks = self._animation(stand, at, sure)
        if item._until is not None:
            there, known = self.point(item._until)
            over, ends = max(over, there), known and (not ends or there >= over)
        self._is(stand, at, over, sure, ends)
        return over, ends, asks

    def _animation(self, stand, at: int, sure: bool) -> tuple[int, bool, int]:
        try:
            kind, lo, *_ = stand.length
        except DiagnosticError:  # as long as an equation that is not compiled has glyphs
            return at, False, 0
        n, known = self._lasts(asks := T.to_flicks(lo))
        known &= kind == "fixed"
        if hasattr(stand, "timings"):
            try:
                last, known = self._members(stand, at, sure, n if stand._native_beat else None, n, known)
                if last != n:
                    n, asks = last, last * int(self.core.frame)
            except _UNLAID:  # the build says why
                self._with(stand, at, at + n, False, False)
        return at + n, sure and known, asks

    def _members(self, g, at: int, sure: bool, given: int | None, n: int, known: bool) -> tuple[int, bool]:
        """Lays the members of the group `g`, which begins at the frame `at`, on `given` frames, or as many as its own clock has; `n`: how long its own
        interval is, and `known` whether that is sure. Gives how many frames it lasts, what it holds included, and whether that is sure."""
        f, turns = int(self.core.frame), _in_turn(g)
        if turns:
            n, bounds = g.clock(f, frames=given)
            spans = [(a, bounds[k], bounds[k + 1]) for k, a in enumerate(g._played())]
        else:
            self._with(g, at, at + n, sure, sure and known)
            if not (found := g._branches()):
                return n, known
            _, spans = g.branch_frames(f, found, frames=given)
        if given is not None:
            for a, first, end in spans:
                begins, ends = sure and (known or not first), sure and known
                if hasattr(a, "timings") and (_in_turn(a) or a._branches()):
                    self._members(a, at + first, begins, end - first, end - first, known)
                else:
                    self._with(a, at + first, at + end, begins, ends)
                self._is(a, at + first, at + end, begins, ends)
            return n, known
        # Its members have intervals of their own: in whole frames, but for one with the length that it was given.
        last, known, asks, named = 0 if turns else n, turns or known, T.to_flicks(g.run_time), n
        for a, first, end in spans:
            first, fits, long = max(first, last) if turns else first, True, end - first
            if hasattr(a, "timings") and (_in_turn(a) or a._branches()):
                if a._native_beat:
                    long, fits = self._lasts(T.to_flicks(a.run_time))
                begins = sure and (known or not turns)
                long, fits = self._members(a, at + first, begins, long if a._native_beat else None, long, fits)
                if not turns and (more := first * f + T.to_flicks(a.run_time)) > asks:
                    asks, named = more, first + long
            else:
                begins = sure and (known or not turns)
                self._with(a, at + first, at + first + long, begins, begins)
            self._is(a, at + first, at + first + long, begins, begins and fits)
            last, known = max(last, first + long), known and fits
        if not turns:
            self._near &= named == last  # as in a `Parallel`, which it is
        return last, known

    def _with(self, g, at: int, over: int, begins: bool, ends: bool) -> None:
        """All in the group `g` goes by its one clip."""
        stack = [g]
        while stack:
            x = stack.pop()
            if hasattr(x, "timings"):
                for a in x._played():
                    self._is(a, at, over, begins, ends)
                    stack.append(a)


def _in_turn(group) -> bool:
    from .composition import Succession

    return isinstance(group, Succession)


__all__ = ["When"]
