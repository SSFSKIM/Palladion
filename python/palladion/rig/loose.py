"""What hangs loose and comes after: a scarf's end, a sash, a braid, a tail.

Each bone is a pendulum on a spring: it goes towards the way it lies on the bone before it, the air holds it back, and it is
late when what it hangs from sets off and swings on when that stops. Bones keep their lengths. It has memory, so it is
stepped frame by frame as the scene is built (`timeline.stepped`), and a frame drawn reads what was found."""

from __future__ import annotations

import math
from typing import Callable, NamedTuple, Sequence

from palladion import expr as X
from palladion.core import Tracker
from palladion.core.nodes import Updater

from .spring import Spring, over

#: Nearer to where it goes than this (radians), and as slow a second, a bone stands: a still figure is then a still frame.
STILL = 1e-5
#: How much the air's speed adds to the damping.
GUST = .5
#: What goes this many times the bone's length from one frame to the next has been put elsewhere, and throws nothing about.
CUT = 12.0

Loose = Spring


class Stage(NamedTuple):
    """Where the space a chain is told in stands in the scene, whose air and whose down it feels: `out(x, y)` a place there,
    `inwards(x, y)` a way of the scene in that space, `tilt` how far that space is turned from the scene's."""

    out: Callable
    inwards: Callable
    tilt: object


HERE = Stage(lambda x, y: (x, y), lambda x, y: (x, y), 0.0)


def bone(nodes: Sequence[Tracker], i: int, way: tuple[float, float], root: tuple, carrier, how: Spring, stage: Stage = HERE,
         lies=0.0, put=setattr) -> tuple:
    """The bone `i` of a loose chain, `way` at rest, from the place `root` on what has turned by `carrier`; `lies`: how far from
    there the pose has it. `nodes`: its three trackers, where its root was, how fast that went, and its own turn. Gives its turn
    and what a frame of so many seconds does, for a `Stepped`. `put(node, name, value)` says where they begin: at rest, as it hangs."""
    was, went, swung = nodes
    bx, by = float(way[0]), float(way[1])
    size = math.hypot(bx, by)
    if not size:
        raise ValueError(f"bone {i} of what hangs loose has no length")
    f = how.frequency * how.slower ** i
    w, limit = 2 * math.pi * f, 1.2 if how.limit is None else how.limit
    way = carrier * (1 - how.weight) - stage.tilt * how.weight + lies
    base = stage.out(*root)
    put(was, "value", base), put(went, "value", (0.0, 0.0)), put(swung, "value", (way, 0.0))

    def writes(dt: float) -> list:
        (a, b), (c, d) = (tuple(map(float, row)) for row in over(dt, f, how.damping_ratio))
        # One updater's writes read each other at the frame before: where the root was, and how fast it went.
        going = stage.inwards(*((base[k] - was.read("value", k)) / dt for k in (0, 1)))
        far = CUT * size / dt
        cut = going[0] * going[0] + going[1] * going[1] > far * far
        going = tuple(X.where(cut, went.read("value", k), going[k]) for k in (0, 1))

        def swing(s):
            t, speed = s.value
            co, si = X.cos(t), X.sin(t)
            dx, dy = co * bx - si * by, si * bx + co * by
            drag = 2 * how.damping_ratio * w * how.air
            fx, fy = (-how.inertia * (going[k] - went.read("value", k)) / dt - drag * going[k] for k in (0, 1))
            push = (dx * fy - dy * fx) / (size * size * w * w)
            fast = X.sqrt(going[0] * going[0] + going[1] * going[1] + 1e-18) / (w * size)
            if how.flutter:
                push = push + how.flutter * X.tanh(fast / 2) * X.sin(2 * math.pi * how.beat * s.elapsed - 1.1 * i)
            to = way + limit * X.tanh(push / limit)
            off = t - to
            off, speed = a * off + b * speed, c * off + d * speed
            speed = speed * X.exp(-GUST * how.air * w * dt * fast)  # the faster the air, the less it swings to and fro in it
            still = (abs(off) < STILL) & (abs(speed) < STILL)
            t = X.where(still, to, to + off)
            if i:
                before = carrier + lies
                past = X.maximum(abs(t - before) - how.bend, 0.0) / how.bend
                t = X.where(past > 0, before + X.sign(t - before) * how.bend * (2 - X.exp(-past)), t)
                speed = speed * X.exp(-past)
            return t, X.where(still, 0.0, speed)

        return [(swung, swing), (went, lambda s: going), (was, lambda s: base)]

    return swung.read("value", 0), writes


def hanging(bones: Sequence, root: Sequence, turn, how: Spring = Spring(), *, during, dt: float, keep: Callable[[Tracker], object],
            key: str = "loose") -> tuple[list[tuple], list]:
    """A loose chain in a scene of core nodes over the interval `during`: `bones`, each bone's way at rest, hang from `root`, a
    place that varies, on what has turned by `turn`. Gives the joints, the root first, and each bone's turn. Its trackers are
    handed to `keep`, which puts them into the scene; `dt` is the scene's frame in seconds."""
    bones = [(float(x), float(y)) for x, y in (tuple(b)[:2] for b in bones)]
    base, carrier = tuple(X.lift(c) for c in root), X.lift(turn)
    joints, turns = [base], []
    for i, (bx, by) in enumerate(bones):
        nodes = Tracker(key=f"{key} base {i}"), Tracker(key=f"{key} speed {i}"), Tracker(key=f"{key} {i}")
        carrier, writes = bone(nodes, i, (bx, by), base, carrier, how)
        u = Updater()
        for node, step in writes(dt):
            node.step("value", step, during=during, updater=u)
        for t in nodes:
            keep(t)
        co, si = X.cos(carrier), X.sin(carrier)
        base = base[0] + co * bx - si * by, base[1] + si * bx + co * by
        joints.append(base), turns.append(carrier)
    return joints, turns
