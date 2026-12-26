"""Whether something is in sight as an animation begins, asked while the timeline is being planned: `presence.py` says it of
every node once the plan stands, and a replacement has to know it of its target before (`Shapes.beside`)."""

from __future__ import annotations

from palladion.ir.diagnostics import DiagnosticError

from .animation import Animation
from .composition import AnimationGroup


class OnStage:
    def __init__(self, compiler):
        self.compiler, self.entries, self.seen = compiler, {}, set()  # node id -> [(item, its edge, on or off)]
        self._starts = None  # the instant at which an item begins -> those that do, in the script's order

    def shows(self, item, node) -> bool:
        """Whether the scene shows `node` as `item` begins, by what the items that began before it put on and take off."""
        self._read(item)
        c, top = self.compiler, node
        while top.parent is not None and top.parent is not c.core.root:
            top = top.parent
        on = id(top) in c.present
        for play, edge, put in self.entries.get(id(node), ()):
            if self._before(play, item, edge == "end"):
                on = put
        return on

    def _before(self, play, item, ended: bool = False) -> bool:
        """Whether `play` began, or `ended`, before `item` begins, those of one lagged group in their own time."""
        shapes = self.compiler.shapes
        if shapes._interval(play) is shapes._interval(item):
            group = shapes._played(item)
            if not isinstance(group, AnimationGroup) or None in (its := [_within(group, x) for x in (play, item)]):
                return False
            (start, end), (at, _) = its
            return end <= at if ended else start < at
        return shapes.over(play, item) if ended else shapes.began(play, item)

    def _may_begin(self, play, item) -> bool:
        """Whether `play` began before `item`, or no one can say: that is asked again of what it puts on or takes off."""
        from .shapes import ShapeOrder

        try:
            return self._before(play, item)
        except ShapeOrder:
            return True

    def puts(self, item, node, *, away: bool = False) -> bool:
        """Whether a replacement that begins at once with `item`, and is written before it, puts `node` in another's
        place; `away`: whether one that does, wherever it is written, puts another in `node`'s."""
        c = self.compiler
        if self._starts is None:
            self._starts = {}
            for it in c.items:
                if isinstance(it, Animation) and not isinstance(it, AnimationGroup) \
                        and ((swaps := c.replacements.of(it)) or hasattr(it, "_comes_on")):
                    its = [h for h, _ in swaps] or it._comes_on(), [h for _, h in swaps]
                    self._starts.setdefault(self._start(it), []).append((it, its))
        for play, its in self._starts.get(self._start(item), ()):
            if play is item and not away:
                break
            if play is not item and any(x is node for whole in its[away] for h in whole.get_family()
                                        if h.node is not None for x in _drawn(h.node)):
                return True
        return False

    def _start(self, item):
        c = self.compiler
        return c._instant_of(c.item_of[id(c.shapes._interval(item))], "start")

    def _read(self, item) -> None:
        c, shapes = self.compiler, self.compiler.shapes
        for it in c.items:
            if it is item:
                return
            if not isinstance(it, Animation) or id(it) in self.seen or c._holds(it, item) or not self._may_begin(it, item):
                continue
            self.seen.add(id(it))
            swaps, at = c.replacements.of(it), "end" if shapes.beside(it) else "start"
            for edge, put, handles in ((at, False, [source for _, source in swaps]), (at, True, [h for h, _ in swaps]),
                                       ("start", True, lambda: [*it.introduces(), *getattr(it, "_comes_on", tuple)()]),
                                       ("end", True, lambda: [h for h, _ in it.introduces_at_end()]),
                                       ("end", False, lambda: list(it.removes()))):
                try:
                    for h in handles if isinstance(handles, list) else handles():
                        for top in c._nodes_at(it, h):
                            for n in _drawn(top):
                                if put or edge == "start" or c.returns.of(it, n) is None:  # else something later has it stay
                                    self.entries.setdefault(id(n), []).append((it, edge, put))
                except (DiagnosticError, NotImplementedError):  # said where the item is asked for it
                    pass


def _within(group, item) -> tuple | None:
    """When `item` plays in the lagged `group`, `(start, end)` in parts of the group's own time."""
    whole = group.max_end_time
    for (start, end), a in zip(group.timings, group._played(), strict=True) if whole else ():
        got = (0, 1) if a is item else _within(a, item) if isinstance(a, AnimationGroup) else None
        if got is not None:
            return tuple((start + (end - start) * x) / whole for x in got)
    return None


def _drawn(top) -> list:
    """`top` and all it holds."""
    out, stack = [], [top]
    while stack:
        out.append(n := stack.pop())
        stack.extend(n.children)
    return out
