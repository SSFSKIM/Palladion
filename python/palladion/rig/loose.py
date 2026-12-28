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

from .spring import Spring, behind, over

#: Nearer to where it goes than this (radians), and as slow a second, a bone stands: a still figure is then a still frame.
STILL = 1e-5
#: How much the air's speed adds to the damping.
GUST = .5
#: What goes this many times the bone's length from one frame to the next has been put elsewhere, and throws nothing about.
CUT = 12.0
#: What a bone feels of its root, where that was and how fast it went, is smoothed over so many seconds, so that one that sets off
#: at once throws it alike however short the frames are. At 24 a second, where loose chains were tried and approved, hardly at all.
JOLT = 1 / 80
#: A bone past its `bend` is turned back, and slowed, by as much as it is past it, so many times a second: there, once a frame.
STIFF = 24.0

Loose = Spring


class Stage(NamedTuple):
    """Where the space a chain is told in stands in the scene, whose air and whose down it feels: `out(x, y)` a place there,
    `inwards(x, y)` a way of the scene in that space, `tilt` how far that space is turned from the scene's."""

    out: Callable
    inwards: Callable
    tilt: object


HERE = Stage(lambda x, y: (x, y), lambda x, y: (x, y), 0.0)


def _hung(carrier, tilt, weight: float, i: int, m=X):
    """The way of a bone that goes by a share with what carries it and hangs by the rest: down from there by `weight` of the angle,
    as far as a right angle. Beyond that it goes over to whichever of the two has more of it, so that it has one way in every place of
    a turn and comes home with a whole one. A further bone goes with the one before it there, which hangs already."""
    if not weight:
        return carrier
    down = -(tilt + carrier)
    down = down - math.tau * m.floor(down / math.tau + .5)
    more = (weight >= .5 and not i) - weight
    return carrier + weight * down + (2 * more * m.sign(down) * m.maximum(abs(down) - math.pi / 2, 0.0) if more else 0.0)


def felt(bone: tuple[float, float], base: tuple, was: tuple, went: tuple, dt: float, inwards: Callable, m=X) -> tuple:
    """What a bone feels of its root, now at `base` in the scene, that `was` there and `went` so fast: how much faster it goes, whether it was put elsewhere,
    and how much of all that is this step's."""
    new = 1 - math.exp(-dt / JOLT)
    going = inwards(*((base[k] - was[k]) * new / dt for k in (0, 1)))
    far = CUT * math.hypot(*bone) * new / dt
    cut = going[0] * going[0] + going[1] * going[1] > far * far
    return tuple(m.where(cut, 0.0, going[k] - went[k]) for k in (0, 1)), cut, new


class Swung(NamedTuple):
    """The state of a bone: how far it has turned and how fast that goes, the way it goes to, where its root is and how fast that goes."""

    turn: object
    speed: object
    to: object
    was: tuple
    went: tuple


def swing(i: int, bone: tuple[float, float], how: Spring, dt: float, base: tuple, carrier, lies, state: Swung, inwards: Callable, tilt, elapsed, m=X,
          keeps=None, within: Callable | None = None) -> Swung:
    """What `dt` seconds do to the bone `i` of a loose chain, `bone` at rest, whose root is now at `base` in the scene, on what has turned by `carrier`; `lies`: how far
    from there the pose has it; `keeps`: how much of what turns it back past its `bend` there is, None for all; `within`: as `bone` has it."""
    bx, by = float(bone[0]), float(bone[1])
    size, f, (t, speed, lay, was, went) = math.hypot(bx, by), how.frequency * how.slower ** i, state
    w, limit = 2 * math.pi * f, 1.2 if how.limit is None else how.limit
    (a, b), (c, d) = (tuple(map(float, row)) for row in over(dt, f, how.damping_ratio))
    (faster, cut, new), stiff = felt((bx, by), base, was, went, dt, inwards, m), STIFF * dt
    going = tuple(went[k] + faster[k] for k in (0, 1))
    way = _hung(carrier, tilt, how.weight, i, m) + lies
    if within is not None:
        way = within(way)
    to = way if i else way + math.tau * m.floor((lay - way) / math.tau + .5)  # on from where it was, the same way round
    turning = (to - lay) / dt
    lag = turning * behind(f, how.damping_ratio)
    co, si = m.cos(t), m.sin(t)
    dx, dy = co * bx - si * by, si * bx + co * by
    drag = 2 * how.damping_ratio * w * how.air
    fx, fy = (-how.inertia * new / dt * faster[k] - drag * going[k] for k in (0, 1))
    push = (dx * fy - dy * fx) / (size * size * w * w)
    fast = m.sqrt(going[0] * going[0] + going[1] * going[1] + 1e-18) / (w * size)
    if how.flutter:
        push = push + how.flutter * m.tanh(fast / 2) * m.sin(2 * math.pi * how.beat * (elapsed - dt / 2) - 1.1 * i)
    push = limit * m.tanh(push / limit)
    # Its way turns evenly from the last step's to this one's (`spring.following`), and it is pushed alike all the while.
    off, speed = t - lay - push + lag, speed - turning
    off, speed = a * off + b * speed - lag, c * off + d * speed + turning
    speed = speed * m.exp(-GUST * how.air * w * dt * fast)  # the faster the air, the less it swings to and fro in it
    still = (abs(off) < STILL) & (abs(speed) < STILL)
    t = m.where(still, to + push, to + push + off)
    if i:
        before = carrier + lies
        past = m.maximum(abs(t - before) - how.bend, 0.0) / how.bend
        held = m.exp(-stiff * past)
        back = before + m.sign(t - before) * how.bend * (1 + m.minimum((1 - held) / stiff, 1.0))
        t = m.where(past > 0, back if keeps is None else t + keeps * (back - t), t)
        speed = speed * (held if keeps is None else 1 - keeps * (1 - held))
    if within is not None:
        free, t = t, within(t - to + way) + to - way
        speed = m.where(abs(t - free) > STILL, turning, speed)
    return Swung(t, m.where(still, 0.0, speed), to, tuple(m.where(cut, base[k], was[k] + new * (base[k] - was[k])) for k in (0, 1)),
                 tuple(went[k] + new * faster[k] for k in (0, 1)))


def bone(nodes: Sequence[Tracker], i: int, way: tuple[float, float], root: tuple, carrier, how: Spring, stage: Stage = HERE,
         lies=0.0, put=setattr, within: Callable | None = None) -> tuple:
    """The bone `i` of a loose chain, `way` at rest, from the place `root` on what has turned by `carrier`; `lies`: how far from
    there the pose has it. `nodes`: its three trackers, where its root was, how fast that went, and its own turn. Gives its turn
    and what a frame of so many seconds does, for a `Stepped`. `put(node, name, value)` says where they begin: at rest, as it hangs. `within(turn)`: the turn
    nearest to one that what it lies on leaves it; the bone is never beyond that, and goes along with what pushes it."""
    was, went, swung = nodes
    if not math.hypot(*map(float, way)):
        raise ValueError(f"bone {i} of what hangs loose has no length")
    to, base, last = _hung(carrier, stage.tilt, how.weight, i) + lies, stage.out(*root), Tracker()
    if within is not None:
        to = within(to)
    put(was, "value", base), put(went, "value", (0.0, 0.0)), put(swung, "value", (to, 0.0)), put(last, "value", (to, 0.0))

    def writes(dt: float) -> list:
        # One updater's writes read each other at the frame before: where the root was, how fast it went, and the bone's way.
        pair = lambda n: (n.read("value", 0), n.read("value", 1))  # noqa: E731
        faster, cut, new = felt(way, base, pair(was), pair(went), dt, stage.inwards)
        after = lambda s: swing(i, way, how, dt, base, carrier, lies, Swung(*s.value, last.read("value", 0), pair(was), pair(went)),  # noqa: E731
                                stage.inwards, stage.tilt, s.elapsed, within=within)
        return [(swung, lambda s: after(s)[:2]), (went, lambda s: tuple(s.value[k] + new * faster[k] for k in (0, 1))),
                (was, lambda s: tuple(X.where(cut, base[k], s.value[k] + new * (base[k] - s.value[k])) for k in (0, 1))), (last, lambda s: (after(s).to, 0.0))]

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
            keep(node)
        co, si = X.cos(carrier), X.sin(carrier)
        base = base[0] + co * bx - si * by, base[1] + si * bx + co * by
        joints.append(base), turns.append(carrier)
    return joints, turns
