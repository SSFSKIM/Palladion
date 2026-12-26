"""A group ends with what it holds, so an unpinned action starts as soon as what precedes it ends.

The solve lets any group end later than its members (a hold) and weighs that after the waits
before pinned actions (`eval/timing.h`). A wait is measured from the action just before it, so
it can be made shorter by holding an earlier group: the action after that group then starts
late, just in time for the pinned one. Several holds that pins ask for can likewise be saved by
one hold before them all. Neither the author nor the drawing asked for either.

"As soon as what precedes it ends" is the least placement that meets the timing's requirements:
every time as early as any of them allows (of two that meet them, the earlier of each time does
too, so one is least everywhere). `Times.least` finds it by longest paths. A group is held in it
exactly where a pin needs the hold, and no earlier than it must be.

`settle` keeps the lengths the solve gave the elastic actions, which fill the time before a pin
first, and takes the least placement with them: nothing in it is later than in the solve. Where
the solve holds a group longer than that, the lengths and the holds of the least placement are
written into the table, which leaves the solve that one answer. A scene the solve holds no
group in for nothing keeps the table its tree writes.
"""

from __future__ import annotations

from palladion.core import timing as T

from . import solve

_START, _END = T.SCENE_START.kind + 1, T.SCENE_START.kind + 2


def _followed(c) -> list:
    """The groups that could push something late by holding: something unpinned starts where
    they end, or a pin follows their end, or a group's that ends with them. Parents first."""
    holds = {id(iv) for _, iv in c._pending_holds}
    named = {id(p.target) for x in c.core.constraints() for p in (x.a, x.b) if p.kind == _END}
    out, stack = [], [(c.core.timeline, False)]
    while stack:
        iv, followed = stack.pop()
        if iv.group == T.LEAF or id(iv) in holds:
            continue
        followed = followed or id(iv) in named
        if followed:
            out.append(iv)
        ch = iv.children
        for k, x in enumerate(ch):
            if iv.group == T.SEQUENTIAL and k + 1 < len(ch):
                stack.append((x, id(ch[k + 1]) not in holds))
            else:
                stack.append((x, followed))
    return out


def could_hold(c) -> bool:
    """Whether the solve could hold a group for nothing: something is pinned, or there is a
    wait (a group without members), and some unpinned action follows a group."""
    return bool(c._pending_holds or any(x._until is not None for x in c.items)
                or any(iv.group != T.LEAF and not iv.children for iv in c.core.intervals())) and bool(_followed(c))


class Circle(Exception):
    """Requirements that put one another later without end: `needs`, those round the circle, and `by`, how many
    frames once round adds."""

    def __init__(self, needs):
        self.needs, self.by = needs, sum(n for *_, n in needs)


class Times:
    """The timing's requirements between frames (the ones `eval/timing.cpp` builds, rounded inward as there), but for
    those of the constraints `without`. `lengths`: the frames an action keeps, `id(interval) -> frames`; every other
    lasts what its bounds allow."""

    def __init__(self, c, lengths=None, without=()):
        self.frame = f = c.core.frame
        self.known = 1  # how many times there are; time 0 is the scene's start
        self.of: dict = {}  # id(interval) -> the times of its start and its end, one time where the tree joins two
        self.cues: dict = {}
        self.needs: list = []  # (a, b, n): time b is at least n frames after time a

        def new() -> int:
            self.known += 1
            return self.known - 1

        def place(iv, start: int) -> int:
            ends, now = [], start
            for x in iv.children:
                now = place(x, now if iv.group == T.SEQUENTIAL else start)
                ends.append(now)
            end = new()
            self.of[id(iv)] = (start, end)
            self.needs.extend((x, end, 0) for x in (ends[-1:] if iv.group == T.SEQUENTIAL else ends))
            lo, hi = max(-(-iv.min // f), 0), None if iv.max == T.INT64_MAX else iv.max // f
            if lengths is not None and id(iv) in lengths:
                lo = hi = lengths[id(iv)]
            self.needs.append((start, end, lo))
            if hi is not None:
                self.needs.append((end, start, -hi))
            return end

        intervals = c.core.intervals()
        members = {id(x) for iv in intervals for x in iv.children}
        for iv in intervals:
            if id(iv) not in members:
                place(iv, 0 if iv is c.core.timeline else new())
        without = {id(x) for x in without}
        for x in c.core.constraints():
            a, b = self.time(x.a), self.time(x.b)
            if id(x) in without:
                continue
            if x.lo != T.INT64_MIN:
                self.needs.append((a, b, -(-x.lo // f)))
            if x.hi != T.INT64_MAX:
                self.needs.append((b, a, -(x.hi // f)))

    def time(self, p) -> int:
        """The time that a point of the table is."""
        if p.target is None:
            return 0
        if not isinstance(p.target, T.Cue):
            return self.of[id(p.target)][0 if p.kind == _START else 1]
        if id(p.target) not in self.cues:
            self.cues[id(p.target)] = k = self.known
            self.known += 1
            frame = (2 * p.target.time + self.frame) // (2 * self.frame)
            self.needs += (0, k, frame), (k, 0, -frame)
        return self.cues[id(p.target)]

    def least(self, more=()) -> list:
        """The least placement: the frame of each time, as early as these requirements and `more` allow. Raises
        `Circle` where nothing meets them."""
        needs = [*self.needs, *more]
        at, by = [0] * self.known, [None] * self.known  # by which requirement each came to where it is
        sweeps, look = 0, 8
        # Longest paths by sweeps: the tree's order settles what follows forwards in one, the
        # opposite order what a pinned end pushes back.
        moved = True
        while moved:
            moved = False
            for need in needs:
                a, b, n = need
                if at[a] + n > at[b]:
                    at[b], by[b] = at[a] + n, need
                    moved = True
            needs.reverse()
            sweeps += 1
            if sweeps == look:
                look *= 2
                _look_for_circle(by)
        return at

    def spans(self, at) -> dict:
        """`id(interval) -> (start, end)` in frames."""
        return {k: (at[a], at[b]) for k, (a, b) in self.of.items()}


def _look_for_circle(by) -> None:
    seen = [0] * len(by)
    for k in range(len(by)):
        path = k
        while by[path] is not None and not seen[path]:
            seen[path] = k + 1
            path = by[path][0]
        if by[path] is not None and seen[path] == k + 1:
            round_, t = [], path
            while not round_ or t != path:
                round_.append(by[t])
                t = by[t][0]
            raise Circle(round_)


def _least(c, lengths=None) -> dict:
    """The least placement of the compile's table, `id(interval) -> (start, end)`; the solve has answered, so
    there is one."""
    times = Times(c, lengths)
    return times.spans(times.least())


def settle(c, got):
    """The solve of the compile's table with no group held for nothing (the module's
    docstring): `got`, the solve of the table as it stands, where none is; else what leaves the
    solve the least placement alone is added to the core's table, and its solve returned."""
    if not could_hold(c):
        return got
    intervals, groups = c.core.intervals(), _followed(c)
    waits = {id(iv) for _, iv in c._pending_holds}
    actions = [iv for iv in intervals if iv.group == T.LEAF and id(iv) not in waits]
    # A fixed length between two frames is the solve's to round, once.
    fixed = [iv for iv in actions if getattr(c.item_of.get(id(iv)), "length", ("fixed",))[0] == "fixed"]

    def frames(answer) -> dict:
        return {id(iv): answer.intervals[i] for i, iv in enumerate(intervals)}

    def lengths(times, of=actions) -> dict:
        return {id(iv): times[id(iv)][1] - times[id(iv)][0] for iv in of}

    def held(times) -> list:
        """(each group, the points its last members end at, how long it is held past them)."""
        out = []
        for iv in groups:
            start, end = times[id(iv)]
            last = max((times[id(x)][1] for x in iv.children), default=start)
            out.append((iv, [x.end for x in iv.children if times[id(x)][1] == last] or [iv.start], end - last))
        return out

    def longer(a, b) -> bool:
        return any(x > y for (_, _, x), (_, _, y) in zip(held(a), held(b)))

    def bound(table, times, lasting) -> None:
        """Holds no group longer than in the placement `times`, and `lasting` as long as in it:
        what it meets itself."""
        for iv, points, n in held(times):
            for point in points:  # each, so the order they are written in decides nothing
                table.constrain(point, iv.end, hi=T.Flicks(n * table.frame), label="a group ends with its members",
                                site=iv.site)
        for iv in lasting:
            if iv.min // table.frame != iv.max // table.frame:
                n = T.Flicks((times[id(iv)][1] - times[id(iv)][0]) * table.frame)
                table.constrain(iv.start, iv.end, lo=n, hi=n, label="as long as the solve has it", site=iv.site)

    solved = frames(got)
    shortest, least = _least(c, lengths(solved, fixed)), _least(c, lengths(solved))
    if not longer(solved, shortest) and not longer(solved, least):
        return got
    if longer(least, shortest):
        # A length is itself the reason a group is held: a `Hold` before an action pinned to one
        # that came late has stretched with it. The lengths of a solve that holds none longer
        # than the shortest ones need, and ends nothing later than the first: stretching an early
        # action would do both of these no harm, and make what follows it late. The least
        # placement of the shortest lengths meets every one of these bounds.
        table = c.core.timing_fork()
        bound(table, shortest, fixed)
        for iv in intervals:
            table.constrain(T.SCENE_START, iv.end, hi=T.Flicks(solved[id(iv)][1] * table.frame), site=iv.site)
        least = _least(c, lengths(frames(solve.solved_frames(table.timing_wire()))))
    bound(c.core, least, actions)
    return c.table_frames()
