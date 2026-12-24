"""Which points of the timeline pins and fixed lengths alone place, before any solve: what
decides the kind of hold a pinned item gets (`Compiler.pins`).

Every question is "all of these are fixed" over the edges an edge follows, and each edge is
answered once, so the work is the tree's size (asked anew for every member, a `Sequential` of
`Parallel`s doubled it at each step). An edge that follows itself, through a cycle of anchors,
is not fixed; the solve reports the cycle.
"""

from __future__ import annotations

from .animation import Parallel, Sequential, TimePoint, played
from .composition import Succession


class FixedPoints:
    """The answers for one finished tree: every place, anchor and member edge of `compiler`
    known, and unchanged while this is asked."""

    def __init__(self, compiler):
        self.c = compiler
        self._known: dict = {}  # (played item id, edge) -> bool
        self._within: dict = {}  # played item id -> `moved_within`
        self._first: dict = {}  # Sequential id -> the index of its first item that moves

    # -- an edge --------------------------------------------------------------------------
    def anchor(self, p) -> bool:
        """Whether a point's time is fixed by pins and fixed lengths alone, so a hold before a
        pin to it can stretch what precedes without moving it."""
        follows = self._of(p)
        return follows if isinstance(follows, bool) else all(self._edge(item, which) for item, which in follows)

    def _of(self, p):
        """`p` as `_follows` answers: whether it is fixed, or the edges it follows."""
        from palladion.narration.narration import NarrationCue

        if isinstance(p, TimePoint):
            return [(p.item, p.which)]
        if isinstance(p, NarrationCue):
            return [(p.narration, "start")] if id(p.narration) in self.c.places else False
        return True

    def _follows(self, item, which):
        c = self.c
        pin = item._at if which == "start" else item._until
        if pin is None:
            pin = c._member_edges.get((id(item), which))
        if pin is not None:
            return self._of(pin)
        if which == "start":
            place = c.places.get(id(item))
            if place is None or place.parent is None:
                return place is not None
            parent = place.parent
            if place.index > 0 and isinstance(parent, (Sequential, Succession)):
                before = parent.animations if isinstance(parent, Succession) else parent.items
                return [(before[place.index - 1], "end")]
            return [(parent, "start")]
        if isinstance(item, Sequential):
            return [(item.items[-1], "end")] if item.items else False
        if isinstance(item, Parallel):
            return [(x, "end") for x in item.items]
        if isinstance(item, Succession) and not getattr(item, "_native_beat", False):
            return [(item.animations[-1], "end")] if item.animations else False
        return [(item, "start")] if c._fixed_length(item) else False

    def _edge(self, item, which) -> bool:
        known, working = self._known, set()
        stack: list = []  # [key, the edges it follows, how many are fixed]; not Python's: a chain is as long as
        # the timeline

        def key_of(item, which):
            """The edge's key, answered or put to work."""
            item = played(item)
            key = (id(item), which)
            if key not in known and key not in working:
                follows = self._follows(item, which)
                if isinstance(follows, bool):
                    known[key] = follows
                else:
                    working.add(key)
                    stack.append([key, follows, 0])
            return key

        asked = key_of(item, which)
        while stack:
            top = stack[-1]
            key, follows, n = top
            if n < len(follows):
                k = key_of(*follows[n])
                if stack[-1] is not top:
                    continue  # its own edges first; this one is read again after
                if known.get(k, False):
                    top[2] += 1
                    continue
                known[key] = False  # not fixed, or still at work: a cycle
            else:
                known[key] = True
            working.discard(key)
            stack.pop()
        return known[asked]

    # -- what precedes a hold --------------------------------------------------------------
    def moved_before(self, item) -> bool:
        """Whether what precedes `item`'s hold in its chain is placed by an anchor that can move."""
        place = self.c.places.get(id(item))
        while place is not None and place.parent is not None:
            parent = place.parent
            if isinstance(parent, Sequential) and self._first_moved(parent) < place.index:
                return True
            if parent._at is not None and not self.anchor(parent._at):
                return True
            place = self.c.places.get(id(parent))
        return False

    def _first_moved(self, group) -> int:
        if id(group) not in self._first:
            self._first[id(group)] = next((k for k, x in enumerate(group.items) if self._moved_within(x)),
                                          len(group.items))
        return self._first[id(group)]

    def _moved_within(self, item) -> bool:
        item = played(item)
        if id(item) not in self._within:
            self._within[id(item)] = any(p is not None and not self.anchor(p) for p in (item._at, item._until)) \
                or any(self._moved_within(x) for x in getattr(item, "items", ()))
        return self._within[id(item)]
