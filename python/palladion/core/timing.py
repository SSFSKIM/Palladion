"""Time for the Python core: integer Flicks, intervals, groups and constraints (root I3).

Durations given as numbers are seconds and become whole Flicks (1/705,600,000 s);
`Flicks(n)` is exact. Intervals carry (min, preferred, max); a Sequential group runs
its children back to back, a Parallel group starts them together. A group ends with
its last child (Parallel: the child of the latest preferred end), or later if a
constraint holds it, after every child that can has stretched. A constraint `b - a in [lo, hi]` relates any two time points. The solve that
places all of it on the frame grid runs at build (K1.c), never in Python.

Every bound on the wire is hard: the solve meets it exactly between frames and
rounds it inward on the frame grid. A beat whose duration is not a whole number of
frames therefore states its softness as a window, [floor, ceil] of the duration in
whole frames with the exact duration preferred, so it lands on the nearer frame.
An unanchored chain of such beats drifts by up to half a frame per beat; a cue or
a pinned total absorbs the drift, hard offsets cannot.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from fractions import Fraction
import math

from palladion.expr import call_site


def site_of(site) -> tuple[str, int]:
    """`site=` as given, (file, line) with a positive line, or the caller's site when None:
    a generator (a timeline compiler) names the author's line instead of its own."""
    if site is None:
        return call_site()
    if (not isinstance(site, tuple) or len(site) != 2 or not isinstance(site[0], str)
            or isinstance(site[1], bool) or not isinstance(site[1], int)):
        raise TypeError(f"site= is (file: str, line: int), not {site!r}")
    if site[1] <= 0:
        raise ValueError(f"site=: a line is positive, not {site[1]}")
    return site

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
    n, d = t.as_integer_ratio()  # round(Fraction(t) * FLICKS_PER_SECOND), whose arithmetic is slower
    whole, rest = divmod(n * FLICKS_PER_SECOND, d)
    return whole + (2 * rest > d or 2 * rest == d and whole % 2)


LEAF, SEQUENTIAL, PARALLEL = 0, 1, 2


@dataclass(eq=False)
class TimePoint:
    kind: int  # TimeAnchorKind
    target: object = None  # Interval, Cue or None (scene start)


@dataclass(eq=False)
class Cue:
    name: str
    time: int  # Flicks
    site: tuple[str, int] = ("<unknown>", 0)  # the SDK's own (the wire's Cue holds none)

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
    # A writer of `node` must either carry the node's index into `Scene.timing_wire` or keep
    # its refusal there (timing_wire refuses an interval that names a node).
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


# A weight is 0 or a whole multiple of 1/65536 in (0, 256] on the wire (the solve
# uses it exactly); the SDK stores the nearest such multiple of what the author wrote.
WEIGHT_UNIT = 65536
WEIGHT_MIN, WEIGHT_MAX = Fraction(1, 256), 256


def to_weight(w) -> float:
    """An authored weight as the wire stores it, or ValueError at the author's line."""
    if type(w) is float and w == 1.0:  # nearly every interval's
        return 1.0
    if isinstance(w, bool) or not isinstance(w, (int, float, Fraction)):
        raise TypeError(f"a weight is a number, not {type(w).__name__}")
    if not math.isfinite(w) or not (w == 0 or WEIGHT_MIN <= w <= WEIGHT_MAX):
        raise ValueError(f"a weight is 0 or in [1/256, 256], got {w!r}")
    return round(Fraction(w) * WEIGHT_UNIT) / WEIGHT_UNIT


def frame_flicks(rate: Fraction) -> int:
    """Flicks per frame at `rate` frames per second, which must be a whole number."""
    f = FLICKS_PER_SECOND / Fraction(rate)
    if f.denominator != 1:
        raise ValueError(f"a frame at {rate} fps is not a whole number of Flicks (every standard "
                         "rate's is: 24, 25, 30, 48, 50, 60, 120, 240 and their /1.001 forms)")
    return int(f)


def rounds_away(flicks: int, frame: int) -> bool:
    """Whether a length nothing else sets is no frames: of two whole lengths as near, the solve takes the shorter."""
    return 2 * flicks <= frame


def nearest_frame(at, frame: int = 1) -> int:
    """The frame the solve gives a time that nothing else sets, `at` in the unit in which a frame is `frame` long."""
    return math.ceil(Fraction(at) / frame - Fraction(1, 2))


def make_interval(duration=None, *, min=None, max=None, weight=1.0, label="", group=LEAF, children=(),
                  frame: int = 1, site=None) -> Interval:
    """`duration` alone gives the window [floor, ceil] of it in whole `frame`s, the
    exact duration preferred; an explicit `min` or `max` is hard as given."""
    pref = 0 if duration is None else to_flicks(duration)
    window = duration is not None and group == LEAF
    lo = (pref // frame * frame if window else 0) if min is None else to_flicks(min)
    hi = (-(-pref // frame) * frame if window else INT64_MAX) if max is None else to_flicks(max)
    if not lo <= pref <= hi:
        raise ValueError(f"interval bounds must satisfy min <= preferred <= max, got {lo}, {pref}, {hi}")
    return Interval(lo, pref, hi, to_weight(weight), group, list(children), None, label, site_of(site))
