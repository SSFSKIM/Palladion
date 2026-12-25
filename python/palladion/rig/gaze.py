"""Where a face looks: `{"gaze": {"at": clock, "head": .3}}` in a pose, `face.look_at(clock)`, and how a look goes in time (`looks`).

**In a pose** these are controls of a name of their own, `GAZE`: for each thing it looks at, a point that is followed or a place of the figure by
its name, how much of the eyes is on it, `("eyes", thing)`, and by how much the head turns there, `("head", thing)`. What these leave of 1 has the
pose: it looks where its head is turned and by its `look`. "at" is 1 where it looks at anything; "steady", where the lids don't fall on a large turn.

**In time** the eyes and the head are weighed apart: a look comes over those before it as a share that goes from 0 to 1, the eyes' in two or
three frames and the head's later and longer (`Fit`), so a second look begins from wherever the first has come. "lids" is how far they are down by it."""

from __future__ import annotations

import math
from typing import Callable, Mapping, Sequence

import numpy as np

from . import looks
from .places import STEP, target

GAZE, AT, LIDS, STEADY = "gaze", ("gaze", "at"), ("gaze", "lids"), ("gaze", "steady")
#: How much of the way a head goes with the eyes unless it is said.
FOLLOWS = .45
#: By what angle the eyes and the head are thought to go where a script can't know it yet, in radians.
ABOUT = .35, .16


def told(v, number: Callable, own: Callable) -> dict:
    """The controls that a pose's `gaze` says; `own(point)`: whether a point is the posed figure's."""
    said = v if isinstance(v, Mapping) else {"at": v}
    if (odd := next((k for k in said if k not in ("at", "head", "blink")), None)) is not None or "at" not in said:
        raise ValueError(f"{GAZE!r}: a pose says what it looks `at`, how much of the way the `head` goes with the eyes and whether it may `blink` as it looks there, "
                         f"{{\"at\": clock, \"head\": .3}}, not {odd if odd is not None else said!r}")
    steady = {STEADY: 0.0 if said.get("blink", True) else 1.0}
    if said["at"] is None:
        return {AT: 0.0} | steady
    head = number(GAZE, said.get("head", FOLLOWS))
    if isinstance(head, float) and not 0 <= head <= 1:
        raise ValueError(f"{GAZE!r}: the head goes by a share of the way, 0 for the eyes alone and 1 for all of it, not {head:g}")
    to = target(said["at"], own, live=True)
    return {AT: 1.0, (GAZE, ("eyes", to)): 1.0, (GAZE, ("head", to)): head} | steady


def is_share(c) -> bool:
    """Whether a control is how much it looks at something."""
    return c[0] == GAZE and isinstance(c[1], tuple)


class Fit:
    """One look in the time there is for it: `looks.Look`, that sets out no earlier than `first`, whose head has come by `until`, and `slow`, not
    before."""

    def __init__(self, look: looks.Look, first: float = 0.0, until: float = math.inf, slow: bool = False):
        self.begins = max(look.begins, first)
        self.dart = max(min(look.at, until) - self.begins, 1e-3)
        room = until - self.begins
        self.head_begins = self.begins + min(max(look.head_begins - self.begins, 0.0), .3 * room)
        self.head_takes = max(until - self.head_begins if slow else min(look.head_takes, until - self.head_begins), 1e-3)
        self.down = max(self.begins + .5 * self.dart + .02, first + .075)
        self.up = self.down + .035 + .17
        self.deep = look.deep if self.up <= until or slow else 0.0
        #: When the last of it has come.
        self.ends = max(self.begins + self.dart, self.head_begins + self.head_takes, self.up if self.deep else 0.0)

    def eyes(self, t):
        return looks.smooth((t - self.begins) / self.dart)

    def head(self, t):
        return looks.lands((t - self.head_begins) / self.head_takes)

    def lids(self, t):
        return self.deep * looks.blink(t, self.down)

    def goes(self, control) -> tuple:
        """The share of its way that a control has gone, and from when until when it goes."""
        if control[1][0] == "head":
            return self.head, self.head_begins, self.head_begins + self.head_takes
        return self.eyes, self.begins, self.begins + self.dart


class AtOnce:
    """A look that is there at its moment, the head too, and at nothing else before: of a pose that is held until then."""

    deep = 0.0

    def __init__(self, at: float):
        self.at = self.ends = at

    def goes_over(self, t):
        return np.where(np.asarray(t) >= self.at - .5 * STEP, 1.0, 0.0)

    def goes(self, control) -> tuple:
        return self.goes_over, self.at - STEP, self.at


# -- in an act ---------------------------------------------------------------------------------


class Course:
    """A control through several looks, each over those before it (`pose.Way`): from `was` to each value by its share."""

    def __init__(self, was: float, steps: list):
        self.was, self.steps, self.first = was, steps, steps[0][2:] if steps else None
        #: When it changes at once.
        self.jumps = np.array([ends for *_, begins, ends in steps if ends - begins < 1.5 * STEP])
        self.times = np.array(sorted({0.0, *(t for *_, begins, ends in steps for t in (begins, ends))}))
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        out = np.full(np.shape(t), self.was)
        for to, goes, *_ in self.steps:
            out = out + (to - out) * goes(t)
        return out


class Falls:
    """The lids through several looks."""

    def __init__(self, fits: list):
        self.fits = fits
        self.times = np.array(sorted({0.0, *(t for f in fits for t in (f.down - .075, f.down, f.down + .035, f.up))}))
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        return np.max([f.lids(np.asarray(t, float)) for f in self.fits], axis=0)


def apart(poses: Mapping[float, Mapping]) -> tuple[dict, dict]:
    """An act's poses without what they say of a gaze, and that, for the moments that say any."""
    says = {t: {c: v for c, v in p.items() if c[0] == GAZE} for t, p in poses.items() if AT in p}
    return {t: type(p)({c: v for c, v in p.items() if c[0] != GAZE}, p.of, p.figure) if t in says else p for t, p in poses.items()}, says


def ways(says: Mapping[float, Mapping], start: Mapping, angles: Sequence[tuple], begins: Mapping[float, float], *, late: float = 0.0) -> dict:
    """The way of each control of a gaze through what an act's moments say of it. The eyes are on a thing at its moment, `late` seconds later;
    one in `begins` sets out there, and the head has come at the moment; at the moment itself, all of it is there at once. `angles`: by how much the eyes and the head go at each, in their order."""
    of = dict.fromkeys((AT, *(c for p in (start, *says.values()) for c in p if is_share(c))))
    was, steps, fits = {c: start.get(c, 0.0) for c in of}, {c: [] for c in of}, []
    for (turn, head), (t, p) in zip(angles, sorted(says.items(), key=lambda s: s[0])):
        if t == 0:
            was = {c: p.get(c, 0.0) for c in of}
            continue
        at, sets_out = max(t + late, .5 * t), begins.get((t, GAZE), begins.get(t))
        slow = sets_out is not None
        if sets_out == t:  # it is held until then
            for c in of:
                steps[c].append((p.get(c, 0.0), *AtOnce(t).goes(c)))
            continue
        look = looks.Look(at, turn, head, not p.get(STEADY))
        if slow:
            sets_out = max(sets_out + late, .5 * sets_out)
            look = looks.Look(sets_out + look.dart, turn, head, look.blinks)
        fit = Fit(look, until=at if slow else math.inf, slow=slow)
        fits.append(fit)
        for c in of:
            steps[c].append((p.get(c, 0.0), *fit.goes(c)))
    out = {c: Course(was[c], steps[c]) for c in of}
    return out | ({LIDS: Falls(fits)} if any(f.deep for f in fits) else {})


__all__ = ["AT", "FOLLOWS", "GAZE", "apart", "told", "ways"]
