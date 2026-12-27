"""What hangs loose lands on something and lies there: a scarf over a head, hair on a shoulder, a rope's end on the floor.

**Between two frames it goes in small steps** (`RATE` a second, so alike at any number of frames). In each its bones swing as `loose.swing` has them, and what has come
into something is put out of it. All of it is worked out in its bones' turns, so they keep their lengths, and a push on one place turns every bone as it would (`_answers`):
what lies on a head holds up what hangs from it, before and behind. As long as it lies on something it is `limp`: each place of it falls by its own weight, as a rope's
does. What hangs by its whole weight, `Spring(weight=1)`, is a rope all the time.

**A pose has it, and lets go.** A bone that a pose turns goes as posed and doesn't swing past that, and what hangs on it with it, before a limb that it comes to. A pose taken back at once lets go,
and what was thrown up falls from there (`ASKS`, `LETS`, `THROWN`).

**It lies on what is under it.** Of a limb it meets what faces up (`STEEP`): past that it goes on down, before the limb or behind it by the order in which the two
are painted. What is before one part of a body, as it was drawn or since it went down there, is before all of it, and nothing of that holds it until it has been off
the whole: a scarf before the chest goes on before an arm. What goes up before a limb and out over its upper edge hangs over that edge: a scarf up her face and over the crown.
What comes down on a limb with its end first slips off before it (`ENDS`): a lock of hair doesn't stand on a shoulder.

**It stays where it lies** (`rub`): where a bone first touches, that place of the limb and that place of the bone hold together, and only what pulls harder than it
presses moves the one along the other. So it goes with a head that nods, and doesn't creep."""

from __future__ import annotations

import math
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.mobject.values import fold

from .contact import Lies, at_first, firsts, nearest
from .loose import Stage, Swung, felt, swing
from .spring import Spring

#: How many steps a second is cut into.
RATE = 120
#: How often in a step each of its touches has its turn.
OFTEN = 12
#: How far from straight up a limb's outside may face and still hold something, as its cosine: some 70 degrees.
STEEP = .34
#: What comes down on a limb more end on than this goes on before it, or behind it, as it is painted: the square of how much of a bone goes along the limb there, some 57 degrees.
ENDS = .3
#: What ends before a limb is let go by it where it goes down more steeply than this, the square of its sine, some 30 degrees: it hangs past that, and what lies flat on it stays.
HANGS = .25
#: How often in a step it is worked out where the bones let it fall to, each time from where that was: what is swung fast turns far in one.
NEARER = 2
#: How stiff what lies is, of its bones' weight: cloth and rope fall in a bow over an edge, and not in a corner.
BENDS = .6
#: It falls as fast as this part of its whole length swings on its spring, into however many bones it is cut.
SWINGS = 6
#: How far a bone may be folded back on the one before it, from where the pose has it there (radians), and how fast one folded farther comes back, as after a pose (radians a second).
FOLD, UNFOLDS = 2.0, 6.0
#: The smallest circle that what is drawn on it bends round, its radius of half its thickness: as thick as the rope itself inside, and a lock of hair doesn't curl up as a wire does.
CURLS = 2.0
#: A figure that is flat to this share of its width, or this small, has no room for a chain to swing in: what hangs there stands until it opens again.
FLAT, NOTHING = 1e-4, 1e-8
#: Drawn no deeper in something than this, of a bone's length, it lies on it.
TOUCHES = 1e-6
#: How far off something may be for a bone to be kept from going into it in the same step, and how far a step at most puts it out, both of a bone's length.
REACH, PUSH = .3, .3
#: What stands end on to a thing gives way as if it leaned by this much, as its sine: a rope that comes down on the floor doesn't stand on it.
LEANS = .3
#: What gives when a push finds hardly anything that could turn, of the weight of a bone's end: what is stretched to its last bit over an edge doesn't throw itself about to get farther.
SOFT = 1.0
#: No bone turns faster than this (radians a second), whatever strikes it.
FASTEST = 30.0
#: In how many seconds the bones of what lies come to go as fast as those beside them: cloth and rope don't rattle.
EVENS = .08
#: In how many seconds what comes to lie on something is limp, and what has left it goes by its springs again: late, for what hangs over a shoulder leaves it for moments, and
#: springs that came and went with that would throw it about.
SOON, LATE = .06, .5
#: A pose that turns a bone so far from how it hangs (radians) has it and what hangs on it: they go as posed, and none of that is limp. A throw is a pose, and what is posed to lie there does.
ASKS = 1.0
#: From so much of that on it is led: it goes on before a limb that it comes to and lies on it only when let go. The floor always holds it.
LED = .5
#: One that is turned back faster than this (radians a second) has let go of it.
LETS = 10.0
#: What is turned farther than this from where its springs have it (radians), or was by a pose that lets go, has been thrown: it falls, and they don't pull it back.
THROWN = 1.5
#: What lies on something and turns no farther than this in a frame (radians, each bone) stands.
RESTS = 2e-5


#: Whose body the floor is.
GROUND = -1


class On(NamedTuple):
    """Something to lie on, a capsule in the scene, at the frame before (`was`) and at this one (`now`): x, y, x, y of its two ends and how far it has turned. `r`: how thick it is
    at them. `steep`: `STEEP`, or -1 for what holds on all sides. `thick`: how far from it each bone lies, as thick as is what is drawn on it; less where it was drawn nearer. `seen`:
    whether it is there now, of several drawings one. `of`: which body it is of. `limb`: a figure's, which is round: what comes on it end on slips off before it."""

    was: tuple
    now: tuple
    r: tuple
    thick: Sequence
    steep: float = STEEP
    seen: object = True
    of: int = 0
    limb: bool = True


class Hangs(NamedTuple):
    """How a chain hangs, each at the frame before and at this one: the place of its root in the scene, how far what carries it has turned, how far from there the pose has each bone,
    and how much of what carries it is the pose of the joint that it hangs from. `shapes`: of each bone how long the pose has it against its rest, how far its end is moved out of its
    place, two numbers in the space of the joint that carries it, and how far the pose turns that joint; None for one that is as it was drawn."""

    root: tuple
    carrier: tuple
    lies: Sequence[tuple]
    posed: tuple = (0.0, 0.0)
    shapes: Sequence | None = None


#: How many numbers the state has of a bone: its swing (`loose.Swung`), then what it lies on, 1 for the first of these, with a bit above that for each that it has been off; where it is held on that, in
#: the space of that; and how far along the bone.
SWUNG, LIES = 7, 4


def _deep(a, b, on: tuple, r, thick, m) -> tuple:
    """How deep a bone from a to b, so `thick`, is in a capsule, the way out, and how far along the bone."""
    s, f = nearest(a, b, on[:2], on[2:4], m)
    dx, dy = a[0] + s * (b[0] - a[0]) - on[0] - f * (on[2] - on[0]), a[1] + s * (b[1] - a[1]) - on[1] - f * (on[3] - on[1])
    d = m.sqrt(dx * dx + dy * dy + 1e-18)
    return thick + r[0] + f * (r[1] - r[0]) - d, dx / d, dy / d, s


def _over(p, on: tuple, r, m) -> tuple:
    """How deep a place is in a capsule, and the way out."""
    vx, vy, qx, qy = on[2] - on[0], on[3] - on[1], p[0] - on[0], p[1] - on[1]
    f = m.clip((qx * vx + qy * vy) / (vx * vx + vy * vy + 1e-18), 0.0, 1.0)
    dx, dy = qx - f * vx, qy - f * vy
    d = m.sqrt(dx * dx + dy * dy + 1e-18)
    return r[0] + f * (r[1] - r[0]) - d, dx / d, dy / d


def _chosen(which, among: Sequence[tuple], m) -> tuple:
    """The `which`-th of these, 1 the first."""
    out = among[0]
    for j, one in enumerate(among[1:], 2):
        out = tuple(m.where(m.eq(which, float(j)), v, o) for v, o in zip(one, out))
    return out


def _answers(turns: Sequence[tuple], stiff, m) -> list[list]:
    """How a chain answers when it is turned: by how much each bone turns (first) for a push of 1 on another's turn (second), its bones' lengths kept, and as much weight at
    the end of each. `turns`: which way the end of a bone goes as it turns; `stiff`: how much two beside each other are kept from bending. (The inverse of its inertia, by Cholesky's way without roots.)"""
    n = len(turns)
    low, own = [[0.0] * n for _ in range(n)], []
    for i in range(n):
        row = [(n - i) * (turns[i][0] * turns[j][0] + turns[i][1] * turns[j][1]) for j in range(i + 1)]
        row[i] = row[i] + ((i > 0) + (i < n - 1)) * stiff
        if i:
            row[i - 1] = row[i - 1] - stiff
        for j in range(i):
            for k in range(j):
                row[j] = row[j] - row[k] * low[j][k]
        for j in range(i):
            low[i][j] = row[j] / own[j]
            row[i] = row[i] - row[j] * low[i][j]
        own.append(row[i])
    # The inverse of `low`, and from it that of the whole.
    back = [[0.0] * n for _ in range(n)]
    for i in range(n):
        back[i][i] = 1.0
        for j in range(i):
            back[i][j] = -low[i][j]
            for k in range(j + 1, i):
                back[i][j] = back[i][j] - low[i][k] * back[k][j]
    out = [[0.0] * n for _ in range(n)]
    for i in range(n):
        for j in range(i + 1):
            out[i][j] = out[j][i] = _sum(back[k][i] * back[k][j] / own[k] for k in range(i, n))
    return out


def _sum(of):
    out = None
    for v in of:
        out = v if out is None else out + v
    return 0.0 if out is None else out


def begins(joints: Sequence, ons: Sequence[tuple], size, m) -> list:
    """What each bone of a chain that stands at `joints` is off as it begins, the first number of its hold in the state (`LIES`). `ons`: of each thing the capsule, how thick it is at
    its ends, how thick each bone lies there, and its `steep`. What it was drawn deep in (`DRAWN`), or beneath, it hangs before; what it touches it lies on; and it is always off the floor."""
    out = []
    for i, (a, b) in enumerate(zip(joints, joints[1:])):
        off = 0.0
        for j, (at, r, thick, steep) in enumerate(ons):
            if steep > 0:
                deep, _, up, _ = _deep(a, b, at, r, thick[i], m)
                off = off + 2.0 ** j * m.where((deep <= TOUCHES * size) | (up >= steep) & (deep <= DRAWN * abs(thick[i])), 1.0, 0.0)
            else:
                off = off + 2.0 ** j
        out.append((len(ons) + 1) * off)
    return out


def _wound(was, now, m) -> tuple:
    """An angle at the frame before and at this one, the short way round."""
    by = now - was
    return was, was + by - math.tau * m.floor(by / math.tau + .5)


def step(bones: Sequence[tuple], how: Spring, hangs: Hangs, linear: tuple, tilt, ons: Sequence[On], state: Sequence, dt: float, elapsed, *,
         rub: float, limp: float = 1.0, springs: Sequence[tuple] | None = None, folds: Sequence[float] | None = None, begin: bool = True, m=X) -> tuple:
    """What a frame of `dt` seconds does to a chain, `bones` at rest, that may lie on `ons`: its `state` (`SWUNG`) after it. `linear`, `tilt`: what takes a way in the
    figure into the scene, and how far that turns. `rub`: how much of what presses holds; `limp`: how far what lies falls by its own weight. All of it falls and is held back by `how`;
    `springs`: on which each bone swings by itself, and the how-manieth it is there. `folds`: how far each bone may be folded back on the one before it.
    `begin`: whether the state may not say yet what it is off, below 0."""
    n, many, rope = len(bones), max(1, round(RATE * dt)), how.weight >= 1  # what hangs by its whole weight falls and swings as a rope does, touched or not
    h, sizes, bits = dt / many, [math.hypot(*b) for b in bones], len(ons) + 1
    springs, folds, shapes = springs or [(i, how) for i in range(n)], folds or [FOLD] * (n - 1), hangs.shapes or [None] * n
    # Flat, or shrunk to nothing, it stands: worked out on a figure as large as it was drawn, and not taken.
    wide = .5 * sum(v * v for v in linear)
    flat = (abs(linear[0] * linear[3] - linear[1] * linear[2]) <= FLAT * wide) | (wide <= NOTHING)
    a_, b_, c_, d_ = (m.where(flat, own, v) for own, v in zip((1.0, 0.0, 0.0, 1.0), linear))
    det = a_ * d_ - b_ * c_
    outwards = lambda x, y: (a_ * x + c_ * y, b_ * x + d_ * y)  # noqa: E731
    inwards = lambda x, y: ((d_ * x - c_ * y) / det, (a_ * y - b_ * x) / det)  # noqa: E731
    w, size = 2 * math.pi * how.frequency, sum(sizes) / n * m.sqrt(abs(det))
    falls = w * w * size * n / SWINGS * h * h
    air = 2 * how.damping_ratio * w * how.air * h
    slows, calms = math.exp(-2 * how.damping_ratio * w * h), [1 - math.exp(-4 * math.pi * s.frequency * max(1 - s.damping_ratio, 0.0) * h) for _, s in springs]
    soon, late, evens = (1 - math.exp(-h / v) for v in (SOON, LATE, EVENS))

    spins = [_wound(on.was[4], on.now[4], m) for on in ons]

    def drawn(turns: Sequence, between: Callable) -> list:
        """The bones as the pose has them, so long and moved so far out of their places; turned as they are they end where they are drawn."""
        out, before = [], between(hangs.carrier)
        for b, turn, shape in zip(bones, turns, shapes):
            if shape is not None:
                long, dx, dy, posed = map(between, shape)
                co, si = m.cos(before + posed - turn), m.sin(before + posed - turn)
                b = long * b[0] + co * dx - si * dy, long * b[1] + si * dx + co * dy
            out.append(b)
            before = turn
        return out

    def small(k, *st):
        swung, held, lies = [st[SWUNG * i:SWUNG * (i + 1)] for i in range(n)], [st[SWUNG * n + LIES * i:SWUNG * n + LIES * (i + 1)] for i in range(n)], []
        at_large = []
        between = lambda p, s=(k + 1) / many: p[0] + s * (p[1] - p[0])  # noqa: E731
        ways = drawn([s[0] for s in swung], between)

        def way(i: int, turn) -> tuple:
            """A bone in the scene, and which way its end goes as it turns."""
            (x, y), co, si = ways[i], m.cos(turn), m.sin(turn)
            return outwards(co * x - si * y, si * x + co * y), outwards(-si * x - co * y, co * x - si * y)

        root = tuple(map(between, hangs.root))
        # What a pose has: the bone that it turns and what hangs on that; where it throws, all of it.
        asked, posed, thrown, has = [], [], 0.0, 0.0
        for turn in (hangs.posed, *hangs.lies):
            much, lets_go = abs(between(turn)), abs(turn[0]) - abs(turn[1]) > LETS * dt
            has, thrown = m.maximum(has, m.where(lets_go, 0.0, m.minimum(much / ASKS, 1.0))), m.maximum(thrown, m.where(much > THROWN, m.where(lets_go, .5, 1.0), 0.0))
            asked.append(has)
        for has in asked[1:]:
            has = m.where(thrown > .5, 1.0, has)
            lies.append(limp * (1.0 if rope else st[-1]) * (1 - has)), at_large.append(has < LED), posed.append(has)
        # How it falls: every place goes on as it went and down, a jolt of what it hangs from leaves it behind and the air holds it back, as far as the bones let it.
        speeds = [s[1] for s in swung]
        beside_it = [sum(near) / len(near) for i in range(n) if (near := speeds[max(i - 1, 0):i] + speeds[i + 1:i + 2] or speeds[:1])]
        speeds = [slows * (v + evens * (o - v)) for v, o in zip(speeds, beside_it)]
        faster, _, new = felt(bones[0], root, swung[0][3:5], swung[0][5:], h, inwards, m)
        x, y = outwards(*(-h * (how.inertia * new * f + air * (v + f)) for v, f in zip(swung[0][5:], faster)))
        y, goes, falling, stiff = y - falls, [], [swung[i][0] + speeds[i] * h for i in range(n)], BENDS * falls * size
        for i in range(n):
            (ux, uy), (vx, vy) = way(i, swung[i][0])
            x, y = x + ux + vx * speeds[i] * h, y + uy + vy * speeds[i] * h
            goes.append((x, y))
        for _ in range(NEARER):
            turns, rests, (x, y) = [], [], (0.0, 0.0)
            for i in range(n):
                (vx, vy), turning = way(i, falling[i])
                x, y = x + vx, y + vy
                turns.append(turning), rests.append((goes[i][0] - x, goes[i][1] - y))
            answers = _answers(turns, stiff, m)
            pushed = [_sum(turns[i][0] * rx + turns[i][1] * ry for rx, ry in rests[i:]) for i in range(n)]
            for i in range(n - 1):
                by = stiff * (falling[i + 1] - falling[i] - between(hangs.lies[i + 1]))
                pushed[i], pushed[i + 1] = pushed[i] + by, pushed[i + 1] - by
            falling = [falling[i] + _sum(answers[i][j] * pushed[j] for j in range(n)) for i in range(n)]
        # As it swings by itself, where it isn't limp.
        carrier, places, free, turned = between(hangs.carrier), [root], [], []
        keeps = m.where(thrown > .5, 1.0, 1 - limp * (1.0 if rope else st[-1]))  # what lies folds farther than a spring lets it (`FOLD`), and a small pose of it doesn't snap that back
        for i, b in enumerate(bones):
            t, speed, to, *more = swung[i]
            it = swing(*springs[i][:1], b, springs[i][1], h, places[-1], carrier, between(hangs.lies[i]), Swung(t, speed, to, tuple(more[:2]), tuple(more[2:])), inwards, tilt, elapsed - dt + (k + 1) * h, m, m.where(posed[i] > 0, keeps, 1.0))
            goes_by = (it.to - to) / h  # what a pose has comes to where that has it and doesn't swing past
            it = it._replace(speed=it.speed - posed[i] * calms[i] * (it.speed - goes_by))
            off = it.turn - falling[i]
            round_ = math.tau * m.floor(off / math.tau + .5)
            now = falling[i] + (1 - lies[i]) * (off - round_)
            (vx, vy), _ = way(i, now)
            places.append((places[-1][0] + vx, places[-1][1] + vy))
            free.append(it._replace(turn=now, speed=it.speed + lies[i] * ((falling[i] - t) / h - it.speed), to=it.to - round_)), turned.append(now)
            carrier = it.turn
        there = [(*map(between, zip(on.was[:4], on.now[:4])), between(spin)) for on, spin in zip(ons, spins)]
        inside = [[_over(p, at, on.r, m)[0] if on.steep > 0 else None for p in places] for on, at in zip(ons, there)]
        # What it touches, and by what it is held: by one thing, and it touches one more at the most.
        rows, lying, far = [], [], PUSH * size
        off_of = lambda i: m.floor(m.maximum(held[i][0], 0.0) / bits)  # noqa: E731
        off_it = lambda i, j: m.eq(m.floor(off_of(i) / 2 ** j) - 2 * m.floor(off_of(i) / 2 ** (j + 1)), 1.0)  # noqa: E731
        for i in range(n):
            code, px, py, along = held[i]
            off = off_of(i)
            was_on, a, b = m.maximum(code, 0.0) - bits * off, places[i], places[i + 1]
            now_off, near, clear, out, shown, tried, (gx, gy) = 0.0, [], {}, {}, {}, [], (b[0] - a[0], b[1] - a[1])
            for j, on in enumerate(ons):
                deep, nx, ny, s = _deep(a, b, there[j], on.r, on.thick[i], m)
                was_off = off_it(i, j) if on.steep > 0 else True
                near.append((deep, nx, ny, s, was_off))
                is_clear = m.where(was_off, 0.0, deep) <= 0
                clear[on.of] = (is_clear if on.seen is True else m.where(on.seen, is_clear, True)) & clear.get(on.of, True)
                shown[on.of] = on.seen | shown.get(on.of, False)
                if on.steep > 0:
                    beyond = inside[j][i + 1] + on.thick[i] <= 0
                    out[on.of] = (beyond if on.seen is True else m.where(on.seen, beyond, True)) & out.get(on.of, True)
            for j, (on, (deep, nx, ny, s, was_off)) in enumerate(zip(ons, near)):
                up, held_by_it = ny >= on.steep, m.eq(was_on, j + 1.0)
                meets = clear[on.of]
                if on.steep > 0:
                    meets = meets & at_large[i]
                    if on.limb:
                        meets = meets & ((gy * nx - gx * ny) ** 2 >= ENDS * (gx * gx + gy * gy))
                    if i < n - 1:  # what ends before it goes on before it: else the rest would stand on its edge as a loop
                        clear_of_it = off_it(i + 1, j)
                        meets = meets & clear_of_it
                        if on.limb:
                            held_by_it = held_by_it & (clear_of_it | (gy ** 2 < HANGS * (gx * gx + gy * gy)) | (gy > 0))
                free_of_it = held_by_it | meets
                is_off = (deep <= 0) | was_off & up & free_of_it
                touches = is_off & up & free_of_it & (deep > -REACH * size)
                if on.seen is not True:  # what isn't there holds nothing; what lies on one drawing of several is off the others of it too, and else goes by where it is when one comes
                    is_off, touches = m.where(on.seen, is_off, (deep <= 0) | up & clear[on.of] & shown[on.of]), touches & on.seen
                now_off = now_off + m.where(is_off, 1.0, 0.0) * 2.0 ** j
                # What held it goes on holding it while it touches; else what it is deepest in.
                here, much = (deep, nx, ny, s, 0.0), deep
                if on.steep > 0:  # what goes up before a limb and out over its upper edge hangs over that
                    da, db = (v + on.thick[i] for v in inside[j][i:i + 2])
                    leaves = m.clip(da / m.where(da - db > 1e-9, da - db, 1.0), 0.0, 1.0)
                    edge = _over(tuple(p + leaves * (q - p) for p, q in zip(a, b)), there[j], on.r, m)
                    over = m.where(is_off, False, on.seen) & at_large[i] & (da > 0) & out[on.of] & (edge[2] >= on.steep)
                    here = tuple(m.where(over, v, o) for v, o in zip((edge[0] + on.thick[i], *edge[1:], leaves, 1.0), here))
                    touches, much = touches | over, m.where(over, leaves * size, deep)
                tried.append((m.where(touches, much, -1e9), m.where(touches & held_by_it & (here[0] > -.02 * size), 1e6, 0.0),
                              (j + 1.0, *here, *(_deep(b, b, there[j], on.r, on.thick[i], m)[:3] if i == n - 1 else ()))))
            first = second = (0.0, -1e9, 0.0, 1.0, .5, 0.0) + (-1e9, 0.0, 1.0) * (i == n - 1)
            most = its = more = -1e8
            for deep, much, one in tried:
                better, next_ = deep + much > most, deep > more
                second = tuple(m.where(better, f, m.where(next_, o, v)) for f, o, v in zip(first, one, second))
                more = m.where(better, its, m.where(next_, deep, more))
                first, most = tuple(m.where(better, o, f) for o, f in zip(one, first)), m.where(better, deep + much, most)
                its = m.where(better, deep, its)
            which, deep, nx, ny, s, *_ = first
            same = m.eq(which, was_on) & (which > 0)
            x, y, _, _, spun = _chosen(which, there, m)  # where it was held, in the scene now; a new hold begins where it is
            co, si, along = m.cos(spun), m.sin(spun), m.where(same, along, s)
            at = tuple(p + along * (q - p) for p, q in zip(a, b))
            hx, hy = m.where(same, x + co * px - si * py, at[0]), m.where(same, y + si * px + co * py, at[1])
            # What lies along it or hangs over its edge is held; what stands on its end slides, so that nothing stands as a tent.
            vx, vy = b[0] - a[0], b[1] - a[1]
            holds = rub * m.maximum(first[5], (vy * first[2] - vx * first[3]) ** 2 / (vx * vx + vy * vy))
            lying.append((which, now_off, along, hx, hy, x, y, co, si, holds))
            for _, deep, nx, ny, s, *_ in (first, second) if len(ons) > 1 else (first,):
                rows.append((i, s, nx, ny, m.minimum(deep, far), True))
            rows.append((i, along, -first[3], first[2], (hx - at[0]) * -first[3] + (hy - at[1]) * first[2], False))
        # The free end of it too, or what lies flat would rock: a joint is an end of two bones, of which each is held where it is deepest.
        deep, nx, ny = first[6:]
        rows.append((n - 1, 1.0, nx, ny, m.minimum(deep, far), True))
        # What a push at each place of it does: so much for one to the right and one up at each joint.
        rights, ups = [[0.0] * n], [[0.0] * n]
        for i in range(n):
            rights.append([v + turns[i][0] * o for v, o in zip(rights[-1], answers[i])]), ups.append([v + turns[i][1] * o for v, o in zip(ups[-1], answers[i])])
        asks, gives, wants = [], [], []
        for i, s, nx, ny, by, puts_out in rows:
            own = nx * turns[i][0] + ny * turns[i][1]
            if puts_out:
                own = m.where(own < 0, -1.0, 1.0) * m.maximum(abs(own), LEANS * sizes[i] * m.sqrt(abs(det)))
            own = s * own
            ask = [nx * turns[j][0] + ny * turns[j][1] for j in range(i)] + [own]
            give = [nx * r + ny * u + own * o for r, u, o in zip(rights[i], ups[i], answers[i])]
            asks += ask
            gives += give
            wants += [by, 1 / (_sum(a * g for a, g in zip(ask, give)) + SOFT)]
        each = (len(rows) - 1) // n  # and the free end's by itself
        limits = []
        for i in range(n - 1):
            fold_, was = (v[1] - v[0] - between(hangs.lies[i + 1]) for v in (turned[i:i + 2], [s[0] for s in swung[i:i + 2]]))
            limits.append((fold_, m.maximum(abs(was) - UNFOLDS * h, folds[i]), 1 / (answers[i][i] + answers[i + 1][i + 1] - 2 * answers[i][i + 1])))

        def once(_, *q):
            by, press, more = list(q[:n]), list(q[n:n + len(rows)]), q[n + len(rows):]
            take = lambda many: (more[:many], more[many:])  # noqa: E731
            asks_, more = take(len(asks))
            gives_, more = take(len(gives))
            wants_, more = take(len(wants))
            bends, more = take(3 * len(limits))
            answer, holds = take(n * n)
            for i in range(n - 1):
                turn, most, stiff = bends[3 * i:3 * i + 3]
                turn = turn + by[i + 1] - by[i]
                off = (m.clip(turn, -most, most) - turn) * stiff
                by = [b + off * (answer[n * (i + 1) + j] - answer[n * i + j]) for j, b in enumerate(by)]
            at = 0
            for r in range(len(rows)):
                i = min(r // each, n - 1)
                ask, give, at = asks_[at:at + i + 1], gives_[n * r:n * r + n], at + i + 1
                want, stiff = wants_[2 * r:2 * r + 2]
                to = press[r] + (want - _sum(a * b for a, b in zip(ask, by))) * stiff
                to = m.maximum(to, 0.0) if r % each < each - 1 or r == each * n else m.clip(to, -holds[i] * press[r - each + 1], holds[i] * press[r - each + 1])
                by = [b + (to - press[r]) * g for b, g in zip(by, give)]
                press[r] = to
            return (*by, *press, *q[n + len(rows):])

        got = m.loop(OFTEN, (*(0.0,) * (n + len(rows)), *asks, *gives, *wants, *(v for f in limits for v in f), *(v for row in answers for v in row), *(at[-1] for at in lying)), once)
        out, kept, on_something, (x, y) = [], [], 0.0, root
        for i in range(n):
            it, by, (which, now_off, along, hx, hy, ox, oy, co, si, holds) = free[i], got[i], lying[i]
            press, drag = got[n + each * i], got[n + each * i + each - 1]
            (vx, vy), _ = way(i, it.turn + by)
            out += [it.turn + by, m.clip(it.speed + by / h, -FASTEST, FASTEST), it.to, *it.was, *it.went]
            slid = abs(drag) >= holds * press * (1 - 1e-9)
            hx, hy, x, y = m.where(slid, x + along * vx, hx), m.where(slid, y + along * vy, hy), x + vx, y + vy
            kept += [m.where(press > 0, which, 0.0) + bits * now_off, co * (hx - ox) + si * (hy - oy), co * (hy - oy) - si * (hx - ox), along]
            falls_ = (thrown > 0) | (abs(swung[i][0] - swung[i][2]) > THROWN)
            on_something = m.where((press > 0) | falls_ if i or n == 1 else falls_, 1.0, on_something)  # its first bone always lies on what it hangs from
        return (*out, *kept, m.where(on_something > 0, st[-1] + soon * (1 - st[-1]), st[-1] * (1 - late)))

    state = list(state)
    if begin:  # which side of each thing it is on as the film begins isn't known when it is written
        joints = [tuple(v[0] for v in hangs.root)]
        for i, b in enumerate(drawn([state[SWUNG * i] for i in range(n)], lambda p: p[0])):
            co, si = m.cos(state[SWUNG * i]), m.sin(state[SWUNG * i])
            joints.append(tuple(p + v for p, v in zip(joints[-1], outwards(co * b[0] - si * b[1], si * b[0] + co * b[1]))))
        for i, code in enumerate(begins(joints, [(on.was, on.r, on.thick, on.steep) for on in ons], size, m)):
            state[SWUNG * n + LIES * i] = m.where(state[SWUNG * n + LIES * i] < 0, code, state[SWUNG * n + LIES * i])
    after = m.loop(many, tuple(state), small)
    # What stirs no more stands: a still frame is then one frame, kept, and where it is held stays, so that nothing creeps by being let stand. How fast it goes, what
    # its root does and what it has been off go on.
    still, out = (after[-1] > .5) | rope, list(after)
    for i in range(n):
        still = still & (abs(after[SWUNG * i] - state[SWUNG * i]) < RESTS)
    for i in range(n):
        out[SWUNG * i], k = m.where(still, state[SWUNG * i], after[SWUNG * i]), SWUNG * n + LIES * i
        for j in range(1, LIES):
            out[k + j] = m.where(still & m.eq(after[k], state[k]), state[k + j], after[k + j])
    # Of a flat figure each bone keeps its turn, holds on to nothing, and its root is where it is now: it sets off from there.
    x, y = (v[1] for v in hangs.root)
    for i, b in enumerate(drawn([state[SWUNG * i] for i in range(n)], lambda p: p[1])):
        k, code = SWUNG * i, state[SWUNG * n + LIES * i]
        turn, _, to, *_ = state[k:k + SWUNG]
        for j, v in enumerate((turn, 0.0, to, x, y, 0.0, 0.0)):
            out[k + j] = m.where(flat, v, out[k + j])
        for j, v in enumerate((bits * m.floor(code / bits), 0.0, 0.0, 0.0)):
            out[SWUNG * n + LIES * i + j] = m.where(flat, v, out[SWUNG * n + LIES * i + j])
        co, si = m.cos(turn), m.sin(turn)
        p, q = co * b[0] - si * b[1], si * b[0] + co * b[1]
        x, y = x + linear[0] * p + linear[2] * q, y + linear[1] * p + linear[3] * q
    out[-1] = m.where(flat, state[-1], out[-1])
    return tuple(out)


# -- in a film ------------------------------------------------------------------------------------------------------------
class Lands(NamedTuple):
    """How a chain lands, by the author: `rub`, `limp` (`step`), None as its spring's weight has it, and how thick it lies on a limb, None as it is drawn."""

    rub: float
    limp: float | None
    thick: float | None


#: How much of the width of what is drawn on it lies over the edge of a limb: a scarf over a head is seen from its broad side, and half of it lies before the head.
OVER = .5
#: What was drawn in a limb no deeper than so many times how thick it lies on it, lies on it as it was drawn; what was drawn deeper in it hangs before it.
DRAWN = 2.0


class Hung(NamedTuple):
    """A loose chain of a figure as its expressions have it: each bone at rest, what it hangs from (`skeleton.Placed`), how far the pose has it, its three trackers (`loose.bone`), the spring
    it swings on and the how-manieth it is there, and how long and where the pose has it (`Hangs.shapes`, now). `posed`: how far the pose turns the joint that it hangs from. `thick`: how
    thick what is drawn on it is at each bone, asked when the film is written: more may have been laid on it."""

    name: str
    bones: list
    root: tuple
    carrier: object
    posed: object
    lies: list
    nodes: list
    springs: list
    shapes: list
    thick: Callable[[], list]

    @property
    def how(self) -> Spring:
        """The spring of all of it: the one that most of its bones are on."""
        of = [s for _, s in self.springs]
        return max(of, key=of.count)


def curls(bones: Sequence[tuple], thick: Sequence) -> list[float]:
    """How far each bone of a chain may be folded back on the one before it, so that what is drawn on it, so thick to either side, bends round no smaller circle than `CURLS` has it."""
    sizes = [math.hypot(*b) for b in bones]
    return [min(FOLD, 2 * math.atan((a + b) / (4 * CURLS * t))) if t > 0 else FOLD for a, b, t in zip(sizes, sizes[1:], thick)]


def writes(chain: Hung, stage: Stage, linear: tuple, ons: Callable[[float], list], floor: Callable[[], object], lands: Lands) -> Callable[[float], list]:
    """The steps of a chain that lands, for a `Stepped`; `ons`, `floor`: the capsules it may lie on and how high the ground is, None for none, when the film is written."""
    n = len(chain.bones)

    def all_of(dt: float) -> list:
        with firsts():
            return _all_of(dt)

    def _all_of(dt: float) -> list:
        steps: list = []
        pair = lambda t: (t.read("value", 0), t.read("value", 1))  # noqa: E731
        size, how = X.sqrt(abs(linear[0] * linear[3] - linear[1] * linear[2]) + 1e-18), chain.how
        limp = min(1.0, 4 * how.weight) if lands.limp is None else lands.limp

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

        root, drawn = stage.out(*chain.root), chain.thick()
        before = was([*root, chain.carrier, chain.posed, *chain.lies])
        shapes = [None if s is None else list(zip(was(s), s)) for s in chain.shapes]
        hangs = Hangs(tuple(zip(before[:2], root)), (before[2], chain.carrier), list(zip(before[4:], chain.lies)), (before[3], chain.posed), shapes)
        its = [v if lands.thick is None else lands.thick for v in drawn]
        lying = [(c, [OVER * v * size for v in its]) for c in ons(OVER * min(its) * at_first(size, 1.0))]
        if (y := floor()) is not None:
            deep = 40.0 * sum(math.hypot(*b) for b in chain.bones)
            lying.append((Lies((-1e3 * deep, y - deep), (1e3 * deep, y - deep), 0.0, deep, deep, True, GROUND), [v * size for v in its]))
        if not lying:
            raise ValueError(f"lands: there is nothing that {chain.name!r} could lie on: say on=[...], or how high the floor is, ground=0")
        joints = _drawn(chain, stage, linear)
        on = [On((*was([*c.a, *c.b]), was([c.turn])[0]), (*c.a, *c.b, c.turn), (c.ra, c.rb), _as_drawn(joints, c, thick), -1.0 if c.of == GROUND else STEEP, c.seen, c.of, c.limb) for c, thick in lying]
        state, back = [], []
        for i, (at, went, swung) in enumerate(chain.nodes):
            last = Tracker()
            last.value = swung.base("value")[0], 0.0
            k = SWUNG * i
            steps += [(swung, (k, k + 1)), (last, (k + 2, None)), (at, (k + 3, k + 4)), (went, (k + 5, k + 6))]
            state += [*pair(swung), last.read("value", 0), *pair(at), *pair(went)]
        known = _begins(joints, on, size)
        for i in range(n):
            k = SWUNG * n + LIES * i
            for a, first in ((0, -1.0 if known is None else known[i]), (2, 0.0)):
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
                after.append(step(chain.bones, how, hangs, linear, stage.tilt, on, (*state, *back, node.read("value", 0)), dt, s.elapsed, rub=lands.rub, limp=limp,
                                  springs=chain.springs, folds=curls(chain.bones, drawn), begin=known is None))
            return tuple(0.0 if v is None else after[0][v] if isinstance(v, int) else v for v in of)

        return [(t, lambda s, of=of: now(s, of)) for t, of in steps]

    return all_of


def _drawn(chain: Hung, stage: Stage, linear: tuple) -> list | None:
    """Where the chain's joints are in the scene as the film begins; None where that isn't known when it is written."""
    x, y, a, b, c, d = (at_first(v) for v in (*stage.out(*chain.root), *linear))
    turns, out = [at_first(swung.base("value")[0]) for _, _, swung in chain.nodes], [(x, y)]
    before, shapes = at_first(chain.carrier), [(1.0, 0.0, 0.0, 0.0) if s is None else tuple(map(at_first, s)) for s in chain.shapes]
    if None in (x, y, a, b, c, d, before, *turns, *(v for s in shapes for v in s)):
        return None
    for (bx, by), t, (long, dx, dy, posed) in zip(chain.bones, turns, shapes):
        co, si, before = math.cos(before + posed - t), math.sin(before + posed - t), t
        bx, by = long * bx + co * dx - si * dy, long * by + si * dx + co * dy
        p, q = math.cos(t) * bx - math.sin(t) * by, math.sin(t) * bx + math.cos(t) * by
        x, y = x + a * p + c * q, y + b * p + d * q
        out.append((x, y))
    return out


def _begins(joints: list | None, on: Sequence[On], size) -> list | None:
    """What the chain is off as the film begins (`begins`), in numbers; None where that isn't known when it is written."""
    there = [([at_first(v) for v in o.now], [at_first(v) for v in o.r], [at_first(v) for v in o.thick], o.steep) for o in on]
    if joints is None or (size := at_first(size)) is None or any(None in (*at, *r, *thick) for at, r, thick, _ in there):
        return None
    return [float(v) for v in begins(joints, there, size, np)]


def _as_drawn(joints: list | None, c: Lies, thick: Sequence) -> list:
    """How far from a capsule each bone lies: as it was drawn where that was a little nearer, or it would start up as the film begins."""
    *on, ra, rb = (at_first(v) for v in (*c.a, *c.b, c.ra, c.rb))
    wide = [at_first(v) for v in thick]
    if joints is None or None in (*on, ra, rb, *wide):
        return list(thick)
    out = []
    for a, b, t, own in zip(joints, joints[1:], wide, thick):
        deep, _, up, _ = _deep(a, b, on, (ra, rb), t, np)
        out.append(own - deep * (1 + 1e-9) - 1e-9 if 0 < deep < DRAWN * t and up >= STEEP else own)
    return out
