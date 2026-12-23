"""What hangs loose and comes after: a scarf's end, a sash, a braid, a tail.

Each bone is a pendulum on a spring: it goes towards the way it lies on the bone before it, the air holds it back, and it is
late when what it hangs from sets off and swings on when that stops. Bones keep their lengths. It has memory, so it is
stepped frame by frame as the scene is built, and a frame drawn reads what was found."""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Callable, Sequence

from palladion import expr as X
from palladion.core import Tracker
from palladion.core.nodes import Updater

from .spring import over

#: Nearer to where it goes than this (radians), and as slow a second, a bone stands: a still figure is then a still frame.
STILL = 1e-5
#: How much the air's speed adds to the damping.
GUST = .5


@dataclass(frozen=True)
class Loose:
    """How a chain hangs. `frequency` (Hz) and `damping_ratio` are the first bone's spring; each further bone is `slower`.
    `weight`: how far it hangs by its own weight, whatever way its root is turned: 0 not at all, 1 altogether. `air`: how
    much it streams behind when carried along, 1 as a spring in still air; `inertia` how much a jolt throws it. `limit`: how far
    (radians) either may turn a bone from where it would lie. `bend`: how far from the bone before it a bone turns freely; it
    never turns twice as far, so a chain that is thrown about does not roll itself up. `flutter`: how far it waves (radians) when
    carried fast, `beat` times a second.

    Fast is said against the bones' own size and spring, so a chain does the same on a figure twice as large."""

    frequency: float = 1.8
    damping_ratio: float = .28
    slower: float = .88
    weight: float = .6
    air: float = 1.0
    inertia: float = 1.0
    limit: float = 1.2
    bend: float = .4
    flutter: float = 0.0
    beat: float = 3.0

    def __post_init__(self):
        for n in ("frequency", "slower", "limit", "bend"):
            if not getattr(self, n) > 0:
                raise ValueError(f"{n}: what hangs loose has one above 0, not {getattr(self, n)!r}" + ("; a stiff piece has a high frequency" if n != "slower" else ""))


def hanging(bones: Sequence, root: Sequence, turn, how: Loose = Loose(), *, during, dt: float, keep: Callable[[Tracker], object],
            key: str = "loose") -> tuple[list[tuple], list]:
    """A loose chain over the interval `during`: `bones`, each bone's way at rest, hang from `root`, a place that varies, on what
    has turned by `turn`. Gives the joints, the root first, and each bone's turn. Its trackers are handed to `keep`, which
    puts them into the scene; `dt` is the scene's frame in seconds."""
    bones = [(float(x), float(y)) for x, y in (tuple(b)[:2] for b in bones)]
    if (0, 0) in bones:
        raise ValueError(f"bone {bones.index((0, 0))} of what hangs loose has no length")
    base, carrier = tuple(X.lift(c) for c in root), X.lift(turn)
    joints, turns = [base], []
    for i, (bx, by) in enumerate(bones):
        size = math.hypot(bx, by)
        f = how.frequency * how.slower ** i
        w = 2 * math.pi * f
        (a, b), (c, d) = (tuple(map(float, row)) for row in over(dt, f, how.damping_ratio))
        # One updater's writes read each other at the frame before: where the base was, and how fast it went.
        u, was, went, swung = Updater(), Tracker(key=f"{key} base {i}"), Tracker(key=f"{key} speed {i}"), Tracker(key=f"{key} {i}")
        way = carrier * (1 - how.weight)
        was.value, went.value, swung.value = base, (0.0, 0.0), (way, 0.0)  # it begins at rest, where it hangs
        going = tuple((base[k] - was.read("value", k)) / dt for k in (0, 1))

        def swing(s, base=base, going=going, way=way, went=went, before=carrier, i=i):
            t, speed = s.value
            co, si = X.cos(t), X.sin(t)
            dx, dy = co * bx - si * by, si * bx + co * by
            drag = 2 * how.damping_ratio * w * how.air
            fx, fy = (-how.inertia * (going[k] - went.read("value", k)) / dt - drag * going[k] for k in (0, 1))
            push = (dx * fy - dy * fx) / (size * size * w * w)
            fast = X.sqrt(going[0] * going[0] + going[1] * going[1] + 1e-18) / (w * size)
            if how.flutter:
                push = push + how.flutter * X.tanh(fast / 2) * X.sin(2 * math.pi * how.beat * s.elapsed - 1.1 * i)
            to = way + how.limit * X.tanh(push / how.limit)
            off = t - to
            off, speed = a * off + b * speed, c * off + d * speed
            speed = speed * X.exp(-GUST * how.air * w * dt * fast)  # the faster the air, the less it swings to and fro in it
            still = (abs(off) < STILL) & (abs(speed) < STILL)
            t = X.where(still, to, to + off)
            if i:
                past = X.maximum(abs(t - before) - how.bend, 0.0) / how.bend
                t = X.where(past > 0, before + X.sign(t - before) * how.bend * (2 - X.exp(-past)), t)
                speed = speed * X.exp(-past)
            return t, X.where(still, 0.0, speed)

        swung.step("value", swing, during=during, updater=u)
        went.step("value", lambda s, going=going: going, during=during, updater=u)
        was.step("value", lambda s, base=base: base, during=during, updater=u)
        for t in (was, went, swung):
            keep(t)
        carrier = swung.read("value", 0)
        co, si = X.cos(carrier), X.sin(carrier)
        base = base[0] + co * bx - si * by, base[1] + si * bx + co * by
        joints.append(base), turns.append(carrier)
    return joints, turns
