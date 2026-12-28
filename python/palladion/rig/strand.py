"""What hangs over a ridge: a scarf thrown up over a face, a towel on a rail, a strap on an arm, a plait before a shoulder.

A strip of cloth doesn't bend in the plane in which it is wide. Seen from its broad side it comes up behind a ridge, turns over it towards us and hangs down on the other side, on top
of itself; bent round in the picture instead it is a hoop of one width, which no cloth does. So here **a strand lives in space**: its joints have a depth besides their place in the
picture, it swings and falls in that, and the picture shows it from the front. What of it goes up shows its back, what goes down its face, and between them is its **crest**, the place
where it is highest. It is drawn in two layers, one on either side of the crest, and each has the other's cloth laid together on the line of the fold (`shown`). A strand that just hangs
is one whose crest is where it is held: the same drawing in one layer. So a throw is nothing but a crest that goes from there up to the ridge and takes more of the strand along to
the far side the higher it comes, and nothing jumps on the way.

**Its steps** (`step`) are those of a rope: small ones, `RATE` a second, in which each joint falls, the air holds it back, and what lies between two joints keeps its length. On the ridge
the rope runs over a pulley with friction: it stays where it lies as long as the one side pulls no more than so many times as hard as the other (`rub`), and slides along the ridge where
that is tipped more steeply than friction holds. A hand that holds a joint pulls, and what it pulls comes over the ridge as long as there is more of it; then it comes off."""

from __future__ import annotations

import math
from typing import NamedTuple, Sequence

import numpy as np

from palladion import expr as X

#: How many steps a second is cut into, and how often in one each length is put right.
RATE, OFTEN = 240, 2
#: Cloth that is pushed together takes so much of its length before it holds against that, how far it folds back on itself within one side, of two bones' length,
#: and how much of that where it lies in a heap on the ground.
CRUMPLES, FOLDS, HEAPS = .75, .8, .3
#: How much of a bend in the plane in which it is wide is taken out each time.
STIFF = .8
#: How far towards us a throw goes, and how high it goes over the straight way at the most, of the strand's length.
TOWARDS, HIGH = .25, .4
#: How much longer than the straight way to the ridge the side is that is held, and how near to its end a strand may lie.
SLACK, LEAST = 1.03, .06
#: In how many seconds after it has come down it goes by its springs again.
BACK = .5
#: How much a strand as wide as it is long is kept from swinging in its own plane (one over seconds), and how much of the depth of a floor is seen, as in a room that is drawn from the height of the eyes.
ASKEW, FLOOR = 10.0, .45
#: From how much of its length on a strand between a ridge and a hand is taut.
TAUT = .95
#: How much the ground holds what lies on it: friction.
GRIPS = .5
#: What moves less than this in a step, of its length, once it lies there, stands.
RESTS = 2e-6

#: How soon a strand turns with the ridge that it is thrown at, how soon it hangs straight again when nothing but a hand or its own joint holds it, and how soon it
#: lies flat on the ground, in seconds.
TURNS, STRAIGHT, SLUMPS = .08, .15, .2
#: How many numbers its state has for each joint, where that is and how fast it goes, and besides: its crest, the same; how much of it lies before that, and how fast that changes; where along the
#: ridge it lies, and how fast that changes; on which ridge, counted from 1, 0 for none yet and -1 for the air; how much it goes by all this and not by its springs; how long it has been let go of; how much
#: lay before the crest when it was thrown; and which way it is wide, as an angle.
JOINT, REST = 6, 16
S, ON, AWAKE, LEAN = 6, 10, 11, 14
#: And then for each joint how far a hand has gathered it, 0 to 1, and how far from the hand it still is.
GRASP = 3
#: How soon a hand has gathered what it takes, how soon that is spread again once it is let go of, and how soon a joint is in the hand that takes it from some way off, in seconds.
GATHERS, SPREADS, COMES = .05, .12, .07
#: What is less far from a hand than this share of its length is in it.
NEAR = .002


class Rope(NamedTuple):
    """A strand: its bones' lengths and how wide it is, in the scene; how fast it falls, how fast the air slows it (one over seconds) and how much more for how fast it goes (one over units); friction;
    whether its first joint is held by the figure; and how high the ground is, None for none."""

    long: Sequence
    wide: object
    falls: object
    air: object
    gust: object
    rub: float
    held: bool
    ground: object = None


class Ridge(NamedTuple):
    """What it may hang over, each at the frame before and now: its two ends, x, y, x, y in the scene; how much of the pose says it lies there; `out`: how far that stands out towards us, `thick`: how
    thick the fold is over it; `at`: which share of the strand lies on the side of its first joint, None for as much as it takes to get there."""

    ends: tuple
    says: tuple
    out: object
    thick: object
    at: float | None = None


def even(w, m):
    """How far on in its time a control is that a pose has gone so far with, smoothly (`3u² − 2u³`)."""
    return .5 - m.sin(m.arcsin(m.clip(1 - 2 * w, -1.0, 1.0)) / 3)


def _no(c):
    return not c if isinstance(c, (bool, np.bool_)) else ~c


def _far(d, m):
    return m.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2] + 1e-18)


def _less(p, q):
    return tuple(a - b for a, b in zip(p, q))


def _on(p, d, k):
    return tuple(a + k * b for a, b in zip(p, d))


def _pick(c, a, b, m):
    return tuple(m.where(c, x, y) for x, y in zip(a, b))


def _mix(a, b, u):
    return tuple(p + u * (q - p) for p, q in zip(a, b))


def lies(rope: Rope, root: tuple, loose: Sequence, ridges: Sequence, m=X) -> tuple:
    """How a strand lies as the film begins, or put somewhere at once: on the ridge that the pose has it on, straight down from there; on none, as it hangs `loose` (joints, x and y)."""
    whole, starts = sum(rope.long), _starts(rope.long)
    out = [v for p in loose for v in (p[0], p[1], 0.0, 0.0, 0.0, 0.0)]
    c, s, on, lean = (root[0], root[1], 0.0), 0.0, 0.0, 0.0
    for k, r in enumerate(ridges):
        there = r.says[1] >= 1 - 1e-6
        top, up = _top(r.ends[1], .5, r, m)
        much = _enough(rope, r, root, top, m)
        place = []
        for S, p in zip(starts, loose):
            before = S <= much
            far = m.maximum(much, 1e-9)
            up_to = _mix((*root, 0.0), top, S / far) if rope.held else (top[0], top[1] - (much - S), top[2] - 2 * r.thick)
            place += [*_pick(before, up_to, (top[0], top[1] - (S - much), top[2] + r.thick), m), 0.0, 0.0, 0.0]
        out = [m.where(there, a, b) for a, b in zip(place, out)]
        c, s, on = _pick(there, top, c, m), m.where(there, much, s), m.where(there, k + 1.0, on)
        lean = m.where(there, _lean(r.ends[1], m), lean)
    return (*out, *c, 0.0, 0.0, 0.0, s, 0.0, .5, 0.0, on, m.where(on > 0, 1.0, 0.0), 0.0, 0.0, lean, 0.0, *(0.0,) * (GRASP * len(starts)))


def _lean(ends, m):
    dx, dy = ends[2] - ends[0], ends[3] - ends[1]
    return m.arctan2(m.where(dx < 0, -dy, dy), abs(dx) + 1e-12)


def _low(rope, lean, m):
    """How low the middle of a strand goes over the ground: one that is wide upwards stands on its side."""
    return rope.ground + .5 * rope.wide * abs(m.sin(lean))


def _starts(long):
    out = [0.0]
    for v in long:
        out.append(out[-1] + v)
    return out


def _top(ends, q, r, m):
    """Where on a ridge a strand lies, at a share of the way along it, and the way up from it."""
    dx, dy = ends[2] - ends[0], ends[3] - ends[1]
    size = m.sqrt(dx * dx + dy * dy + 1e-18)
    flip = m.where(dx < 0, -1.0, 1.0) / size
    ux, uy = -dy * flip, dx * flip
    return (ends[0] + q * dx + ux * r.thick, ends[1] + q * dy + uy * r.thick, r.out), (ux, uy)


def _enough(rope, r, root, top, m):
    """How much of the strand is on the side of its first joint where it comes to lie on a ridge."""
    whole = sum(rope.long)
    if not rope.held:
        return (.5 if r.at is None else r.at) * whole
    d = m.sqrt((top[0] - root[0]) ** 2 + (top[1] - root[1]) ** 2 + top[2] ** 2) * SLACK
    return m.minimum(d if r.at is None else m.maximum(d, r.at * whole), (1 - LEAST) * whole)


def step(state: Sequence, rope: Rope, root: tuple, loose: tuple, ridges: Sequence[Ridge], hands: Sequence, dt: float, m=X) -> tuple:
    """What a frame of `dt` seconds does to a strand. `root`: where its first joint is held, x and y, before and now; `loose`: where its joints would hang by its springs, before and now;
    `hands`: those that may hold a joint of it, each `(which joint, its place before, its place now, whether it held it before, and does now)`."""
    n, whole, starts = len(rope.long), sum(rope.long), _starts(rope.long)
    many = max(1, round(RATE * dt))
    h = dt / many
    pos = [tuple(state[JOINT * j:JOINT * j + 3]) for j in range(n + 1)]
    vel = [tuple(state[JOINT * j + 3:JOINT * j + 6]) for j in range(n + 1)]
    k = JOINT * (n + 1)
    c, vc, (s, vs, q, vq, on, awake, since, fs, lean) = tuple(state[k:k + 3]), tuple(state[k + 3:k + 6]), state[k + 6:k + 15]
    hands, grips, grasped = _taken(hands, pos, state[k + REST:], NEAR * whole, dt, m)
    # What a pose has begun or ended since the frame before.
    to, flies, put, comes, stays, ends = 0.0, False, False, False, False, ((0.0,) * 4, (1.0, 0.0, 1.0, 0.0))
    out_by = thick = goal = was_u = now_u = 0.0
    for i, r in enumerate(ridges):
        was, now = r.says
        up = now > was + 1e-6  # and no last bit of a number that stands
        at_once, there = up & (was <= 1e-6) & (now >= 1 - 1e-6), up & (now >= 1 - 1e-6)
        mine = up | (now >= 1 - 1e-6) & m.eq(on, i + 1.0) | (now >= 1 - 1e-6) & m.eq(to, 0.0)
        to = m.where(mine, i + 1.0, to)
        ends = tuple(_pick(mine, a, b, m) for a, b in zip(r.ends, ends))
        out_by, thick = m.where(mine, r.out, out_by), m.where(mine, r.thick, thick)
        top, _ = _top(r.ends[1], .5, r, m)
        goal = m.where(mine, _enough(rope, r, root[1], top, m), goal)
        was_u, now_u = m.where(mine, even(was, m), was_u), m.where(mine, even(now, m), now_u)
        flies = m.where(mine, up & _no(at_once), flies)
        put, comes = m.where(mine, at_once, put), m.where(mine, there, comes)
        stays = m.where(mine, m.eq(on, i + 1.0) & (now >= 1 - 1e-6), stays)
    begins = flies & (was_u <= 1e-3)
    asleep = awake <= 0
    # It sets off from where its springs have it.
    fresh = begins & asleep
    speed = [tuple((b - a) / dt for a, b in zip(p, p_)) for p, p_ in zip(*loose)]
    pos = [_pick(fresh, (*p, 0.0), o, m) for p, o in zip(loose[0], pos)]
    vel = [_pick(fresh, (*v, 0.0), o, m) for v, o in zip(speed, vel)]
    base = (*root[0], 0.0) if rope.held else (0.0, 0.0, 0.0)
    c, s, q = _pick(fresh, (*loose[0][0], 0.0), c, m), m.where(fresh, 0.0, s), m.where(begins, .5, q)
    f, fs = _pick(begins, _less(c, base), vc, m), m.where(begins, s, fs)  # while it flies, `vc` keeps where from
    vs, vq = m.where(flies, 0.0, vs), m.where(flies, 0.0, vq)
    on = m.where(flies, -1.0, m.where(stays, on, m.where(on > 0, -1.0, on)))
    let_go = m.where(flies, 0.0, since)
    lasts = dt / m.maximum(now_u - was_u, 1e-3)
    arc = m.minimum(rope.falls * lasts * lasts / 8, HIGH * whole)
    ridge = Ridge(ends, None, out_by, thick)
    slip = math.exp(min(rope.rub * math.pi, 30.0))
    slow = m.exp(-rope.air * h)
    ground = None if rope.ground is None else _low(rope, lean, m)

    def small(k, *st):
        pos = [tuple(st[JOINT * j:JOINT * j + 3]) for j in range(n + 1)]
        vel = [tuple(st[JOINT * j + 3:JOINT * j + 6]) for j in range(n + 1)]
        e = JOINT * (n + 1)
        c, vc, (s, vs, q, vq, on, since) = tuple(st[e:e + 3]), tuple(st[e + 3:e + 6]), st[e + 6:e + 12]
        u = (k + 1.0) / many
        base = _mix(root[0], root[1], u)
        there = _mix(ends[0], ends[1], u)
        lying = on > 0
        # On the ridge: along it where that is steep, and over it where one side is much the heavier.
        dx, dy = there[2] - there[0], there[3] - there[1]
        long = m.sqrt(dx * dx + dy * dy + 1e-18)
        ex, ey = dx / long, dy / long
        steep = abs(dy) - rope.rub * abs(dx)
        vq_ = m.where(steep > 0, vq - m.sign(dy) * rope.falls * steep / long * h / long, 0.0)
        q_ = m.where(lying, q + vq_ * h, q)
        for (j, a, b, _), grip in zip(hands, grips):  # a hand that pulls it aside draws it along, as far as friction lets it
            top, _ = _top(there, q_, ridge, m)
            to_x, to_y, _ = _less((*_mix(a, b, u), top[2]), top)
            along, down = to_x * ex + to_y * ey, abs(to_y * ex - to_x * ey)
            taut = m.sqrt(along * along + down * down + 1e-18) > TAUT * abs(starts[j] - s)
            q_ = m.where(lying & grip & taut, q_ + m.sign(along) * m.maximum(abs(along) - rope.rub * down, 0.0) / long, q_)
        top, _ = _top(there, q_, ridge, m)
        way = _far(_less(top, (*base, 0.0)), m) if rope.held else 0.0
        near, far = s, whole - s
        pull = m.maximum(far - near * slip, 0.0) - m.maximum(near - far * slip, 0.0) if not rope.held else -m.maximum(near - far * slip, 0.0)
        vs_ = m.where(abs(pull) > 0, vs - rope.falls * pull / whole * h, 0.0)
        least, most = way if rope.held else 0.0, whole
        pulled = False
        for (j, a, b, _), grip in zip(hands, grips):
            hand = (*_mix(a, b, u), top[2])
            d = _far(_less(hand, top), m)
            before = starts[j] <= s
            least = m.where(grip & before, m.maximum(least, starts[j] + d), least)
            most = m.where(grip & _no(before), m.minimum(most, starts[j] - d), most)
            pulled = pulled | grip
        slid = m.minimum(m.maximum(s + vs_ * h, least), m.maximum(most, 0.0))
        off = lying & ((least > most + 1e-9) | (q_ < 0) | (q_ > 1) | (False if rope.held else (slid < LEAST * whole) | (slid > (1 - LEAST) * whole)))
        if ground is not None and not rope.held:  # one that slides down a ridge comes off it on the ground
            off = off | lying & (steep > 0) & (top[1] < ground)
        # In the air it is where the throw has it, or falls.
        uu = was_u + (now_u - was_u) * u
        from_ = _on(vc, (*base, 0.0), 1.0) if rope.held else vc
        mid, _ = _top(there, .5, ridge, m)
        over = 4 * uu * (1 - uu)
        flown = _mix(from_, mid, uu)
        flown = flown[0], flown[1] + arc * over, flown[2] + TOWARDS * whole * over
        taken = fs + (goal - fs) * uu
        if rope.held:
            taken = m.minimum(m.maximum(taken, SLACK * _far(_less(flown, (*base, 0.0)), m)), whole)
        fallen = _on((*(v * slow for v in vc[:1]), (vc[1] - rope.falls * h) * slow, vc[2] * slow), (0.0, 0.0, 0.0), 0.0)
        free = _on(c, fallen, h)
        firm = m.where(flies, True, lying)
        c_ = _pick(flies, flown, _pick(lying, top, free, m), m)
        s_ = m.where(flies, taken, m.where(lying, slid, s))
        # Each joint falls, and is brought to where what is between it and the next one lets it be.
        new, going, askew = [], tuple((a - b) / h for a, b in zip(c_, c)), 1 - m.exp(-ASKEW * rope.wide / whole * h)
        for p, v in zip(pos, vel):
            slows = slow * m.exp(-rope.gust * _far(v, m) * h)
            v = v[0] * slows, (v[1] - rope.falls * h) * slows, v[2] * slows
            along = askew * ((going[0] - v[0]) * ex + (going[1] - v[1]) * ey)  # what is wide swings little to the side, in its own plane
            new.append(_on(_on(p, v, h), (ex, ey, 0.0), along * h))
        # What a ridge has taken lower than the ground lets it be, on its side, goes no lower from there, and isn't thrown up.
        floors = None
        if ground is not None:
            floors = [m.where(lying, rope.ground, m.clip(p[1], rope.ground, ground)) for p in pos]
            # What comes down on it goes on towards us, and so lies there and doesn't stand.
            new = [(x, y, z + m.where(p[1] > low + 1e-6, m.maximum(low - y, 0.0), 0.0)) for (x, y, z), p, low in zip(new, pos, floors)]
        front = m.where(firm, c_[2] + thick, -1e9)
        inside = [S <= s_ for S in starts]

        def pins(new):
            new = list(new)
            if rope.held:
                new[0] = (*base, 0.0)
            for (j, a, b, _), grip in zip(hands, grips):
                new[j] = _pick(grip, (*_mix(a, b, u), new[j][2]), new[j], m)
            return new

        def once(_, *w):
            new, c = pins([tuple(w[3 * j:3 * j + 3]) for j in range(n + 1)]), tuple(w[3 * n + 3:3 * n + 6])
            for i in range(n):
                a, b, l = new[i], new[i + 1], rope.long[i]
                spans = inside[i] & _no(inside[i + 1])
                d = _less(b, a)
                size = _far(d, m)
                by = .5 * (size - m.clip(size, CRUMPLES * l, l)) / size
                a1, b1 = _on(a, d, by), _on(b, d, -by)
                da, db = _less(c, a), _less(b, c)
                la, lb, ra, rb = _far(da, m), _far(db, m), s_ - starts[i], starts[i + 1] - s_
                ka, kb = ((v - m.clip(v, CRUMPLES * r, r)) / v for v, r in ((la, ra), (lb, rb)))
                share = m.where(firm, 1.0, .5)
                a2, b2 = _on(a, da, ka * share), _on(b, db, -kb * share)
                c = _pick(spans & _no(firm), _on(_on(c, da, -.5 * ka), db, .5 * kb), c, m)
                new[i], new[i + 1] = _pick(spans, a2, a1, m), _pick(spans, b2, b1, m)
            for i in range(n - 1):  # it isn't folded back on itself within one side, but over a hand as over a ridge
                firm_ = (1 - grasped[GRASP * (i + 1)]) ** 3  # which opens slowly when that lets go
                a, b, l = new[i], new[i + 2], FOLDS * (rope.long[i] + rope.long[i + 1]) * firm_
                if floors is not None:
                    l = l * m.where((a[1] <= floors[i] + 1e-6) | (b[1] <= floors[i + 2] + 1e-6), HEAPS, 1.0)
                one = m.eq(m.where(inside[i], 1.0, 0.0), m.where(inside[i + 2], 1.0, 0.0))
                d = _less(b, a)
                size = _far(d, m)
                by = m.where(one, .25 * m.minimum(size - l, 0.0) / size, 0.0)
                new[i], new[i + 2] = _on(a, d, by), _on(b, d, -by)
                x, y, _ = new[i + 1]  # nor bent in the plane in which it is wide
                aside = m.where(one, STIFF * firm_ * ((.5 * (new[i][0] + new[i + 2][0]) - x) * ex + (.5 * (new[i][1] + new[i + 2][1]) - y) * ey), 0.0)
                new[i + 1] = x + .5 * aside * ex, y + .5 * aside * ey, new[i + 1][2]
                new[i], new[i + 2] = _on(new[i], (ex, ey, 0.0), -.25 * aside), _on(new[i + 2], (ex, ey, 0.0), -.25 * aside)
            if floors is not None:
                new = [(x, m.maximum(y, low), z) for (x, y, z), low in zip(new, floors)]
                c = c[0], m.maximum(c[1], floors[0]), c[2]
            out = []
            for p, before in zip(new, inside):  # before the ridge what hangs from it, and behind it what comes up
                z = m.where(before, p[2] if rope.held else m.minimum(p[2], m.where(firm, c[2] - thick, 1e9)), m.maximum(p[2], front))
                out += [p[0], p[1], m.maximum(z, 0.0) if rope.held else z]
            return (*out, *c)

        got = m.loop(OFTEN, (*(v for p in new for v in p), *c_), once)
        new, c_ = pins([tuple(got[3 * j:3 * j + 3]) for j in range(n + 1)]), tuple(got[3 * n + 3:3 * n + 6])
        out = []
        for i, (p, was) in enumerate(zip(new, pos)):
            if floors is not None:  # what lies there slides no farther than friction lets it
                d = p[0] - was[0], 0.0, p[2] - was[2]
                size = _far(d, m)
                slides = m.where((p[1] <= floors[i] + 1e-6) & (was[1] <= floors[i] + 1e-6), m.maximum(1 - GRIPS * rope.falls * h * h / size, 0.0), 1.0)
                p = was[0] + slides * d[0], p[1], was[2] + slides * d[2]
            v = tuple(v / h for v in _less(p, was))
            if floors is not None:  # and stays where it lies
                v = tuple(m.where(p[1] <= floors[i] + 1e-6, 0.0, k) for k in v)
            out += [*p, *v]
        vc_ = _pick(flies, vc, tuple(v / h for v in _less(c_, c)), m)
        on_ = m.where(off, -1.0, on)
        return (*out, *c_, *vc_, s_, m.where(lying, (slid - s) / h, 0.0), q_, vq_, on_, m.where((on_ < 0) & _no(pulled), m.minimum(since + h, 1.0), 0.0))

    before = (*(v for p, o in zip(pos, vel) for v in (*p, *o)), *c, *_pick(flies, f, vc, m), s, vs, q, vq, on, let_go)
    after = list(m.loop(many, before, small))
    c, vc, (s, vs, q, vq, on, since) = tuple(after[k:k + 3]), tuple(after[k + 3:k + 6]), after[k + 6:k + 12]
    on = m.where(comes, to, on)
    still = on > 0  # what stirs no more stands: a still frame is then one frame, kept
    if ground is not None:
        still = still | m.eq(lean, 0.0) & (sum(m.where(after[JOINT * j + 1] <= rope.ground + 1e-3 * whole, 1.0, 0.0) for j in range(n + 1)) > 1.5)
    for a, b in zip([v for j in range(n + 1) for v in after[JOINT * j:JOINT * j + 3]], [v for p in pos for v in p]):
        still = still & (abs(a - b) < RESTS * whole)
    after = [m.where(still, b, a) for a, b in zip(after, before)]
    c, vc = _pick(still, before[k:k + 3], c, m), tuple(m.where(comes | (on > 0), 0.0, v) for v in vc)
    awake = m.where(flies | (on > 0), 1.0, m.where(since > .3, m.maximum(awake - dt / BACK, 0.0), awake) if rope.held else awake)
    pulled = False
    for grip in grips:
        pulled = pulled | grip
    straight, before_ = lean * math.exp(-dt / STRAIGHT), lean
    lean = m.where(on > 0, _lean(ends[1], m), m.where(flies, lean + (_lean(ends[1], m) - lean) * (1 - math.exp(-dt / TURNS)), straight if rope.held else m.where(pulled, straight, lean)))
    if ground is not None and not rope.held:  # what has come down on its side doesn't stay on that: it slumps, the whole of it turning
        down = m.where(on <= 0, 1.0, 0.0) * m.where(flies | pulled, 0.0, 1.0) * m.where(sum(m.where(after[JOINT * j + 1] <= ground + .02 * whole, 1.0, 0.0) for j in range(n + 1)) > 0, 1.0, 0.0) > 0
        lean = m.where(down, m.where(abs(before_) < 1e-3, 0.0, before_ * math.exp(-dt / SLUMPS)), lean)
        turn = m.where(down, lean - before_, 0.0)
        co, si = m.cos(turn), m.sin(turn)
        for j in range(n + 1):
            (x, y), i = _less(after[JOINT * j:JOINT * j + 2], c), JOINT * j
            after[i], after[i + 1] = c[0] + co * x - si * y, c[1] + si * x + co * y
    out = [*after[:k], *c, *vc, s, vs, q, vq, on, awake, since, fs, lean, 0.0]
    laid = lies(rope, root[1], loose[1], ridges, m)
    return (*(m.where(put, a, b) for a, b in zip(laid, out)), *grasped)


def _taken(hands: Sequence, pos: Sequence, was: Sequence, near, dt: float, m) -> tuple[list, list, list]:
    """The hands as they pull, whether each does, and what each joint keeps of that (`GRASP`). What a hand takes from some way off, as one does that doesn't quite reach it, comes into it and isn't there at once. `near`: from how near on it is."""
    new, grips, keeps = [], [], [0.0] * (GRASP * len(pos))
    for j, a, b, before, now in hands:
        grip, i = now > .5, GRASP * j
        much, off = was[i], _pick(before > .5, tuple(was[i + 1:i + 3]), _less(pos[j], a), m)
        left = tuple(m.where(abs(off[0]) + abs(off[1]) > near, v * math.exp(-dt / COMES), 0.0) for v in off)
        new.append((j, _on(a, off, 1.0), _on(b, left, 1.0), now))
        grips.append(grip)
        much = m.where(grip, 1 - (1 - much) * math.exp(-dt / GATHERS), much * math.exp(-dt / SPREADS))
        much = m.where(much > .999, 1.0, m.where(much < .001, 0.0, much))
        # Of several hands that may take the same joint the one that has it says so.
        keeps[i:i + 3] = [m.where(grip, x, y) for x, y in zip((much, *left), keeps[i:i + 3])] if any(k[0] == j for k in new[:-1]) else [much, *(m.where(grip, v, 0.0) for v in left)]
    return new, grips, keeps


# -- what is seen of it ---------------------------------------------------------------------------------------------------
#: From how many times as long as it is wide on a strand turns with its middle; a wide cloth is pushed askew instead, its threads across staying along the ridge.
NARROW = 4.0
#: How much narrower a strand is where it is folded over something that is no longer than it is wide, and how far its sides hang down there, of half its width.
PINCHED, DROOPS = .86, .3
#: Over how much of its width a strand is spread again on either side of a hand that has gathered it.
SPREAD = 1.2
#: From how steep on, of its length, the way from an end to the hand that has the rest shows that end as broad as it is.
LEVEL = .35
#: As how wide at least it is taken where a hand has gathered it, when it is asked how fast it can turn there.
LEAST_WIDE = .25
#: How much of the way down between two joints either of its sides may lose by the strip's turning.
SIDES = .85


def shown(state: Sequence, rope: Rope, loose: Sequence, ways: Sequence, point: object, m=X, face: float = 1.0, held: Sequence = ()) -> tuple[list, list, object]:
    """The two layers of a strand as they are seen, the one that comes up to its crest and the one that hangs from there, each a list of three vectors for each joint (`Ribbon`): where its
    middle is, which way it is wide, and how far its sides hang from that. `loose`, `ways`: where the joints would hang by their springs and which way it would be wide there;
    `point`: how much the ridge is a point more than a line, 0 to 1; `face`: -1 for a figure that is mirrored, whose cloth is wide the other way round; `held`: which joint each hand
    may hold, whether it does, and what share of the width it has in it then: it is drawn where that has it, and gathered there.
    And how much of the strand lies before its crest."""
    n, whole, starts = len(rope.long), sum(rope.long), _starts(rope.long)
    pos = [tuple(state[JOINT * j:JOINT * j + 3]) for j in range(n + 1)]
    if rope.ground is not None:  # a floor is seen a little from above: what lies on it towards us is lower in the picture
        low = _low(rope, state[JOINT * (n + 1) + LEAN], m)
        lies_ = [m.clip(1 - (p[1] - low) / (.1 * whole), 0.0, 1.0) for p in pos]
        pos = [(p[0], p[1] - FLOOR * k * m.maximum(p[2], 0.0), p[2]) for p, k in zip(pos, lies_)]
    k = JOINT * (n + 1)
    c, s, awake, e = tuple(state[k:k + 3]), state[k + S], state[k + AWAKE], (m.cos(state[k + LEAN]), m.sin(state[k + LEAN]), 0.0)
    high = lambda p: p[1] * e[0] - p[0] * e[1]  # noqa: E731
    top, best, which, much = c, high(c), -1.0, s
    for j, p in enumerate(pos):
        more = high(p) > best + 1e-6 * whole
        top, best, which, much = _pick(more, p, top, m), m.where(more, high(p), best), m.where(more, float(j), which), m.where(more, starts[j], much)
    has = [(j, small, state[k + REST + GRASP * j]) for j, small in {j: small for j, _, small in held}.items()]
    gathered = [1.0] * (n + 1)
    for h, small, holds in has:
        gathered = [v * (1 - holds * (1 - _spread(abs(starts[j] - starts[h]), small, rope, m)[0])) for j, v in enumerate(gathered)]
    level = 1.0  # an end that comes down past the hand that has the rest is seen edge-on there, as it turns from face to back
    for h, grip, _ in held:
        level = m.where(grip, m.clip((best - high(pos[h])) / (LEVEL * abs(starts[h] - much) + 1e-9), 0.0, 1.0), level)
    turned = m.clip((whole / rope.wide - 1) / (NARROW - 1), 0.0, 1.0)
    out = []
    for up in (True, False):
        mine = [m.where(which < 0, S <= s if up else S > s, float(j) <= which if up else float(j) >= which) for j, S in enumerate(starts)]
        at = [_pick(i, p, top, m) for i, p in zip(mine, pos)]
        # Each goes one way, up or down, and what of it turns back on the way points at us; all as seen from what a hand has, which stays there.
        there = at

        def one_way(h: int) -> list:
            one = [*there]  # noqa: B023
            for j, i in (*((j, j - 1) for j in range(h + 1, n + 1)), *((j, j + 1) for j in range(h - 1, -1, -1))):
                back = high(one[i]) - high(one[j])
                back = m.where(m.eq(which, float(j)), 0.0, m.maximum(back, 0.0) if up == (j > i) else m.minimum(back, 0.0))  # noqa: B023
                one[j] = _on(one[j], (-e[1], e[0], 0.0), back)
            return one

        at = one_way(0)
        for h, grip, _ in held:
            # What bows down between a hand and an end that is as high goes level to that; and as the end comes down, down to it.
            end = 0 if up else n
            falls_ = m.clip((high(there[h]) - high(there[end])) / (LEVEL * abs(starts[h] - starts[end]) + 1e-9), 0.0, 1.0)
            low_ = m.where(m.eq(which, float(h)), falls_, 1.0)
            at = [_pick(grip, _mix(a, b, low_), c_, m) for a, b, c_ in zip(one_way(end), one_way(h), at)]
        # Which way each joint is wide, along the fold and up from it: as the strip goes on there, and all that is laid together on the fold as that.
        own_ways, half, ends = [], .5 * rope.wide, m.eq(which, 0.0) | m.eq(which, float(n))  # an end is uppermost: there is no fold
        for j in range(n + 1):
            d = _less(at[min(j + 1, n)], at[max(j - 1, 0)])
            l = _far(d, m)
            d = tuple(v / m.maximum(l, .02 * whole) for v in d)
            along = turned * (e[0] * d[0] + e[1] * d[1])
            side = .4 if up else -.4  # what goes straight aside keeps its width
            nx, ny, nz = (a - along * b + turned * side * c for a, b, c in zip(e, d, (d[1], -d[0], 0.0)))
            size = m.sqrt(nx * nx + ny * ny + nz * nz)
            own_ways.append(((nx * e[0] + ny * e[1]) / size, (ny * e[0] - nx * e[1]) / size))
        # From the fold on neither of its sides goes back up, over the fold or over itself: it turns no faster than it goes down, and what goes aside there with a side ahead goes down so far.
        order, wides, drops = (range(n, -1, -1) if up else range(n + 1)), [None] * (n + 1), [0.0] * (n + 1)
        before, lower = None, 0.0
        for j in order:
            here, gives = m.eq(which, float(j)), 1.0
            for h, grip, _ in held:  # what a hand has isn't drawn anywhere else
                gives = m.where(grip, 0.0, gives) if (h <= j if up else h >= j) else gives
            across, rise = own_ways[j]
            if before is not None:
                last, j_, flat = before
                goes = m.where(mine[j] & _no(here), 1.0, 0.0)
                aside, falls = (_less(at[j], at[j_])[i] for i in (0, 1))
                aside, falls = aside * e[0] + falls * e[1], goes * m.maximum(aside * e[1] - falls * e[0], 0.0)
                deeper = gives * goes * m.maximum(-aside * last * m.minimum(gathered[j_], 1.0) / (SIDES * flat) - falls, 0.0)
                lower, falls = lower + deeper, falls + deeper
                room = SIDES * falls / (half * m.maximum(gathered[j], LEAST_WIDE))
                rise = m.where(goes > 0, last + m.clip(rise - last, -room, room), m.where(ends, level * rise, 0.0))
                bound = SIDES * falls * m.maximum(across, .3) / m.maximum(abs(aside), 1e-9)
                rise = m.where(goes > 0, m.where(aside > 0, m.maximum(rise, -bound), m.minimum(rise, bound)), rise)
            else:
                rise = m.where(here & ends, level * rise, 0.0)
            wides[j], before = (across, rise), (rise, j, m.maximum(across, .3))
            drops[j] = lower
        at = [_on(p, (e[1], -e[0], 0.0), v) for p, v in zip(at, drops)]
        fold_wide = 1.0, 0.0
        for j in range(n + 1):
            fold_wide = _pick(m.eq(which, float(j)), wides[j], fold_wide, m)
        turn = lambda v: (v[0] * e[0] - v[1] * e[1], v[0] * e[1] + v[1] * e[0])  # noqa: E731
        wides, fold_wide = [turn(v) for v in wides], turn(fold_wide)
        wides, fold_wide, sags, fold_sag = _in_hands(has, rope, starts, s, which, at, wides, fold_wide, up, m)
        for j, h, _ in held:  # what goes smoothly from joint to joint cuts a corner, and goes through a hand
            if 0 < j < n:
                p, q, r = at[j - 1:j + 2]
                at[j] = _pick(h & mine[j], tuple(1.5 * b - .25 * (a + c_) for a, b, c_ in zip(p, q, r)), q, m)
        shows = m.where(m.eq(which, 0.0 if up else float(n)), 0.0, 1.0)  # and all of it is on one side
        layer = []
        for j, (p, i, own, way, wide) in enumerate(zip(at, mine, loose, ways, wides)):
            fold = m.where(i & _no(m.eq(which, float(j))) | ends, 0.0, point)
            nx, ny = (face * shows * (1 - (1 - PINCHED) * fold) * m.where(i, v, o) for v, o in zip(wide, fold_wide))
            hangs = tuple(shows * (DROOPS * fold * d + m.where(i, a, b)) for d, a, b in zip((e[1], -e[0]), sags[j], fold_sag))
            if up:  # which is nowhere as long as it goes by its springs
                there = m.where(awake > 0, 1.0, 0.0)
                layer.append((tuple(a + there * (b - a) for a, b in zip(loose[0], p)), (there * nx, there * ny), tuple(there * v for v in hangs)))
                continue
            layer.append((tuple(a + awake * (b - a) for a, b in zip(own, p)), tuple(a + awake * (b - a) for a, b in zip(way, (nx, ny))), tuple(awake * v for v in hangs)))
        out.append(layer)
    return (*out, much)


def _spread(x, small, rope: Rope, m) -> tuple:
    """How wide a strand is so far along from a hand that has it together, and how much farther from the hand than its middle its sides are there, both of half its width. A thread that lies aside of the hand is as
    long as it was: it runs on from there in a fan, which is the narrower the nearer it is; and right at the hand it is crumpled, or a line across it would lie over the next ones.
    `small`: how wide it is in the hand."""
    half, close = .5 * rope.wide, m.arcsin(m.clip(small, .1, 1.0)) / (.5 * math.pi)
    opens = close + (1 - close) * (1 - m.maximum(1 - x / (SPREAD * rope.wide), 0.0) ** 2)
    far, angle = m.sqrt(x * x + half * half), opens * m.arctan2(half, x)
    wide = far * m.sin(angle) / half
    return wide, (far * m.cos(angle) - x) / half * wide * m.sqrt(m.sqrt(wide))


def _in_hands(has: Sequence, rope: Rope, starts: Sequence, s, which, at: Sequence, wides: Sequence, fold: tuple, up: bool, m) -> tuple:
    """What hands do to one layer of a strand that they have hold of (`has`: which joint, how wide it is in that hand, how much that has it together): which way and how far it is wide at each joint and at its
    crest, and how far its sides hang from its middle there, as `sides` of a `Ribbon`. It goes out from the hand as a fan, along the strand on either side, so the corners of an end that is held hang down
    beside the hand."""
    n, sags, fold_sag = len(rope.long), [(0.0, 0.0)] * len(starts), (0.0, 0.0)
    for h, small, holds in has:
        crest, new, hangs = m.eq(which, float(h)), [], []
        goes = []
        for j in range(n + 1):
            x = m.maximum(abs(starts[j] - starts[h]), 1e-9)
            d = tuple((a - b) / x for a, b in zip(at[j][:2], at[h][:2]))
            goes.append(tuple(v / m.maximum(m.sqrt(d[0] * d[0] + d[1] * d[1] + 1e-18), .3) for v in d))
        on, back = (h - 1, h + 1) if up else (h + 1, h - 1)  # the side on which this layer goes on from its crest, and the other
        on, back = (goes[j] if 0 <= j <= n else None for j in (on, back))
        away = tuple(-v for v in back) if on is None else on if back is None else _pick(crest, on, tuple(.5 * (a - b) for a, b in zip(on, back)), m)
        apart = (tuple(m.where(crest, 0.0, v) for v in back) if on is None else on if back is None else _pick(crest, on, tuple(.5 * (a + b) for a, b in zip(on, back)), m))
        for j in range(n + 1):
            wide, more = _spread(abs(starts[j] - starts[h]), small, rope, m)
            on_ = (j < h) == up
            o = away if j == h else goes[j] if on_ else tuple(-v for v in goes[j])
            much = holds * m.maximum(1 - abs(starts[j] - starts[h]) / (SPREAD * rope.wide), 0.0) ** (1 if j != h else 0)
            fan = -o[1] * wide, o[0] * wide
            own = tuple(v * (1 - holds * (1 - wide)) for v in wides[j])
            new.append(_mix(own, fan, much))
            hangs.append(tuple(holds * more * v for v in (apart if j == h else goes[j])))
        for of in (new, hangs):  # what goes smoothly from joint to joint is in the hand as that has it
            beside = [of[j] for j in (h - 1, h + 1) if 0 <= j <= n]
            here = beside[0 if up or h == n else -1] if len(beside) > 1 else beside[0]
            at_crest = tuple(1.2 * a - .2 * b for a, b in zip(of[h], here))
            of[h] = at_crest if len(beside) < 2 else _pick(crest, at_crest, tuple(1.5 * a - .25 * (b + c) for a, b, c in zip(of[h], *beside)), m)
        wides = new
        sags = [tuple(a + b for a, b in zip(p, q)) for p, q in zip(sags, hangs)]
        fold = tuple(v * (1 - holds * (1 - _spread(abs(s - starts[h]), small, rope, m)[0])) for v in fold)
    if has:
        for j in range(n + 1):
            here = m.eq(which, float(j))
            fold, fold_sag = _pick(here, wides[j], fold, m), _pick(here, sags[j], fold_sag, m)
    return wides, fold, sags, fold_sag


class Ribbon:
    """What bends as a flat strip in space does. `joints`: its places at rest. Each point keeps its place along the strip and across it, and the strip's middle and the way it is wide go smoothly from joint
    to joint, a cubic B-spline of what they are at these: `middle + d wide + d² sides`. All of it is linear in the three vectors of each joint, which are its values, so where the strip points at us, and is
    a line in the picture, nothing of it is undefined, and the way it is wide doesn't turn over where the strip does. `half`: how far from its middle it goes, which `sides` is measured in."""

    def __init__(self, joints: Sequence, half: float = 1.0):
        self.joints, self.half = np.array([tuple(j)[:2] for j in joints], float), max(float(half), 1e-9)
        way = np.diff(self.joints, axis=0)
        self.lengths = np.linalg.norm(way, axis=1)
        self.start = np.r_[0, np.cumsum(self.lengths)]
        self.across = self._across(self.joints)
        self.rest = np.concatenate([self.joints, self.across, np.zeros_like(self.joints)])

    @staticmethod
    def _across(joints: np.ndarray) -> np.ndarray:
        """Which way it is wide at each joint, left of the way on."""
        d = np.concatenate([joints[1:2] - joints[:1], joints[2:] - joints[:-2], joints[-1:] - joints[-2:-1]])
        d = d / np.maximum(np.linalg.norm(d, axis=1), 1e-12)[:, None]
        return np.stack([-d[:, 1], d[:, 0]], axis=1)

    def __len__(self) -> int:
        return len(self.rest)

    def _basis(self, s: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """How much each joint has of places along it, and how fast that changes."""
        n = len(self.lengths)
        k = np.clip(np.searchsorted(self.start, s, "right") - 1, 0, n - 1)
        t = (s - self.start[k]) / self.lengths[k]
        u = np.clip(t, 0, 1)
        w = np.stack([(1 - u) ** 3, 3 * u ** 3 - 6 * u ** 2 + 4, -3 * u ** 3 + 3 * u ** 2 + 3 * u + 1, u ** 3], 1) / 6
        dw = np.stack([-3 * (1 - u) ** 2, 9 * u ** 2 - 12 * u, -9 * u ** 2 + 6 * u + 3, 3 * u ** 2], 1) / 6
        w = w + dw * (t - u)[:, None]  # past an end it goes on straight
        out, slope, rows = np.zeros((len(s), n + 1)), np.zeros((len(s), n + 1)), np.arange(len(s))
        for c in range(4):
            j = k - 1 + c
            beyond = (j < 0) | (j > n)  # a joint past an end lies as far out as the last but one lies in
            for to, much in ((np.clip(j, 0, n), np.where(beyond, 2.0, 1.0)), (np.where(j < 0, 1, n - 1), np.where(beyond, -1.0, 0.0))):
                np.add.at(out, (rows, to), w[:, c] * much)
                np.add.at(slope, (rows, to), dw[:, c] * much / self.lengths[k])
        return out, slope

    def _middle(self, s: np.ndarray) -> tuple:
        w, dw = self._basis(s)
        return w @ self.joints, dw @ self.joints, w @ self.across, w, dw

    def place(self, points) -> tuple[np.ndarray, np.ndarray]:
        """Where points of the resting drawing stand: along the strip and across it."""
        P = np.asarray(points, float).reshape(-1, 2)
        grid = np.linspace(-.5 * self.start[-1], 1.5 * self.start[-1], 400)
        c, _, a, _, _ = self._middle(grid)
        s = grid[np.argmin(((P[:, None] - c) ** 2).sum(2), axis=1)] if len(P) else np.zeros(0)
        d = np.zeros(len(P))
        for _ in range(20):
            c, dc, a, _, dw = self._middle(s)
            da, e = dw @ self.across, P - c - d[:, None] * a
            j = dc + d[:, None] * da
            det = j[:, 0] * a[:, 1] - j[:, 1] * a[:, 0]
            det = np.where(np.abs(det) > 1e-9, det, 1e-9)
            s, d = s + (e[:, 0] * a[:, 1] - e[:, 1] * a[:, 0]) / det, d + (j[:, 0] * e[:, 1] - j[:, 1] * e[:, 0]) / det
        return s, d

    def weights(self, points) -> np.ndarray:
        """One row a point of the resting drawing, one column a value."""
        s, d = self.place(points)
        w = self._basis(s)[0]
        return np.concatenate([w, w * d[:, None], w * (d * d / self.half)[:, None]], axis=1)

    def slopes(self, points) -> np.ndarray:
        """How the weights change along x and along y: points x 2 x columns."""
        s, d = self.place(points)
        _, dc, a, w, dw = self._middle(s)
        j = np.stack([dc + d[:, None] * (dw @ self.across), a], axis=2)  # d(x, y) / d(s, d)
        ds = np.concatenate([dw, dw * d[:, None], dw * (d * d / self.half)[:, None]], axis=1)
        dd = np.concatenate([np.zeros_like(w), w, w * (2 * d / self.half)[:, None]], axis=1)
        return np.einsum("nki,nkc->nic", np.linalg.inv(j), np.stack([ds, dd], axis=1))

    def values(self, layer: Sequence) -> list[tuple]:
        """The values of what `shown` gives for a layer."""
        return [v[k] for k in range(3) for v in layer]

    def moves(self, layer: Sequence) -> list[tuple]:
        """The values less those at rest."""
        return [(x - float(a), y - float(b)) for (x, y), (a, b) in zip(self.values(layer), self.rest)]

    def moved(self, layer) -> np.ndarray:
        return np.array(self.values(layer), float) - self.rest

    def poses(self) -> list[np.ndarray]:
        """Moves to measure a drawing's bend by: folded in the middle of each bone, either side of it laid together there, and bent aside."""
        out, n, none = [], len(self.lengths), np.zeros_like(self.joints)
        along = np.stack([self.across[:, 1], -self.across[:, 0]], axis=1)  # as far down as the corners of an end hang that a hand has
        for i in range(n):
            top = (self.joints[i] + self.joints[i + 1]) / 2
            for mine in (np.arange(n + 1) <= i, np.arange(n + 1) > i):
                out.append(np.concatenate([np.where(mine[:, None], none, top - self.joints), none, np.where(mine[:, None], none, along)]))
        for by in (.5, -.5):
            s = (self.start / self.start[-1])[:, None]
            aside = self.joints + by * self.start[-1] * s * s * self.across
            out.append(np.concatenate([aside - self.joints, self._across(aside) - self.across, none]))
        return out
