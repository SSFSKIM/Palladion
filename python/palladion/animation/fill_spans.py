"""Whether a shape has a fill for an updater that calls `set_opacity` on it (`StyleMixin._fills`).

A line of the script goes by the lines before it (`mobject.animate.fills`). An updater runs over a span of the
film, so for it the same is asked of the timeline: what gave the shape a fill, or took it, last before the span
starts. That is an item (`_fill_said`), or an updater that ran before (`set_fill` in it). What gives it one or takes
it while the updater runs is refused by name: the span is one step, which writes the same properties at every frame.

The tracer and the stepped bake both ask here, of the schedule they share. The admission reads an updater before
there are spans (`Anywhen`): what the shape may have at any time, so that what a span writes is among what was
admitted."""

from __future__ import annotations

import contextlib
import threading
from dataclasses import dataclass

from .schedule import _Pt

_ASKED = threading.local()  # .of: what answers while an updater is read or run


@contextlib.contextmanager
def asking(of):
    """`of.fills(real, fn)` answers for the updaters read or run inside."""
    outer, _ASKED.of = getattr(_ASKED, "of", None), of
    try:
        yield of
    finally:
        _ASKED.of = outer


def fills(real, fn) -> bool:
    """Whether `real` has a fill for the updater `fn` that is being read or run; outside a compile, as the
    script stands."""
    of = getattr(_ASKED, "of", None)
    if of is None:
        from palladion.mobject.animate import fills as as_said

        return as_said(real)
    return of.fills(real, fn)


class Anywhen:
    """Whether a shape has a fill at any time: `given`, the ids of the nodes that an updater fills. `bare` are
    those asked for that have none."""

    def __init__(self, given=frozenset()):
        self.given, self.bare = given, set()

    def fills(self, real, fn) -> bool:
        if real._made_filled() or any(real.__dict__.get("_fill_said", {}).values()) or id(real.node) in self.given:
            return True
        self.bare.add(id(real.node))
        return False


@dataclass(eq=False)
class Filler:
    """An updater that gives a node a fill, or takes it (`set_fill`), from `start` to `end`: `rank`, its
    carrier's place in the order the updaters run in."""

    start: _Pt
    end: _Pt
    filled: bool
    carrier: object
    rank: int
    fn: object
    site: tuple


@dataclass(eq=False)
class Span:
    """What answers for the updaters of `carrier` in force from `start` to `end`."""

    fillers: Fillers
    carrier: object
    rank: int
    start: _Pt
    end: _Pt

    def fills(self, real, fn) -> bool:
        return self.fillers.over(self, real, fn)


class Fillers:
    """What gives a shape its fill over a film: the items that say so and, by node (`by_node`), the updaters."""

    def __init__(self, compiler, clock):
        self.clock, self.by_node = clock, {}
        self.items: dict[int, list] = {}  # the line an item speaks at -> the items made there that are played
        for it in compiler.items:
            d = vars(it)
            for line in {d.get("_made_seq"), d.get("_fill_line")} - {None}:
                self.items.setdefault(line, []).append(it)

    def add(self, node_id: int, filler: Filler) -> None:
        self.by_node.setdefault(node_id, []).append(filler)

    def varies(self, h) -> bool:
        """Whether what `h`'s family has can differ from one span of its updaters to another."""
        return any("_fill_said" in vars(x) or id(getattr(x, "node", None)) in self.by_node for x in h.get_family())

    def over(self, span: Span, real, fn) -> bool:
        le, last, filled = self.clock.le, None, real._made_filled()
        during = []
        for start, end, gives, by in (*self._said(real), *self._updaters(real)):
            if by.__class__ is Filler and by.carrier is span.carrier and not le(end, span.start):
                continue  # one of the updaters that run together, which the call itself orders; or one after them
            if le(end, span.start):
                if last is None or le(last, start):
                    last, filled = start, gives
            elif not le(span.end, start):
                during.append((start, end, gives, by))
        for start, end, gives, by in during:
            if gives == filled:
                continue
            if by.__class__ is Filler:
                if not gives:
                    continue  # it writes 0 beside this one, a step of their own each
                if by.rank > span.rank and le(span.end, end):
                    continue  # it writes the fill after this one, at each frame from its start on
                if le(start, span.start) and (by.rank < span.rank or not le(span.start, start)):
                    return True  # it has written one by the first frame
            _refuse(real, span, fn, by, gives)
        return filled

    def _said(self, real) -> list:
        """What the timeline's items say of it, in the script's order; an item that is not played says nothing."""
        return [(_Pt(it, "start"), _Pt(it, "end"), gives, it)
                for line, gives in sorted(real.__dict__.get("_fill_said", {}).items()) for it in self.items.get(line, ())]

    def _updaters(self, real) -> list:
        return [(f.start, f.end, f.filled, f) for f in self.by_node.get(id(real.node), ())]


def _refuse(real, span: Span, fn, by, gives: bool) -> None:
    from palladion.expr import call_site

    from .updaters import ITEMS, _FilledLater, _play, _refuse_edit, _updater_name, _where

    what = f"{_updater_name(by.fn)}, attached at {_where(by.site)}," if by.__class__ is Filler else \
        f"{_play(by)} at {_where(by.site)}"
    name = getattr(fn, "__name__", "")
    args = f"{span.carrier!r}, {name if name.isidentifier() else 'fn'}"
    _refuse_edit(_FilledLater(
        "MANIM_FORM_UNSUPPORTED",
        f"{_updater_name(fn)} calls set_opacity on {real!r}, which has {'no fill' if gives else 'a fill'} when the updater "
        f"starts, and {what} {'fills it' if gives else 'takes its fill'} while the updater runs: over one run it "
        "either writes the fill or leaves it. Take the updater off for that change and attach it again after it: "
        f"`scene.play({ITEMS['remove']}({args}))` before it, `scene.play({ITEMS['add']}({args}))` after it.",
        *call_site()))


__all__ = ["Anywhen", "Filler", "Fillers", "Span", "asking", "fills"]
