"""Time for the Python core: integer Flicks, intervals, groups and constraints (root I3).

Durations given as numbers are seconds and become whole Flicks (1/705,600,000 s);
`Flicks(n)` is exact. Intervals carry (min, preferred, max); a Sequential group runs
its children back to back, a Parallel group starts them together and ends with the
last. A constraint `b - a in [lo, hi]` relates any two time points. The solve that
places all of it on the frame grid runs at build (K1.c), never in Python.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from fractions import Fraction

from palladion.expr import call_site

FLICKS_PER_SECOND = 705_600_000
INT64_MIN = -(2**63)
INT64_MAX = 2**63 - 1


class Flicks(int):
    """An exact duration or time in Flicks."""

    def __repr__(self) -> str:
        return f"Flicks({int(self)})"


def to_flicks(t) -> int:
    """Seconds (int, float or Fraction) or Flicks, as whole Flicks."""
    if isinstance(t, Flicks):
        return int(t)
    if isinstance(t, bool) or not isinstance(t, (int, float, Fraction)):
        raise TypeError(f"a time is seconds or Flicks, not {type(t).__name__}")
    return round(Fraction(t) * FLICKS_PER_SECOND)


LEAF, SEQUENTIAL, PARALLEL = 0, 1, 2


@dataclass(eq=False)
class TimePoint:
    kind: int  # TimeAnchorKind
    target: object = None  # Interval, Cue or None (scene start)


@dataclass(eq=False)
class Cue:
    name: str
    time: int  # Flicks

    @property
    def point(self) -> TimePoint:
        return TimePoint(3, self)


@dataclass(eq=False)
class Interval:
    """A timing interval. Use `Scene.beat`, `Scene.seq` and `Scene.par`."""

    min: int
    preferred: int
    max: int
    weight: float = 1.0
    group: int = LEAF
    children: list[Interval] = field(default_factory=list)
    node: object = None
    label: str = ""
    site: tuple[str, int] = ("<unknown>", 0)

    @property
    def start(self) -> TimePoint:
        return TimePoint(1, self)

    @property
    def end(self) -> TimePoint:
        return TimePoint(2, self)


SCENE_START = TimePoint(0, None)


@dataclass(eq=False)
class Constraint:
    a: TimePoint
    b: TimePoint
    lo: int
    hi: int
    label: str = ""
    site: tuple[str, int] = ("<unknown>", 0)


def make_interval(duration=None, *, min=None, max=None, weight=1.0, label="", group=LEAF, children=()) -> Interval:
    pref = 0 if duration is None else to_flicks(duration)
    lo = pref if min is None and duration is not None and group == LEAF else (0 if min is None else to_flicks(min))
    hi = pref if max is None and duration is not None and group == LEAF else (INT64_MAX if max is None else to_flicks(max))
    if not lo <= pref <= hi:
        raise ValueError(f"interval bounds must satisfy min <= preferred <= max, got {lo}, {pref}, {hi}")
    return Interval(lo, pref, hi, float(weight), group, list(children), None, label, call_site())
