"""A group ends with what it holds, so an unpinned action starts as soon as what precedes it ends.

The solve lets any group end later than its members and charges the difference (a hold) after
the waits before pinned actions (`eval/timing.h`). A wait is measured from the action just
before it, so it can be made shorter by letting an earlier group hold: the action after that
group then starts late, just in time for the pinned one. Neither the author nor the drawing
asked for that. Where the solve of the table as written holds a group so, `settle` asks again
with the group's end tied to a member's, and the slack goes where it belongs, into the wait
before the pinned action.

A tie is asked for only where the solve shows a group held, so every other scene's table is
the one the tree writes. A group that something does hold keeps its hold: one with its own
`.until`, and one whose tie the solve refuses (the next action's `.until` a word, say).

"The latest member" is no linear requirement where a member's length is elastic, so the member
is chosen: the one that can end last, which then stretches into the slack, as elastic content
before a wait does.
"""

from __future__ import annotations

import math

from palladion.core import timing as T

from . import solve


def _followed(c) -> list:
    """The groups whose end something unpinned starts at, or ends with a group's that is:
    each could push that action late by holding. Parents first."""
    holds = {id(iv) for _, iv in c._pending_holds}
    out, stack = [], [(c.core.timeline, False)]
    while stack:
        iv, followed = stack.pop()
        if iv.group == T.LEAF or id(iv) in holds:
            continue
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
    """Whether the solve can gain by holding a group: a wait that content fills (a group
    without members: the hold of `Compiler.pins`, or an author's), and a group some unpinned
    action follows."""
    return any(iv.group != T.LEAF and not iv.children for iv in c.core.intervals()) and bool(_followed(c))


def _until(c, iv) -> bool:
    item = c.item_of.get(id(iv))
    return item is not None and item._until is not None


def _latest(c, iv, start, solved, holds):
    """The latest frame `iv` can end at if it starts at `start`, its pins where they are."""
    if id(iv) in holds or _until(c, iv):
        return max(start, solved[id(iv)][1])
    if iv.group == T.LEAF:
        return math.inf if iv.max == T.INT64_MAX else start + iv.max // c.core.frame
    if iv.group == T.PARALLEL:
        return max((_latest(c, x, start, solved, holds) for x in iv.children), default=start)
    for x in iv.children:
        start = _latest(c, x, start, solved, holds)
    return start


def settle(c, got):
    """The solve `got` of the compile's table, with every group that it holds for nothing tied
    to its members (the module's docstring): the constraints are added to the core's table,
    and the solve of that table returned (`got` itself where nothing was held)."""
    if not could_hold(c):
        return got
    groups = _followed(c)
    holds = {id(iv) for _, iv in c._pending_holds}
    intervals = c.core.intervals()
    pinned: dict = {}  # interval id -> whether something it holds is placed by a pin of its own

    def has_pin(iv) -> bool:
        if id(iv) not in pinned:
            pinned[id(iv)] = id(iv) in holds or _until(c, iv) or any([has_pin(x) for x in iv.children])
        return pinned[id(iv)]

    tied, settled = [], set()  # the (from, to) points tied; the groups that are, or that something does hold

    def tie(ties) -> bool:
        """Asks for as many of `ties` as the solve takes; whether it took every one."""
        nonlocal got
        table = c.core.timing_fork()
        for a, b, site in tied + ties:
            table.constrain(a, b, hi=T.Flicks(0), site=site)
        try:
            got = solve.solved_frames(table.timing_wire())
        except solve.SolveRefused:
            if len(ties) > 1:
                half = len(ties) // 2
                tie(ties[:half])
                tie(ties[half:])
            return False
        tied.extend(ties)
        return True

    while True:
        solved = {id(iv): got.intervals[i] for i, iv in enumerate(intervals)}
        held, tight, unsure = [], [], []
        for iv in groups:
            if id(iv) in settled or _until(c, iv):
                continue
            start, end = solved[id(iv)]
            ch = iv.children
            last = max((solved[id(x)][1] for x in ch), default=start)
            sure = True
            if not ch:
                points = [iv.start]
            elif iv.group == T.SEQUENTIAL:
                points = [ch[-1].end]
            else:
                ranked = sorted(ch, key=lambda x: (_latest(c, x, start, solved, holds), solved[id(x)][1]), reverse=True)
                points = [x.end for x in ranked]
                # Which member ends last can still change: one that may stretch, or one with a
                # pin once the group starts earlier.
                sure = (end > last or solved[id(ranked[0])][1] == end) and (
                    has_pin(ranked[0]) or not any(has_pin(x) for x in ranked))
            if end > last:
                (held if sure else unsure).append((iv, points))
            elif sure:
                tight.append((iv, points))
        if held:
            # Tied one at a time, each hold would only move to the group before it: the groups
            # that end with one member whatever the others do are tied with them.
            tie([(points[0], iv.end, iv.site) for iv, points in held + tight])
            settled.update(id(iv) for iv, _ in held + tight)
        elif unsure:
            iv, points = min(unsure, key=lambda x: solved[id(x[0])][0])  # what stands before it is settled
            any(tie([(point, iv.end, iv.site)]) for point in points)
            settled.add(id(iv))
        else:
            break
    for a, b, site in tied:
        c.core.constrain(a, b, hi=T.Flicks(0), label="a group ends with its members", site=site)
    return got
