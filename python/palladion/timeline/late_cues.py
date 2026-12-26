"""Where a moment asked for by `.at` or `.until` can't be met, what is held to it waits, up to its `late=`.

What comes before an action is still running at a word, a second or the end of another action: the action then starts as
soon as that is over. What it is held to stays where it is, and so does everything that does not follow the action. So
each time is the earliest one the script leaves (`group_ends.Times`): a pin asks here only to be no earlier than its
moment, and by how much it is later is read off. Where something free before the moment (a `Hold`, a length that
stretches) can still make a pin good, it does so first, as in a timeline whose pins can all be met.

The moments as they then are go into the table, for the ordinary solve to decide everything else.
"""

from __future__ import annotations

import math
import warnings
from dataclasses import dataclass
from pathlib import Path

from palladion.core import timing as T

from . import group_ends, solve
from .animation import Item, Parallel, Sequential, TimePoint
from .composition import _written


class LateCueWarning(UserWarning):
    """An action can't start or finish at its moment, and does so later."""


@dataclass
class Pin:
    item: Item
    point: object  # as the author gave it
    edge: str
    constraint: T.Constraint
    offset: int  # original, on the frame grid

    @property
    def late(self):
        """How many seconds after its moment will do: none for the start that a delay below zero gives."""
        return self.item._waits[self.edge][0] if self.edge in self.item._waits else 0

    @property
    def site(self) -> tuple:
        return (self.item._waits[self.edge][1] if self.edge in self.item._waits else self.item._delay_site)[:2]

    @property
    def by_word(self) -> bool:
        from palladion.narration.narration import NarrationCue

        return isinstance(self.point, NarrationCue)

    def __str__(self) -> str:
        from .delays import as_given

        if self.edge not in self.item._waits:
            return as_given(self.item)
        if self.by_word:
            nth = f", {self.point.occurrence}" if self.point.occurrence > 1 else ""
            point = self.point._said(f"cue({self.point.phrase!r}{nth})")
        else:
            point = self.point if isinstance(self.point, TimePoint) else f"{float(self.point):g}"
        return f"{_name(self.item)}.{self.edge}({point})"


def keep_lengths(c):
    """Has what a script read went by for so many frames last as many."""
    for (a, edge, b, other), (item, _, frames) in c.s._script.assumed.items() if c.s._script is not None else ():
        if (a, edge, other) == (b, "start", "end") and a in c.intervals:
            c.intervals[a].min = c.intervals[a].preferred = c.intervals[a].max = frames


def recover(c, original):
    """Has each pin that can't be met wait in the compile's table; refuses those that would wait too long."""
    # What a script read may already have answered by the order that two moments gave.
    for (a, edge, b, other), (before, after, least) in c.s._script.assumed.items() if c.s._script is not None else ():
        if a == b:
            continue
        if a not in c.intervals or b not in c.intervals:
            raise original
        c.core.constrain(getattr(c.intervals[a], edge), getattr(c.intervals[b], other), lo=T.Flicks(least),
                         label=f"{_written(before)} before {_written(after)}", site=after.site)
    frame, pins = c.core.frame, c.pinned
    times = group_ends.Times(c, without=[p.constraint for p in pins])
    asks = [(times.time(p.constraint.a), times.time(p.constraint.b), p.offset // frame) for p in pins]
    early = {}  # those that end before their moment however long they last -> by how many frames

    def least(late=()) -> list:
        return times.least([x for k, x in enumerate(asks) if k not in early] + [
            (b, a, -(n + most)) for (a, b, n), most in zip(asks, late)])

    while True:
        try:
            at = least()
            break
        except group_ends.Circle as circle:
            round_ = [k for k, x in enumerate(asks) if k not in early and any(x is y for y in circle.needs)]
            short = next((k for k in round_ if pins[k].edge == "until"), None)
            if short is None:
                raise _in_a_circle([pins[k] for k in round_], original) from None
            early[short] = circle.by
    late = [at[b] - at[a] - n for a, b, n in asks]
    for k, most in enumerate(late) if not early else ():
        fewest = 0
        while fewest < most:
            try:
                least([*late[:k], fewest, *late[k + 1:]])
                break
            except group_ends.Circle as circle:  # nothing before the moment gives way, but another pin or a length
                fewest += circle.by
        late[k] = min(fewest, most)
    if not early:
        at = least(late)
    spans, wrong = times.spans(at), []

    def span(item) -> tuple:
        return spans[id(c.intervals[id(item)])]

    for k, (p, (a, b, n)) in enumerate(zip(pins, asks, strict=True)):
        d = (at[b] - at[a] - n if k not in early else -early[k]) * frame
        if not 0 <= d <= T.to_flicks(p.late):
            wrong.append((p.site, _message(c, p, d, span)))
        elif d:
            p.constraint.lo = p.constraint.hi = p.offset + d
            if p.edge == "at":
                c.slips[id(p.item)] = d
    if len(wrong) > 1:
        said = "".join(f"\n  {Path(file).name}:{line}: {' '.join(why)}" for (file, line), why in wrong)
        wrong = [(wrong[0][0], (f"these moments do not fit:{said}", "Change these times."))]
    for site, (why, fix) in wrong:
        raise solve.SolveRefused(original.code, why, *site, fix=fix) from None
    if not c.slips and all(p.constraint.lo == p.offset for p in pins):
        raise original  # it was not for the pins


def warn(c, answer):
    index = c._interval_indices()
    for p in c.pinned:
        if late := p.constraint.lo - p.offset:
            warnings.warn_explicit(" ".join(_message(c, p, late, lambda item: answer.intervals[index[id(item)]])),
                                   LateCueWarning, *p.site)


# -- what is said ------------------------------------------------------------------------------------------------------
def _name(item):
    if isinstance(item, (Parallel, Sequential)):
        members = list(dict.fromkeys(_written(x) for x in item.items))
        names = ", ".join(members[:3]) + (", ..." if len(members) > 3 else "")
        return f"{type(item).__name__}({names})"
    key = getattr(item, "key", None)
    return _written(item) + (f" {key!r}" if key else "")


def _seconds(c, frames: int) -> str:
    return f"{round(frames * c.core.frame / T.FLICKS_PER_SECOND, 3):g}"


def _in_a_circle(pins, original):
    if not pins:
        return original  # a contradiction independent of the pins
    first, *others = pins
    why = (" and ".join(f"{p} (line {p.site[1]})" for p in pins) + " wait for each other." if others else
           f"{first} waits for a moment that comes only after it has started.")
    return solve.SolveRefused(original.code, why, *first.site, fix="Hold one of them to something else.")


def _before(c, item, span):
    """What finished at this start, looking out through enclosing groups."""
    start = span(item)[0]
    if c.s._script is not None:
        for (a, edge, b, other), (before, *_) in c.s._script.assumed.items():
            if b == id(item) and (edge, other) == ("end", "start") and a in c.intervals and span(before)[1] == start:
                return before
    while True:
        place = c.places[id(item)]
        item = place.parent
        if item is None:
            return None
        if isinstance(item, Sequential) and place.index:
            prev = item.items[place.index - 1]
            if span(prev)[1] != start:
                return None
            while isinstance(prev, (Parallel, Sequential)) and prev.items:
                prev = max(prev.items, key=lambda x: span(x)[1])
            return prev


def _pulled_by(c, item, span):
    """What holds a late start from after it: the action that ends on its own moment and, with no
    `.at` and no `Hold` before it, starts as soon as `item` (or what follows it) is over, so that a
    gap longer than it lasts is taken up here; None where there is none."""
    pins = {id(p.item): p for p in c.pinned if p.edge == "until"}
    while True:
        end = span(item)[1]
        place = c.places[id(item)]
        while not (isinstance(place.parent, Sequential) and place.index + 1 < len(place.parent.items)):
            if place.parent is None or span(place.parent)[1] != end:
                return None
            place = c.places[id(place.parent)]
        item = place.parent.items[place.index + 1]
        if item._at is not None or id(item) not in c.intervals or span(item)[0] != end:
            return None
        pin = pins.get(id(item))
        if pin is not None:
            return item if pin.constraint.lo == pin.offset else None


def _longer(item, seconds: float) -> str:
    """How `item` is to last so many `seconds` more."""
    from palladion.animation import Succession

    if not hasattr(item, "length"):
        return f"Let what is in it last {seconds:.4g} s longer"
    if isinstance(item, Succession):  # its frames are fixed where it is written
        return "Write it as a Sequential, one action of which has a least and a most to last, run_time=(1, 5)"
    kind, least, *most = item.length
    lasts = math.ceil((float((most or [least])[0]) + seconds) * 10 - 1e-6) / 10
    how = f"run_time=({float(least):g}, {lasts:g})"
    return f"Let it last longer, {how}" if kind == "elastic" else \
        f"Give it a least and a most to last, {how}: it then takes as long as there is"


def _message(c, p, d, span) -> tuple:
    """By how much `p.item` misses its moment and what it waited for, and what to write."""
    previous = _before(c, p.item, span)
    seconds = abs(d) / T.FLICKS_PER_SECOND
    amount = f"{seconds:.4g} s"
    if p.edge not in p.item._waits:  # the start that a delay below zero gives, which is before what it overlaps
        lasts = f"{(span(p.point.item)[1] - span(p.point.item)[0]) * c.core.frame / T.FLICKS_PER_SECOND:.4g}"
        return f"{p} would start before what it overlaps: {_name(p.point.item)} lasts {lasts} s.", (
            f"Write .delay(-{lasts}) or more.")
    if d < 0:
        return f"{p} ends {amount} too early.", (
            _longer(p.item, seconds) + ". Or, to have it start later, put a P.Hold() before it in a Sequential.")
    allow = f"late={math.ceil(seconds * 1000) / 1000:g}"
    over = d > T.to_flicks(p.late)
    after = "" if previous is None else (f" after {_name(previous)} (line {previous.site[1]}), which runs until "
                                         f"{_seconds(c, span(previous)[1])} s")
    pulled = _pulled_by(c, p.item, span) if p.edge == "at" and previous is None else None
    if pulled is not None:
        fix = (f"Put a P.Hold() before {_name(pulled)}.until(...) (line {pulled.site[1]}): it starts where this one "
               "ends and lasts less than the time to its own moment, which pulls this one later. The Hold takes up "
               "that time instead.")
    elif p.by_word and previous is p.point.narration:
        fix = f"Play them together: scene.play(voice, {_name(p.item)}.{p.edge}(voice.{p.point._said(f'cue({p.point.phrase!r})')}))."
    elif p.edge == "until":
        fix = f"Shorten this run_time by {amount} or move the {'cue' if p.by_word else 'moment'} later."
    elif previous is not None and p.by_word:
        fix = f"Shorten the preceding run_time by {amount} or move the cue later."
    elif previous is not None:
        fix = "To start it then, write .at(first.end), with `first` the name of that one."
        if not isinstance(p.point, TimePoint):
            fix += " .at(s) counts from the start of the film, .delay(s) from that of the play."
    elif p.item._until is not None:
        longer = _longer(p.item, seconds)
        fix = f"To keep both {'cues' if p.by_word else 'moments'}, {longer[0].lower()}{longer[1:]}."
    else:
        fix = f"Move the {'cue' if p.by_word else 'moment'} {amount} later to reach the start of this play."
    if over:
        fix += f" To allow this, set {allow} instead of {float(p.late):g}."
    verb = p.edge == "at" and "start" or "end"
    return f"{p} {f'would {verb}' if over else f'{verb}s'} {amount} late{after}.", fix
