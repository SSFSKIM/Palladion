"""When exact words conflict, ask the same solver for the least total slip in frames.

For this question alone the only waits (the solver's first rank) measure lateness.
An empty detached sequence charges just its own length. The regular waits become
free leaves, keeping their bounds. Thus no amount of stretching or holding buys a
frame of lateness. Pin the resulting offsets and let the ordinary solve decide
everything else, including how elasticity fills gaps. No extra clocks on the wire.
"""

from __future__ import annotations

import math
import warnings
from dataclasses import dataclass
from pathlib import Path

from palladion.core import timing as T

from . import solve
from .animation import Item, Parallel, Sequential
from .composition import _written


class LateCueWarning(UserWarning):
    """A word came before the animation could start or finish."""


@dataclass
class Pin:
    item: Item
    cue: object
    edge: str
    constraint: T.Constraint
    offset: int  # original, on the frame grid

    @property
    def limit(self):
        return T.to_flicks(self.cue.late)


def _probe(c, *, diagnose=False):
    """For a diagnosis, charge only what exceeds each allowance, so a window
    that can fit is not reported alongside a different one that cannot."""
    table = c.core.timing_fork(omit=(p.constraint for p in c.word_pins))
    waits = {iv: iv.group for iv in table.intervals() if not iv.children and iv.group != T.LEAF}
    for p in c.word_pins:
        # Shift both points forward for negative cue offsets: even a probe
        # may not start an interval before the first frame.
        word = max(0, p.offset)
        edge = T.Flicks(max(0, -p.offset))
        lag = table.seq(site=p.cue.site)
        table.constrain(p.constraint.b, lag.end, lo=edge, hi=edge, site=p.cue.site)
        if not diagnose:
            t = T.Flicks(word)
            table.constrain(p.constraint.a, lag.start, lo=t, hi=t, site=p.cue.site)
            lag.max = min(p.limit, 1 << 48)
        else:
            # Start the meter anywhere in the allowed window. For an end
            # unable to reach its word, charge the distance in reverse.
            limit = T.Flicks(min(word + p.limit, 1 << 48))
            low = T.Flicks(word) if p.edge == "at" else None
            table.constrain(p.constraint.a, lag.start, lo=low, hi=limit, site=p.cue.site)
            if p.edge == "until":
                early = table.seq(site=p.cue.site)
                table.constrain(lag.start, early.start, lo=0, hi=0, site=p.cue.site)
                table.constrain(p.constraint.a, early.end, lo=T.Flicks(word), site=p.cue.site)
    try:
        for iv in waits:
            iv.group = T.LEAF
        wire = table.timing_wire()
    finally:
        for iv, kind in waits.items():
            iv.group = kind
    answer = solve.solved_frames(wire)
    index = c._interval_indices()
    slips = []
    for p in c.word_pins:
        target = answer.intervals[index[id(p.cue.narration)]][0]
        edge = answer.intervals[index[id(p.item)]][0 if p.edge == "at" else 1]
        slips.append((edge - target) * table.frame - p.offset)
    return slips, answer


def recover(c, original):
    # Script reads can already depend on the order two words gave actions on
    # the same object. Keep that handoff even if one word has to move.
    if c.s._script is not None:
        for (a, b), (before, after, apart) in c.s._script.word_order.items():
            if a not in c.intervals or b not in c.intervals:
                raise original
            if apart:  # on one frame, the first would read what the second sets
                c.core.constrain(getattr(c.intervals[a], apart), c.intervals[b].start, lo=T.Flicks(c.core.frame),
                                 label=f"{_written(before)} a frame before {_written(after)}", site=after.site)
            c.core.constrain(c.intervals[a].end, c.intervals[b].start, lo=0,
                             label=f"{_written(before)} before {_written(after)}", site=after.site)
    try:
        slips, _ = _probe(c)
    except solve.SolveRefused as error:
        if error.code not in ("TIMING_CONFLICT", "GRID_INFEASIBLE"):
            raise
        try:
            slips, answer = _probe(c, diagnose=True)
        except solve.SolveRefused:
            raise original from None  # a contradiction independent of the words
        misses = [(p, d) for p, d in zip(c.word_pins, slips, strict=True) if not 0 <= d <= p.limit]
        if not misses:
            raise original from None
        lines = []
        for p, d in misses:
            file, line = p.cue.site
            lines.append(f"  {Path(file).name}:{line}: {_message(c, p, d, answer)}")
        raise solve.SolveRefused(original.code, "These words do not fit:\n" + "\n".join(lines),
                                 *misses[0][0].cue.site, fix="Adjust the timings above or move the cues.") from None
    for p, d in zip(c.word_pins, slips, strict=True):
        if d:
            p.constraint.lo = p.constraint.hi = p.offset + d
            if p.edge == "at":
                c.slips[id(p.item)] = d


def warn(c, answer):
    for p in c.word_pins:
        slip = p.constraint.lo - p.offset
        if slip:
            warnings.warn_explicit(_message(c, p, slip, answer), LateCueWarning, *p.cue.site)


def _name(item):
    if isinstance(item, (Parallel, Sequential)):
        members = list(dict.fromkeys(_written(x) for x in item.items))
        names = ", ".join(members[:3]) + (", ..." if len(members) > 3 else "")
        return f"{type(item).__name__}({names})"
    key = getattr(item, "key", None)
    return _written(item) + (f" {key!r}" if key else "")


def _before(c, item, answer):
    """What finished at this start, looking out through enclosing groups."""
    indices = c._interval_indices()
    start = answer.intervals[indices[id(item)]][0]
    if c.s._script is not None:
        for (a, b), (before, *_) in c.s._script.word_order.items():
            if b == id(item) and answer.intervals[indices[a]][1] == start:
                return before
    while True:
        place = c.places[id(item)]
        item = place.parent
        if item is None:
            return None
        if isinstance(item, Sequential) and place.index:
            prev = item.items[place.index - 1]
            if answer.intervals[indices[id(prev)]][1] != start:
                return None
            while isinstance(prev, (Parallel, Sequential)) and prev.items:
                prev = max(prev.items, key=lambda x: answer.intervals[indices[id(x)]][1])
            return prev


def _pulled_by(c, item, answer):
    """What holds a late start from after it: the action that ends on its own word and, with no
    `.at` and no `Hold` before it, starts as soon as `item` (or what follows it) is over, so that a
    gap longer than it lasts is taken up here; None where there is none."""
    indices = c._interval_indices()
    pins = {id(p.item): p for p in c.word_pins if p.edge == "until"}
    while True:
        end = answer.intervals[indices[id(item)]][1]
        place = c.places[id(item)]
        while not (isinstance(place.parent, Sequential) and place.index + 1 < len(place.parent.items)):
            if place.parent is None or answer.intervals[indices[id(place.parent)]][1] != end:
                return None
            place = c.places[id(place.parent)]
        item = place.parent.items[place.index + 1]
        if item._at is not None or id(item) not in indices or answer.intervals[indices[id(item)]][0] != end:
            return None
        pin = pins.get(id(item))
        if pin is not None:
            return item if pin.constraint.lo == pin.offset else None


def _message(c, p, d, answer):
    previous = _before(c, p.item, answer)
    nth = f", {p.cue.occurrence}" if p.cue.occurrence > 1 else ""
    word = p.cue._said(f"cue({p.cue.phrase!r}{nth})")
    seconds = abs(d) / T.FLICKS_PER_SECOND
    amount = f"{seconds:.4g} s"
    when = "starts" if p.edge == "at" else "ends"
    subject = f"{_name(p.item)}.{p.edge}({word})"
    if d < 0:
        return (f"{subject} ends {amount} too early. Increase its run_time by {amount} "
                "or add P.Hold() before it in a Sequential.")
    after = f" after {_name(previous)} (line {previous.site[1]})" if previous is not None else ""
    pulled = _pulled_by(c, p.item, answer) if p.edge == "at" and previous is None else None
    if pulled is not None:
        fix = (f"Put a P.Hold() before {_name(pulled)}.until(...) (line {pulled.site[1]}): it starts where this one "
               "ends and lasts less than the time to its own word, which pulls this one later. The Hold takes up "
               "that time instead.")
    elif previous is p.cue.narration:
        fix = f"Play them together: scene.play(voice, {_name(p.item)}.{p.edge}(voice.{word}))."
    elif p.edge == "until":
        fix = f"Shorten this run_time by {amount} or move the cue later."
    elif previous is not None:
        fix = f"Shorten the preceding run_time by {amount} or move the cue later."
    elif p.item._until is not None:
        fix = f"Increase its maximum run_time by {amount} to keep both cues."
    else:
        fix = f"Move the cue {amount} later to reach the start of this play."
    if d > p.limit:
        allow = math.ceil(seconds * 1000) / 1000
        fix += f" To allow this, set late={allow:g} instead of {float(p.cue.late):g}."
    return f"{subject} {when} {amount} late{after}. {fix}"
