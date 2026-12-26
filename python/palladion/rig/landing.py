"""What hangs loose lands on something and lies there: a scarf over a head, hair on a shoulder, a rope's end on the floor.

**Between two frames it goes in small steps** (`RATE` a second, so alike at any number of frames). In each its bones swing as `loose.swing` has them, and what has come
into something is put out of it, with the rest of the chain, which keeps its length: so what lies on a head holds up what hangs from it, before and behind. As
long as it lies on something it is `limp`: each place of it falls by its own weight, as a rope's does.

**It lies on what is under it.** Of a limb it meets what faces up (`STEEP`): past that it goes on down, before the limb or behind it by the order in which the two
are painted. What is before one part of a body, as it was drawn or since it went down there, is before all of it, and nothing of that holds it until it has been off
the whole: a scarf before the chest goes on before an arm.

**It stays where it lies** (`rub`): where a bone first touches, that place of the limb and that place of the bone hold together, and only what pulls harder than it
presses moves the one along the other. So it goes with a head that nods, and doesn't creep."""

from __future__ import annotations

import math
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.mobject.values import fold

from .contact import Lies, at_first, nearest
from .loose import Stage, Swung, swing
from .spring import Spring

#: How many steps a second is cut into.
RATE = 120
#: How often in a step what touches and what keeps the bones' lengths have their turn.
OFTEN = 8
#: How far from straight up a limb's outside may face and still hold something, as its cosine: some 70 degrees.
STEEP = .34
#: How far a bone may be folded back on the one before it, as the cosine of what is between them: some 140 degrees.
FOLD = -.77
#: What is pressed together along itself by so much of its length gives way to a side by as much.
GIVES = .01
#: In how many seconds the bones of what lies come to go as fast as those beside them: cloth and rope don't rattle.
EVENS = .08
#: In how many seconds what comes to lie on something is limp, and what has left it goes by its springs again: late, for what hangs over a shoulder leaves it for moments, and
#: springs that came and went with that would throw it about.
SOON, LATE = .06, .5
#: A pose that turns a bone so far from how it hangs (radians) has it and what hangs on it: they go as posed, and none of that is limp. A throw is a pose, and what is posed to lie there does.
ASKS = 1.0
#: What lies on something and turns no farther than this in a frame (radians, each bone) stands.
RESTS = 2e-5


class On(NamedTuple):
    """Something to lie on, a capsule in the scene, at the frame before (`was`) and at this one (`now`): x, y, x, y of its two ends and how far it has turned. `r`: how thick it is
    at them. `steep`: `STEEP`, or -1 for what holds on all sides. `thick`: how far from it each bone lies, as thick as is what is drawn on it; less where it was drawn nearer. `seen`:
    whether it is there now, of several drawings one. `of`: which body it is of."""

    was: tuple
    now: tuple
    r: tuple
    thick: Sequence
    steep: float = STEEP
    seen: object = True
    of: int = 0


class Hangs(NamedTuple):
    """How a chain hangs, each at the frame before and at this one: the place of its root in the scene, how far what carries it has turned, and how far from there the pose has each bone."""

    root: tuple
    carrier: tuple
    lies: Sequence[tuple]


#: How many numbers the state has of a bone: its swing (`loose.Swung`), then what it lies on, 1 for the first of these, with a bit above that for each that it has been off; where it is held on that, in
#: the space of that; and how far along the bone.
SWUNG, LIES = 7, 4


def begins(turns: Sequence, places: Sequence[tuple]) -> tuple:
    """The state of a chain that hangs at rest, `turns` of its bones and the `places` of their roots in the scene."""
    return *(v for t, p in zip(turns, places) for v in (t, 0.0, t, *p, 0.0, 0.0)), *(-1.0, 0.0, 0.0, 0.0) * len(turns), 0.0


def _deep(a, b, on: tuple, r, thick, m) -> tuple:
    """How deep a bone from a to b, so `thick`, is in a capsule, the way out, and how far along the bone."""
    s, f = nearest(a, b, on[:2], on[2:4], m)
    dx, dy = a[0] + s * (b[0] - a[0]) - on[0] - f * (on[2] - on[0]), a[1] + s * (b[1] - a[1]) - on[1] - f * (on[3] - on[1])
    d = m.sqrt(dx * dx + dy * dy + 1e-18)
    return thick + r[0] + f * (r[1] - r[0]) - d, dx / d, dy / d, s


def _far(a, b, m):
    dx, dy = b[0] - a[0], b[1] - a[1]
    return m.sqrt(dx * dx + dy * dy + 1e-18)


def _chosen(which, among: Sequence[tuple], m) -> tuple:
    """The `which`-th of these, 1 the first."""
    out = among[0]
    for j, one in enumerate(among[1:], 2):
        out = tuple(m.where(m.eq(which, float(j)), v, o) for v, o in zip(one, out))
    return out


def step(bones: Sequence[tuple], how: Spring, hangs: Hangs, linear: tuple, tilt, ons: Sequence[On], state: Sequence, dt: float, elapsed, *,
         rub: float, limp: float = 1.0, m=X) -> tuple:
    """What a frame of `dt` seconds does to a chain, `bones` at rest, that may lie on `ons`: its `state` (`begins`) after it. `linear`, `tilt`: what takes a way in the
    figure into the scene, and how far that turns. `rub`: how much of what presses holds; `limp`: how far what lies falls by its own weight."""
    n, many = len(bones), max(1, round(RATE * dt))
    h, sizes, bits = dt / many, [math.hypot(*b) for b in bones], len(ons) + 1
    a_, b_, c_, d_ = linear
    det = a_ * d_ - b_ * c_
    outwards = lambda x, y: (a_ * x + c_ * y, b_ * x + d_ * y)  # noqa: E731
    inwards = lambda x, y: ((d_ * x - c_ * y) / det, (a_ * y - b_ * x) / det)  # noqa: E731
    w = 2 * math.pi * how.frequency
    falls = w * w * sum(sizes) / n * m.sqrt(abs(det)) * h * h  # as fast as a bone of it swings
    slows, soon, late, evens = math.exp(-2 * how.damping_ratio * w * h), *(1 - math.exp(-h / v) for v in (SOON, LATE, EVENS))

    def way(i: int, turn) -> tuple:
        (x, y), co, si = bones[i], m.cos(turn), m.sin(turn)
        return outwards(co * x - si * y, si * x + co * y)

    def small(k, *st):
        swung, held, lies = [st[SWUNG * i:SWUNG * (i + 1)] for i in range(n)], [st[SWUNG * n + LIES * i:SWUNG * n + LIES * (i + 1)] for i in range(n)], []
        between = lambda p, s=(k + 1) / many: p[0] + s * (p[1] - p[0])  # noqa: E731
        root, asked = tuple(map(between, hangs.root)), 0.0
        for turn in hangs.lies:
            asked = m.maximum(asked, m.minimum(abs(between(turn)) / ASKS, 1.0))
            lies.append(limp * st[-1] * (1 - asked))
        # As it swings by itself, and as it falls, each place of it from where it was.
        carrier, places, free, ways = between(hangs.carrier), [root], [], []
        x, y = (between(p, k / many) for p in hangs.root)
        gx, gy = outwards(*swung[0][5:])
        speeds = [s[1] for s in swung]
        beside_it = [sum(near) / len(near) for i in range(n) if (near := speeds[max(i - 1, 0):i] + speeds[i + 1:i + 2] or speeds[:1])]
        for i, b in enumerate(bones):
            t, speed, to, *more = swung[i]
            it = swing(i, b, how, h, places[-1], carrier, between(hangs.lies[i]), Swung(t, speed, to, tuple(more[:2]), tuple(more[2:])), inwards, tilt, elapsed - dt + (k + 1) * h, m)
            v, was, then = way(i, it.turn), way(i, t), way(i, t + slows * (speed + evens * (beside_it[i] - speed)) * h)
            x, y, gx, gy = x + was[0], y + was[1], gx + (then[0] - was[0]) / h, gy + (then[1] - was[1]) / h
            swings = places[-1][0] + v[0], places[-1][1] + v[1]
            places.append((swings[0] + lies[i] * (x + gx * h - swings[0]), swings[1] + lies[i] * (y + gy * h - falls - swings[1])))
            free.append(it), ways.append(was)
            carrier = it.turn
        long = [_far((0.0, 0.0), way(i, it.turn), m) for i, it in enumerate(free)]
        there = [tuple(map(between, zip(on.was, on.now))) for on in ons]
        # What it touches, and by what it is held.
        lying, holds, meets = [], [], []
        for i in range(n):
            code, px, py, along = held[i]
            fresh, off = code < 0, m.floor(m.maximum(code, 0.0) / bits)
            was_on, a, b = m.maximum(code, 0.0) - bits * off, places[i], places[i + 1]
            most, best, now_off = 0.0, (0.0, 0.0, 1.0, .5), 0.0
            near, before = [], {}
            for j, on in enumerate(ons):
                deep, nx, ny, s = _deep(a, b, there[j], on.r, on.thick[i], m)
                was_off = m.eq(m.floor(off / 2 ** j) - 2 * m.floor(off / 2 ** (j + 1)), 1.0) & ~fresh
                near.append((deep, nx, ny, s, was_off))
                before[on.of] = before.get(on.of, False) | (deep > 0) & ~was_off
            for j, (on, (deep, nx, ny, s, was_off)) in enumerate(zip(ons, near)):
                up, held_by_it = ny >= on.steep, m.eq(was_on, j + 1.0)
                is_off = (deep <= 0) | was_off & up & (held_by_it | ~before[on.of])
                if on.seen is not True:
                    is_off = is_off & on.seen
                now_off = now_off + m.where(is_off, 1.0, 0.0) * 2.0 ** j
                meets.append(m.where(is_off, 1.0, 0.0))
                # What held it goes on holding it while it touches; else what it is deepest in.
                touches = is_off & up & (deep > m.where(held_by_it, -.02 * long[i], 0.0))
                much = m.where(held_by_it, 1e6, deep)
                better = touches & (much > most)
                most, best = m.where(better, much, most), tuple(m.where(better, v, o) for v, o in zip((j + 1.0, nx, ny, s), best))
            which, nx, ny, s = best
            same = m.eq(which, was_on) & (which > 0)
            x, y, _, _, turned = _chosen(which, there, m)  # where it was held, in the scene now; a new hold begins where it is
            co, si, along = m.cos(turned), m.sin(turned), m.where(same, along, s)
            at = tuple(p + along * (q - p) for p, q in zip(a, b))
            hx, hy = m.where(same, x + co * px - si * py, at[0]), m.where(same, y + si * px + co * py, at[1])
            holds += [which, -ny, nx, hx, hy, along]
            lying.append((which, now_off, x, y, co, si))

        # What the turns need of all this goes along with them, or each would work it out anew (`expr.loop`).
        capsules = [v for t in there for v in t[:4]] + [v for on in ons for v in on.r]

        def once(_, *q):
            p, press, drag, more = [q[4 * n:4 * n + 2], *zip(q[:2 * n:2], q[1:2 * n:2])], list(q[2 * n:3 * n]), list(q[3 * n:4 * n]), q[4 * n + 2:]
            size, more = more[:n], more[n:]
            hold, more = [more[6 * i:6 * i + 6] for i in range(n)], more[6 * n:]
            meet, more = more[:n * len(ons)], more[n * len(ons):]
            body = [(more[4 * j:4 * j + 4], more[4 * len(ons) + 2 * j:4 * len(ons) + 2 * j + 2]) for j in range(len(ons))]

            def move(i, s, x, y):
                """Takes a place of a bone, `s` of its length on, by (x, y), each end as much as it has part in it; the root stays."""
                wa, wb = (0.0 if i == 0 else 1 - s), s
                k = 1 / (wa * (1 - s) + wb * s + 1e-6)
                (ax, ay), (bx, by) = p[i], p[i + 1]
                p[i], p[i + 1] = (ax + k * wa * x, ay + k * wa * y), (bx + k * wb * x, by + k * wb * y)

            for i in range(n):
                which, tx, ty, hx, hy, along = hold[i]
                for j, on in enumerate(ons):
                    deep, nx, ny, s = _deep(p[i], p[i + 1], *body[j], on.thick[i], m)
                    push = m.where((meet[i * len(ons) + j] > 0) & (ny >= on.steep), m.maximum(deep, 0.0), 0.0)
                    move(i, s, push * nx, push * ny)
                    press[i] = press[i] + m.where(m.eq(which, j + 1.0), push, 0.0)
                (ax, ay), (bx, by) = p[i], p[i + 1]
                off = (ax + along * (bx - ax) - hx) * tx + (ay + along * (by - ay) - hy) * ty
                to = m.where(which > 0, m.clip(drag[i] - off, -rub * press[i], rub * press[i]), 0.0)
                move(i, along, (to - drag[i]) * tx, (to - drag[i]) * ty)
                drag[i] = to
                (ax, ay), (bx, by) = p[i], p[i + 1]
                k = (1 - size[i] / _far(p[i], p[i + 1], m)) / (1 if i == 0 else 2)
                p[i + 1] = bx - k * (bx - ax), by - k * (by - ay)
                if i:
                    p[i] = ax + k * (bx - ax), ay + k * (by - ay)
            for i in range(1, n):
                (ax, ay), (bx, by), (cx, cy) = p[i - 1], p[i], p[i + 1]
                g, one, two = _far(p[i - 1], p[i + 1], m), size[i - 1], size[i]
                x, y = (cx - ax) / g, (cy - ay) / g
                # What is pressed together along itself gives way to a side.
                short = m.maximum(one - _far(p[i - 1], p[i], m), 0.0) + m.maximum(two - _far(p[i], p[i + 1], m), 0.0)
                k = m.where(short > GIVES * two, GIVES * two, 0.0) * m.where(x * (by - ay) - y * (bx - ax) > -1e-6 * two, 1.0, -1.0)
                p[i] = bx - k * y, by + k * x
                # And folds back on itself so far and no farther.
                k = more[i - n] * .5 * m.maximum(m.sqrt(one * one + two * two + 2 * FOLD * one * two) - g, 0.0)
                p[i + 1] = cx + k * x, cy + k * y
                if i > 1:
                    p[i - 1] = ax - k * x, ay - k * y
            return (*(v for at in p[1:] for v in at), *press, *drag, *q[4 * n:])

        got = m.loop(OFTEN, (*(v for q in places[1:] for v in q), *(0.0,) * (2 * n), *root, *long, *holds, *meets, *capsules, *lies), once)
        p = [root, *zip(got[:2 * n:2], got[1:2 * n:2])]
        out, kept, on_something, rounds = [], [], 0.0, 0.0
        for i in range(n):
            it, (which, now_off, x, y, co, si), t = free[i], lying[i], swung[i][0]
            fx, fy = inwards(*ways[i])

            def turned(q):
                gx, gy = inwards(q[i + 1][0] - q[i][0], q[i + 1][1] - q[i][1])
                return m.arctan2(fx * gy - fy * gx, fx * gx + fy * gy)

            by_itself, by_all = turned(places), turned(p)
            speed = it.speed + lies[i] * (by_itself / h - it.speed) + (by_all - by_itself) / h
            to = it.to + rounds  # the same way, told by as many whole turns as the bone before it
            rounds = -math.tau * m.floor((t + by_all - to) / math.tau + .5)
            out += [t + by_all + rounds, speed, to, *it.was, *it.went]
            press, drag, (_, _, _, hx, hy, along) = got[2 * n + i], got[3 * n + i], holds[6 * i:6 * i + 6]
            slid = abs(drag) >= rub * press * (1 - 1e-9)
            hx, hy = (m.where(slid, a + along * (b - a), v) for v, a, b in zip((hx, hy), p[i], p[i + 1]))
            kept += [which + bits * now_off, co * (hx - x) + si * (hy - y), co * (hy - y) - si * (hx - x), along]
            if i or n == 1:  # its first bone always lies on what it hangs from
                on_something = m.where(press > 0, 1.0, on_something)
        return (*out, *kept, m.where(on_something > 0, st[-1] + soon * (1 - st[-1]), st[-1] * (1 - late)))

    after = m.loop(many, tuple(state), small)
    # What stirs no more stands: a still frame is then one frame, kept. How far it is held goes on, so that nothing creeps by being let stand.
    still = after[-1] > .5
    for i in range(n):
        still = still & (abs(after[SWUNG * i] - state[SWUNG * i]) < RESTS)
    return tuple(m.where(still, was, now) for was, now in zip(state, after))


# -- in a film ------------------------------------------------------------------------------------------------------------
class Lands(NamedTuple):
    """How a chain lands, by the author: `rub`, `limp` (`step`), and how thick it lies on a limb, None as it is drawn."""

    rub: float
    limp: float
    thick: float | None


#: How much of the width of what is drawn on it lies over the edge of a limb: a scarf over a head is seen from its broad side, and half of it lies before the head.
OVER = .5
#: What was drawn no deeper in a limb than this share of the two's thickness lies on it as it was drawn.
DRAWN = .5


class Hung(NamedTuple):
    """A loose chain of a figure as its expressions have it: each bone at rest, what it hangs from (`skeleton.Placed`), how far the pose has it, its three trackers (`loose.bone`), how thick what is
    drawn on it is there, and how far it had turned as the film begins."""

    bones: list
    root: tuple
    carrier: object
    lies: list
    nodes: list
    thick: list


def writes(chain: Hung, how: Spring, stage: Stage, linear: tuple, ons: Callable[[float], list], floor: Callable[[], object], lands: Lands) -> Callable[[float], list]:
    """The steps of a chain that lands, for a `Stepped`; `ons`, `floor`: the capsules it may lie on and how high the ground is, None for none, when the film is written."""
    n = len(chain.bones)

    def all_of(dt: float) -> list:
        steps: list = []
        pair = lambda t: (t.read("value", 0), t.read("value", 1))  # noqa: E731
        size = X.sqrt(abs(linear[0] * linear[3] - linear[1] * linear[2]) + 1e-18)

        def kept(first, second, becomes=None) -> tuple:
            """What these two numbers were a frame ago; `becomes`: which of the state's numbers they are, else they are what goes by the figure."""
            if becomes is None and all(isinstance(fold(v), float) for v in (first, second)):
                return first, second
            node = Tracker()
            node.value = first, second
            steps.append((node, becomes if becomes is not None else (first, second)))
            return pair(node)

        def was(values: Sequence) -> list:
            values = [*values, *(0.0,) * (len(values) % 2)]
            return [v for two in zip(values[::2], values[1::2]) for v in kept(*two)]

        root = stage.out(*chain.root)
        before = was([*root, chain.carrier, *chain.lies])
        hangs = Hangs(tuple(zip(before[:2], root)), (before[2], chain.carrier), list(zip(before[3:], chain.lies)))
        its = [v if lands.thick is None else lands.thick for v in chain.thick]
        lying = [(c, [OVER * v * size for v in its]) for c in ons(OVER * min(its) * at_first(size, 1.0))]
        if (y := floor()) is not None:
            deep = 40.0 * sum(math.hypot(*b) for b in chain.bones)
            lying.append((Lies((-1e3 * deep, y - deep), (1e3 * deep, y - deep), 0.0, deep, deep, True, -1), [v * size for v in its]))
        joints = _drawn(chain, stage, linear)
        on = [On((*was([*c.a, *c.b]), was([c.turn])[0]), (*c.a, *c.b, c.turn), (c.ra, c.rb), _as_drawn(joints, c, thick), seen=c.seen, of=c.of) for c, thick in lying]
        state, back = [], []
        for i, (at, went, swung) in enumerate(chain.nodes):
            last = Tracker()
            last.value = swung.base("value")[0], 0.0
            k = SWUNG * i
            steps += [(swung, (k, k + 1)), (last, (k + 2, None)), (at, (k + 3, k + 4)), (went, (k + 5, k + 6))]
            state += [*pair(swung), last.read("value", 0), *pair(at), *pair(went)]
        for i in range(n):
            k = SWUNG * n + LIES * i
            for a, first in ((0, -1.0), (2, 0.0)):
                node = Tracker()
                node.value = first, 0.0
                steps.append((node, (k + a, k + a + 1)))
                back += pair(node)
        node = Tracker()
        node.value = 0.0, 0.0
        steps.append((node, ((SWUNG + LIES) * n, None)))
        after: list = []

        def now(s, of) -> tuple:
            if not after:
                after.append(step(chain.bones, how, hangs, linear, stage.tilt, on, (*state, *back, node.read("value", 0)), dt, s.elapsed, rub=lands.rub, limp=lands.limp))
            return tuple(0.0 if v is None else after[0][v] if isinstance(v, int) else v for v in of)

        return [(t, lambda s, of=of: now(s, of)) for t, of in steps]

    return all_of


def _drawn(chain: Hung, stage: Stage, linear: tuple) -> list | None:
    """Where the chain's joints are in the scene as the film begins; None where that isn't known when it is written."""
    x, y, a, b, c, d = (at_first(v) for v in (*stage.out(*chain.root), *linear))
    turns, out = [at_first(swung.base("value")[0]) for _, _, swung in chain.nodes], [(x, y)]
    if None in (x, y, a, b, c, d, *turns):
        return None
    for (bx, by), t in zip(chain.bones, turns):
        p, q = math.cos(t) * bx - math.sin(t) * by, math.sin(t) * bx + math.cos(t) * by
        x, y = x + a * p + c * q, y + b * p + d * q
        out.append((x, y))
    return out


def _as_drawn(joints: list | None, c: Lies, thick: Sequence) -> list:
    """How far from a capsule each bone lies: as it was drawn where that was a little nearer, or it would start up as the film begins."""
    *on, ra, rb = (at_first(v) for v in (*c.a, *c.b, c.ra, c.rb))
    wide = [at_first(v) for v in thick]
    if joints is None or None in (*on, ra, rb, *wide):
        return list(thick)
    out = []
    for a, b, t, own in zip(joints, joints[1:], wide, thick):
        deep, _, up, _ = _deep(a, b, on, (ra, rb), t, np)
        out.append(own - deep * (1 + 1e-9) - 1e-9 if 0 < deep < DRAWN * (t + max(ra, rb)) and up >= STEEP else own)
    return out
