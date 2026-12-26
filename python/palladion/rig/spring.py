"""What comes after something else, as a mass on a spring does: hair and cloth behind the head that carries them, a tail, a
flag. `P.Spring(frequency=2, damping_ratio=.3)` says how; `.follow(value)` is a value that comes after another, and a rig's
`loose=` hangs a chain or a drawing's marks on one.

It has memory, so it is stepped frame by frame as the scene is compiled (`timeline.stepped`), over the whole film, and a frame
drawn reads what was found. **A plain read of it in a script is where it comes to rest**: what lies beside a tail is placed by
the tail that hangs still."""

from __future__ import annotations

import math
from dataclasses import dataclass, replace

import numpy as np

from palladion.core import Tracker
from palladion.expr import lift, where

#: Nearer to its target than this, and as slow a second, it stands on it: a still frame is then one frame, kept.
SETTLED = 1e-7
#: By how many seconds it is ahead of a spring in still air: a little of what damps it goes with what it hangs on. It is half a
#: frame of the 24 a second at which springs were tried and approved, and the same at any number of them.
LEAD = 1 / 48


@dataclass(frozen=True)
class Spring:
    """How something comes after what it follows. `frequency`: how often a second it swings, high for what is stiff and light;
    `damping_ratio`: 1 comes to rest without passing where it goes to, .3 passes it a few times. `limit`: how far it may get
    from there: a value's or a mark's own measure, for a bone radians (1.2 unless given).

    The rest is for what hangs in a chain, a tail, a scarf, a braid. Each further bone is `slower`. `weight`: how far it hangs
    by its own weight, whatever way its root is turned: 0 not at all, 1 altogether. `air`: how much it streams behind when
    carried along, 1 as a spring in still air; `inertia`: how much a jolt throws it. `bend`: how far from the bone before it a
    bone turns freely; it never turns twice as far, so a chain that is thrown about does not roll itself up. `flutter`: how far
    it waves (radians) when carried fast, `beat` times a second. Fast is said against the bones' own size and spring, so a
    chain does the same on a figure twice as large."""

    frequency: float = 1.8
    damping_ratio: float = .28
    limit: float | None = None
    slower: float = .88
    weight: float = .6
    air: float = 1.0
    inertia: float = 1.0
    bend: float = .4
    flutter: float = 0.0
    beat: float = 3.0

    def __post_init__(self):
        for n in ("frequency", "slower", "limit", "bend"):
            v = getattr(self, n)
            if v is not None and not v > 0:
                raise ValueError(f"{n}: what comes after something has one above 0, not {v!r}" + ("; a stiff piece has a high frequency" if n != "slower" else ""))
        if self.damping_ratio < 0:
            raise ValueError(f"damping_ratio: 0 or more, not {self.damping_ratio!r}")

    def but(self, **changes) -> "Spring":
        return replace(self, **changes)

    def follow(self, target):
        """A value, or a point, that comes after `target`: `P.Dot(P.Spring(2, .3).follow(dot.live.get_center()))`."""
        from palladion import expr as X
        from palladion.mobject.tracker import ValueTracker
        from palladion.mobject.values import fold, point

        if isinstance(target, ValueTracker):
            target = target.get_value()
        if isinstance(target, (tuple, list, np.ndarray)):
            return point(tuple(self.follow(v) for v in target))
        target = fold(target)
        if not isinstance(target, X.Expr):
            return target  # what stands still is followed standing
        late = ValueTracker(target)
        return self.after(late.node, target)

    def after(self, node, target):
        """Makes a tracker's node come after `target`; gives the value it then has."""
        from palladion import expr as X
        from palladion.timeline.stepped import Stepped

        node._stepped = Stepped(lambda dt: following(node, target, frequency=self.frequency, damping_ratio=self.damping_ratio, dt=dt))
        v = node.read("value", 0)
        return v if self.limit is None else target + self.limit * X.tanh((v - target) / self.limit)


def over(seconds: float, frequency: float, damping_ratio: float) -> np.ndarray:
    """What `seconds` do to how far a spring is from its target and how fast it goes, as a 2 x 2 matrix: the exact motion,
    so a step of any length is stable. `frequency` in Hz; `damping_ratio` 1 comes to rest without passing the target, .3
    passes it a few times."""
    if not frequency > 0 or damping_ratio < 0:
        raise ValueError(f"a spring has a frequency above 0 and a damping ratio of 0 or more, not {frequency} and {damping_ratio}")
    w, z, t = 2 * math.pi * frequency, damping_ratio, seconds
    if z < 1:
        q = w * math.sqrt(1 - z * z)
        c, s = math.cos(q * t), math.sin(q * t) / q
    elif z == 1:
        c, s = 1.0, t
    else:
        q = w * math.sqrt(z * z - 1)
        c, s = math.cosh(q * t), math.sinh(q * t) / q
    return math.exp(-z * w * t) * np.array([[c + z * w * s, s], [-w * w * s, c - z * w * s]])


def behind(frequency: float, damping_ratio: float) -> float:
    """By how many seconds a spring is late for a target that goes on straight: LEAD less than in still air, never early."""
    return max(damping_ratio / (math.pi * frequency) - LEAD, 0.0)


def following(late, target, *, frequency: float, damping_ratio: float, dt: float, far=None) -> list:
    """The steps, `[(tracker, step), ...]` of one updater, that make the tracker `late` come after `target`: its two components are
    the place and the speed, `dt` is the scene's frame in seconds. Over a frame the target goes straight from its last place to its
    new one, so the motion is the same however the time is cut into frames. What is farther from its target than `far` has been put
    elsewhere, and is there at once."""
    (a, b), (c, d) = (tuple(map(float, row)) for row in over(dt, frequency, damping_ratio))
    target, last = lift(target), Tracker()
    last.value = (target, 0.0)
    going = (target - last.read("value", 0)) / dt
    lag = going * behind(frequency, damping_ratio)

    def step(s):
        # Against a target that goes straight it is a spring about a place `lag` behind it, seen from what goes with it.
        off, speed = s.value[0] - last.read("value", 0) + lag, s.value[1] - going
        off, speed = a * off + b * speed - lag, c * off + d * speed + going
        rest = (abs(off) < SETTLED) & (abs(speed) < SETTLED)
        if far is not None:
            rest = rest | (abs(s.value[0] - target) > far)
        return where(rest, target, target + off), where(rest, 0.0, speed)

    return [(late, step), (last, lambda s: (target, 0.0))]
