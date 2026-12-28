"""A hand that has a thing: where that sits in it, how the hand is turned for it, and how far each joint of each finger is closed.

What meets is skin and skin (`skin.Field`). A thing may lie against the palm with the fingers round it, be between the pads of thumb and forefinger, or
hang by a part of it from a bent finger; no one says which. Each is tried at many places at once, and with the hand turned a little to every side; every finger closes
until it meets the thing, the joints past the one that did going on until they do. Of all these the hand has it as it holds it with the least force (`effort`): its weight
carried, and kept from tipping to any side, by skin that pushes and rubs. A ring comes to be held by its side and not by its hole, a lantern to hang, a card to be between
pads, a plate to lie on what is under it."""

from __future__ import annotations

import os
from dataclasses import dataclass, replace

import numpy as np

from . import arms, skin, usual
from . import turns as T
from .words import HANDS

FINGERS = ("thumb", "index", "middle", "ring", "pinky")
#: In how many steps a finger closes, how far past a fist it may, how open a hand comes to a thing, by how much of what it closes, and how far one closes
#: that meets nothing.
STEPS, PAST, COMES_OPEN, MEETS_NONE = 18, 1.12, .55, .62
#: How thick a lower arm is, of the way from wrist to knuckles; how far over the palm a thumb is tried, and where on each of a finger's bones it is looked whether it meets the thing.
THICK = .33
THUMB = np.linspace(-.25, .95, 7)
ALONG = ((.55, .8, 1.0), (.25, .5, .75, 1.0))
#: How far of its thickness a finger is pressed flat on what lies beside a thing, where it must get under that.
PRESSED = .35
#: How far past straight it lies back at its first joint, to be out of the way of that.
LIES_BACK = .35
#: From how far opened for a table fingers don't hold a thing from there on but come on it from above, and the thing goes up in the hand; how much higher that is at the most, by hands' lengths; what counts of it: that height, a fingertip that is
#: above the table, one that is bent otherwise than usual; and how ill that may be.
STRAIGHTENED, HIGHEST, COMES_UP, LOW, BENT_SO, ILL_SO = .35, .55, .3, .15, .3, 1.0
#: How far closed a finger is that is a hook as a thing is hung on it; and how far to a side in the palm a thing is tried that something lies beside.
HOOKS, ASIDE = (.3, .6), (-.5, -.25, 0.0, .25, .5)
#: What counts: the forces that hold a thing; how well skin rubs; the hand's own turn and the bend of its wrist, by their squares; a finger or a thumb that touches nothing; and one that has to be opened for what lies beside the thing.
EFFORT, RUBS, TURNED, BENT, IDLE, OPENED = .22, .5, .55, 1.5, (.06, .3), (.25, .8)
#: The same of a usual hold, which has them where they were: one that hangs in the air beside a thing doesn't look as if it held that.
HANGS_BY = .2, .3
#: And a finger or a thumb that is through a ring, or in a cup, unless it hangs there or was told to be.
IN_IT = .15, .3
#: One that is in what a cup, a bowl or a jar has in it, if it is upright: that is for what is drunk from it. Its flesh is lower than its bones, by so much of how thick it is.
IN_CUP, LOWER = 1.2, .6
#: And a hand that is over it, as a lid is, as much of it as is.
OVER_CUP = .8
#: And one that has it from above its rim, as much of the hand as is higher.
LID = 1.5
#: And a finger or a thumb that stands up beside a cup, past its rim: it is in the face of who drinks from it.
OVER_RIM = .8
#: How much the lower arm rolling counts of the hand's own turn: that is easy to it, as far as palm up or palm down.
ROLLS = np.array([.3, 1.0, 1.0])
#: How much of a wrist's way a hand turns by itself to have a thing better, where a pose says how it is held.
HELD_SO = .35
#: What a way of having a thing costs at the least besides how it is found, and by how much one may be dearer than the best and still be gone on from.
AT_LEAST, ALMOST = .12, .25
#: What a hand's length more than the arm is long costs.
OUT_OF_REACH = 6.0
#: Of what is aimed, about the line that is aimed, how many ways round are tried; what it costs that it doesn't stand as it was made to stand, on its side, where that shows; and that it is
#: rolled at all, and how far once it has been aimed.
ROLLED, STANDS, ROLLS_ROUND = 16, 6.0, (.25, .8)
#: The same of what is only carried, upright as it stood, about what is up: that it is turned at all, and how far.
CARRIED_ROUND = .4, .15
#: How far above a thing's weight it is held where it hangs, by hands' lengths.
HANGS = .3
#: How many turns of a hand are tried in one go.
AT_ONCE = 5
#: How ill a usual hold may fit a thing, and what it may cost with the force that it takes, so that nothing else is looked for; and of how many that is reckoned.
USUAL, RECKONED = (1.5, 5.0), 20
#: What it costs that a hand is at a place of a thing that it is to stay off; that a place which works, a hammer's face, a knife's point, a cup's rim, is not on the side of its thumb or its fingertips; and that what has its
#: weight at the end that works isn't held at the other one.
LEAVES, WORKS, FAR_END = 2.5, .8, 7.0
#: How far from the end of a tool's handle the middle of the palm is at least, by hands' lengths.
END = .6
#: What it costs that a handle slides through a hand between where it takes a tool and where it has it for its work, and besides by hands' lengths.
SLIDES = .1, .05
#: How much less the force counts that it takes to carry a tool that is swung.
LIGHT = .8
#: From how well fingers lie on a thing on that they are no better there.
ENOUGH = 3.5
#: What a hand holds a thing by, if a pose doesn't say it: its palm or a hook, with all fingers, or the pads of thumb and forefinger.
WAYS = ("palm", "pinch")
#: How far from the middle of the palm the weight of what lies on it may be, by hands' lengths; and by how much a thing on a hand is tipped, in radians, to see
#: whether its weight goes on down from there, and by what share.
OVER_PALM, TIPPED, FALLS = .3, .42, .03
#: What a hold costs that is told to be a pinch and covers all of a thing: one has a watch, a card, a flower by an edge, and the rest of it is seen.
HIDES = 3.0

#: To which sides a hand is turned as it is tried.
WAYS_ROUND = np.concatenate([np.eye(3), -np.eye(3), .7 * np.array([(1, 1, 0), (1, -1, 0), (-1, 1, 0), (-1, -1, 0), (1, 0, 1), (-1, 0, 1), (1, 0, -1), (-1, 0, -1), (0, 1, 1), (0, -1, 1), (0, 1, -1), (0, -1, -1)])])


def row(name: str, f: str, hand) -> np.ndarray:
    """A finger's angles in one of a hand's drawings, all of its bend shared among the joints that it has there; one that no hand has is straight or, in a fist, rolled up."""
    n = len(hand.bones[f])
    return shared(HANDS[name][f], f, hand) if f in FINGERS else np.full(n, 1.5 if name == "fist" else 0.0)


def shared(angles, f: str, hand) -> np.ndarray:
    """A finger's angles for one of this hand, which is bent as much. The first of a thumb is how far over the palm it is, if it swings so (`hand.swings`)."""
    a, n = np.asarray(angles, float), len(hand.bones[f])
    first = a[:0]
    if f == "thumb" and len(a) == 3:
        a, first = a[1:], a[:1] if hand.swings else first
    n -= len(first)
    return np.concatenate([first, a if len(a) == n else np.diff(np.interp(np.linspace(0, 1, n + 1), np.linspace(0, 1, len(a) + 1), np.r_[0.0, np.cumsum(a)]))])


def places(hand, f: str, angles) -> np.ndarray:
    """Where the joints of a finger are and its end, from the wrist in the hand's own frame, for rows of its joints' angles."""
    p = [*hand.joints[f][:-1], hand.flesh[f][0]]
    M, at = np.eye(3)[None], np.broadcast_to(np.asarray(p[0], float), (len(angles), 3))
    out = [at]
    for k, (u, v) in enumerate(zip(p, p[1:])):
        M = M @ T.from_axis(np.broadcast_to(hand.axes[f][k], (len(angles), 3)), angles[:, k])
        at = at + M @ np.asarray(v - u, float)
        out.append(at)
    return (np.stack(out, 1) - hand.wrist) @ hand.frame


def _spots(joints) -> list:
    """Of the bones between places of joints, the spots by the bone."""
    return [np.stack([joints[:, k] + s * (joints[:, k + 1] - joints[:, k]) for s in ALONG[min(k, 1)]], 1) for k in range(joints.shape[1] - 1)]


def _from_bones(spots, joints, r: float):
    """How far spots (n x m x 3) are from a finger whose joints are at places (n x k x 3)."""
    a, b = joints[:, None, :-1], joints[:, None, 1:]
    d, v = b - a, spots[:, :, None] - a
    s = np.clip((v * d).sum(-1) / np.maximum((d * d).sum(-1), 1e-18), 0.0, 1.0)
    return np.linalg.norm(v - s[..., None] * d, axis=-1).min(2) - r


@dataclass
class Rows:
    """Ways of having a thing that are tried at once: where it is in the hand, and how that is turned from how the pose has it. Both in the hand's own frame, so what is
    at `p` of the thing's own place is at `at + p @ L` in it."""

    at: np.ndarray
    L: np.ndarray

    def __len__(self):
        return len(self.at)

    def __getitem__(self, i) -> "Rows":
        return Rows(self.at[i], self.L[i])

    def with_(self, other: "Rows") -> "Rows":
        return Rows(np.concatenate([self.at, other.at]), np.concatenate([self.L, other.L]))

    def of_thing(self, p):
        """Places of the hand, some for each row, from the thing's own place."""
        return np.einsum("nij,nmj->nmi", self.L, np.broadcast_to(p, (len(self), *np.shape(p)[-2:])) - self.at[:, None])

    def far(self, field, p):
        return field(self.of_thing(p))

    def out(self, field, p, by):
        """The ways straight out of the thing there, as the hand has it."""
        return np.einsum("nij,nmi->nmj", self.L, field.out(self.of_thing(p), by))


@dataclass
class Task:
    """What a hand is to hold: the thing's skin, about the place that is to be `at` in the hand, all in the hand's own frame as the pose has it."""

    field: object
    at: np.ndarray
    weight: np.ndarray  # where its weight is
    down: np.ndarray  # which way that goes
    elbow: np.ndarray | None = None
    beside: object = None  # the skin of what lies beside it
    heavy: float = 1.0  # how much it weighs for this hand: 1, as much as is felt
    told: bool = False  # whether a pose says by what part of it, or where on it, a hand has it
    away: float = .15  # how much it counts if a hand has it elsewhere than there, by hands' lengths
    reach: tuple | None = None  # where the shoulder is from the wrist that would have it `at` there, and how long the arm
    later: arms.Places | None = None  # where the hand has it as it takes it, if a pose doesn't say how it is turned there, and where it brings it
    what: tuple | None = None  # how much it is held for each of `usual.FOR`
    tips: np.ndarray | None = None  # places of it, n x 3, that a later pose puts somewhere: it is used by them
    leaves: np.ndarray | None = None  # places of it, n x 3, that the hand stays off: what of it is put somewhere, and where who is given it would have it
    stays: bool = False  # nobody carries it: it bears the hand, wherever that has hold of it
    other: tuple | None = None  # another hand has it from the other side: a place and the way through that by which the two mirror each other
    slides: bool = False  # a handle may slide through the hand once it has it: there is time, and `later` begins with where it takes it

    def leant(self, L) -> "Task":
        """The same for a hand that is another way round."""
        turned = lambda f: None if f is None else f.turned(L)  # noqa: E731
        return Task(turned(self.field), self.at @ L, self.weight @ L, self.down @ L, None if self.elbow is None else self.elbow @ L, turned(self.beside), self.heavy, self.told, self.away,
                    None if self.reach is None else (*(np.asarray(self.reach[:3], float) @ L), self.reach[3]),
                    None if self.later is None else self.later.turned(L), self.what, None if self.tips is None else self.tips @ L, None if self.leaves is None else self.leaves @ L, self.stays, None if self.other is None else tuple(v @ L for v in self.other), self.slides)

    def arm(self, L) -> np.ndarray | None:
        """Spots of the lower arm next to the hand, for its turns: they are no more in a thing than the hand is."""
        return None if self.elbow is None else np.linspace(.08, .6, 6)[None, :, None] * (self.elbow @ L)[:, None]


def closes(task, rows, hand, f: str, begin, end, whole=False, over=()):
    """How far a finger closes on a thing from the angles `begin` toward `end`: its angles, how far each of its bones then is from the thing, and how far of its way it went, 1 where it
    met nothing. `whole`: all its joints stop as its end meets it. `over`: other fingers that it lies on, `[(their joints' places, how thick)]`."""
    n, r = len(rows), hand.flesh[f][1]
    begin, end = (np.broadcast_to(np.asarray(v, float), (n, np.shape(v)[-1])) for v in (begin, end))
    in_palm = np.r_[1e3 * (f == "thumb" and hand.swings), np.zeros(begin.shape[1] - 1)]  # the thumb's first bone is of the palm
    step, a, going = (end - begin) / STEPS, begin.copy(), np.ones(begin.shape)

    def far(a, of=slice(None), alone=False):
        spots = _spots(places(hand, f, a))
        each = np.concatenate(spots, 1)
        d = rows[of].far(task.field, each)
        for joints, thick in () if alone else over:
            d = np.minimum(d, _from_bones(each, joints[of], thick))
        ends = np.cumsum([0, *(s.shape[1] for s in spots)])
        return np.stack([d[:, i:j].min(1) for i, j in zip(ends, ends[1:])], 1) - r + in_palm

    was, went = far(a), np.zeros(n)
    going *= np.cumprod(was[:, ::-1] > 0, 1)[:, ::-1] if not whole else (was.min(1) > 0)[:, None]
    lengths = np.linalg.norm(np.diff([*hand.joints[f][:-1], hand.flesh[f][0]], axis=0), axis=1)
    fast = np.abs(step) @ np.cumsum(lengths[::-1])[::-1]  # no farther than that goes any of it in a step
    left = np.full(n, float(STEPS))
    of = np.nonzero(going.any(1))[0]
    while len(of):  # those that still move, as many steps at once as are safe
        many = np.minimum(np.maximum(np.floor(was[of].min(1, where=going[of] > 0, initial=np.inf) / np.maximum(fast[of], 1e-12)), 1.0), left[of])[:, None]
        move = going[of] * step[of] * many
        now = far(a[of] + move, of)
        meets = (now <= 0) & (was[of] > 0)
        part = np.where(meets, was[of] / np.maximum(was[of] - now, 1e-12), 1.0).min(1)  # to where the first of them met it
        a[of] += move * part[:, None]
        went[of] += going[of, -1] * part * many[:, 0] / STEPS
        left[of] -= many[:, 0]
        short = part < 1
        if short.any():
            now[short] = far(a[of[short]], of[short])
        was[of] = now
        stop = np.where(now <= 0, 0.0, 1.0)
        going[of] *= stop.min(1)[:, None] if whole else np.cumprod(stop[:, ::-1], 1)[:, ::-1]
        of = of[going[of].any(1) & (left[of] > 0)]
    return a, far(a, alone=True) if over else was, went


def _deep(field, rows, spots, r=0.0):
    """How deep spots of a hand are in a thing, all together."""
    return 0.0 if field is None or spots is None else np.maximum(r - rows.far(field, spots), 0.0).sum(1)


def _thick(hand) -> float:
    """How thick its fingers are."""
    return float(np.mean([r for _, r in hand.flesh.values()]))


def _long(hand) -> float:
    return float(np.linalg.norm(hand.knuckles - hand.wrist))


def _hidden(task, one, hand, angles: dict) -> float:
    """How much of a thing's skin a hand covers that has it so, from 0 to 1: that before which, straight out from it, there is a finger or the hand."""
    joints = [places(hand, f, np.asarray(a, float)[None])[0] for f, a in angles.items()]
    bones = [(p, q, hand.flesh[f][1]) for f, j in zip(angles, joints) for p, q in zip(j, j[1:])] + [(np.zeros(3), j[0], hand.flesh[f][1]) for f, j in zip(angles, joints)]
    long, much = _long(hand), np.cumsum(task.field.much)
    seen = task.field.near[np.searchsorted(much, (np.arange(200) + .5) / 200 * much[-1])]  # as many on each piece of it as that is large
    a, b = (one.of_thing(np.array([bone[i] for bone in bones])[None])[0] for i in (0, 1))
    r = np.array([bone[2] for bone in bones])
    p = seen[:, None] + task.field.out(seen, .02 * long)[:, None] * (np.linspace(.05, .5, 6) * long)[:, None]  # out from each
    q, d = p[:, :, None] - a, b - a
    t = np.clip((q * d).sum(-1) / np.maximum((d * d).sum(-1), 1e-12), 0.0, 1.0)
    return float((np.linalg.norm(q - t[..., None] * d, axis=-1) < r).any((1, 2)).mean())


def _pinches(task, hand, Ls, many=2) -> list:
    """Where a thing is between thumb and forefinger, for turns of the hand: `[(a cost, a row, {finger: angles})]`, the best of each that lie apart; none where these two get round nothing of it."""
    field, long = task.field, _long(hand)
    begin, closed = ({f: row(name, f, hand) for f in FINGERS if f in hand.bones} for name in ("open", "pinch"))
    rest = np.concatenate([hand.inside, *(np.concatenate(_spots(places(hand, f, a[None])), 1)[0] for f, a in closed.items() if f not in ("thumb", "index"))])
    begin = {f: begin[f] for f in ("thumb", "index")}
    end = {f: begin[f] + 1.45 * (closed[f] - begin[f]) for f in begin}
    pads = np.mean([places(hand, f, begin[f][None] + .8 * (closed[f] - begin[f]))[0, -1] for f in begin], 0)
    r = {f: hand.flesh[f][1] for f in begin}
    # With each of some spots between the pads: of its skin, and of what is round where it is to be held.
    size = np.clip(np.ptp(field.near, 0) / 2, .1 * long, .8 * long)
    some = field.near[np.linalg.norm(field.near, axis=1) < 2 * long]
    some = np.concatenate([some[:: max(len(some) // 160, 1)], np.stack(np.meshgrid(*(np.linspace(-x, x, 5) for x in size), indexing="ij"), -1).reshape(-1, 3)])
    rows = Rows(pads - np.einsum("mi,lij->lmj", some, Ls).reshape(-1, 3), np.repeat(Ls, len(some), 0))
    of, got = np.repeat(np.arange(len(Ls)), len(some)), []
    for n in range(3):
        a, d = {}, {}
        for f in begin:
            a[f], d[f], _ = closes(task, rows, hand, f, begin[f], end[f], whole=True)
        ends = {f: places(hand, f, a[f])[:, -1] for f in begin}
        between, both = ends["index"] - ends["thumb"], (ends["index"] + ends["thumb"]) / 2
        far = np.linalg.norm(between, axis=1)
        u = between / np.maximum(far, 1e-9)[:, None]
        out = {f: rows.out(field, ends[f][:, None], .3 * r[f])[:, 0] for f in ends}
        faces = np.minimum((out["index"] * u).sum(1), -(out["thumb"] * u).sum(1))  # 1 where the two push at each other through it
        miss = sum(np.maximum(d[f][:, -1], 0.0) for f in d) / long
        inside = sum(np.maximum(-d[f], 0.0).sum(1) for f in d) / long
        arm = task.arm(rows.L)
        deep = (_deep(field, rows, rest, .5 * r["index"]) + _deep(task.beside, rows, hand.inside) + 3 * sum(_deep(x, rows, arm, THICK * long) for x in (field, task.beside))) / long
        middle = rows.of_thing(both[:, None])[:, 0]  # what is between them is the thing
        cost = 2.6 * (1 - faces) + 14 * miss + 10 * inside + 2 * deep + 8 * np.maximum(field(middle), 0.0) / long + task.away * np.linalg.norm(middle, axis=1) / long + 3 * (far < r["index"] + r["thumb"])
        good = (faces >= .4) & (miss <= .03)
        near = []
        for k in range(len(Ls)):
            mine = np.nonzero(of == k)[0]
            mine, kept = mine[np.argsort(cost[mine], kind="stable")], []
            for i in mine[:60]:
                if all(np.linalg.norm(rows.at[i] - rows.at[j]) > .12 * long * .5 ** n for j in kept):
                    kept.append(i)
                    if good[i]:
                        got.append((float(cost[i]), k, rows[[i]], {f: a[f][i] for f in a}))
                if len(kept) == 4:
                    break
            near += kept
        if n < 2:  # and finer about the best of them that lie apart
            off = np.stack(np.meshgrid(*[(-1, 0, 1)] * 3, indexing="ij"), -1).reshape(-1, 3) * .11 * long * .4 ** n
            near = np.array(near)
            of = np.repeat(of[near], len(off))
            rows = Rows((rows.at[near][:, None] + off).reshape(-1, 3), np.repeat(rows.L[near], len(off), 0))
    best, count = [], np.zeros(len(Ls), int)
    for g in sorted(got, key=lambda g: g[0]):
        if count[g[1]] < many and all(g[1] != k or np.linalg.norm(g[2].at - q.at) > .1 * long for _, k, q, _ in best):
            best.append(g)
            count[g[1]] += 1
    if not best:
        return []
    rows = Rows(np.concatenate([q.at for _, _, q, _ in best]), np.concatenate([q.L for _, _, q, _ in best]))
    index = np.stack([met["index"] for *_, met in best])
    for n, f in enumerate(f for f in FINGERS[2:] if f in hand.bones):  # the others meet it too, or go with the forefinger, each a little more closed
        begin_, way = row("open", f, hand), np.stack([shared(a, f, hand) for a in index]) * (1.15 + .15 * n) + .06
        with_it = closes(task, rows, hand, f, begin_, way)[0]
        a, d, _ = closes(task, rows, hand, f, begin_, np.maximum(1.3 * row("pinch", f, hand), way))
        meets = d[:, -1] < .15 * hand.flesh[f][1]
        for i, (*_, met) in enumerate(best):
            met[f] = a[i] if meets[i] else with_it[i]
    return [(cost, q, met) for cost, _, q, met in best]


def _round(task, rows, hand, begin: dict) -> tuple:
    """Every finger closed on a thing from the angles that they come with: the angles, and how well they and the thumb touch it."""
    field, touch, angles = task.field, 0.0, {}
    for f in (f for f in hand.bones if f != "thumb"):
        n, r, a = len(hand.bones[f]), hand.flesh[f][1], np.broadcast_to(begin[f], (len(rows), len(hand.bones[f]))).copy()
        for _ in range(3):  # straight it is in the thing: it lies back
            deep = rows.far(field, np.concatenate(_spots(places(hand, f, a)), 1)).min(1) < .9 * r
            if not deep.any():
                break
            a[deep] -= np.r_[.16, np.full(n - 1, .05)]
        angles[f], d, _ = closes(task, rows, hand, f, a, PAST * row("fist", f, hand))
        touch = touch + _touches(hand, f, d)
    if "thumb" in hand.bones:  # it comes from as far over the palm as is best, over what is there and onto the fingers
        n, m, r = len(rows), len(THUMB) if hand.swings else 1, hand.flesh["thumb"][1]
        many = lambda v: np.repeat(v, m, 0)  # noqa: E731
        first = np.tile(THUMB if hand.swings else (.3,), n)
        ends = [np.tile(shared(a, "thumb", hand), (n * m, 1)) for a in ((0.0, -.05, -.05), (0.0, .85, 1.05))]
        for e in ends if hand.swings else ():
            e[:, 0] = first
        every = Rows(many(rows.at), many(rows.L))
        a, d, went = closes(task, every, hand, "thumb", *ends, over=[(many(places(hand, f, angles[f])), hand.flesh[f][1]) for f in ("index", "middle") if f in angles])
        tip = places(hand, "thumb", a)[:, -1:]
        across = every.out(field, tip, .3 * r)[:, 0, 2]  # from the side of it that the palm isn't on
        good = _touches(hand, "thumb", d) + 1.0 * across * (every.far(field, tip)[:, 0] < 2 * r) - .5 * np.abs(first - .3) - .6 * (went > .98) - 6 * (went <= 0) * (d.min(1) < -.3 * r)
        i = good.reshape(n, m).argmax(1) + m * np.arange(n)
        angles["thumb"], touch = a[i], touch + 1.5 * good[i]
    return angles, touch


def straight(hand, f: str, a) -> np.ndarray:
    """A finger's joints opened as far as it goes to be off what lies beside a thing."""
    return np.minimum(row("open", f, hand) - (0.0 if f == "thumb" and hand.swings else np.r_[LIES_BACK, np.zeros(np.shape(a)[-1] - 1)]), a)


def cleared(task, rows, hand, angles: dict) -> tuple:
    """The fingers of a hand that has a thing, each opened as little as takes it out of what lies beside that, a table that the thing is still on: `({finger: angles}, how far
    each is opened, 0 to 1, how deep they and the hand still are in it)`. They close under the thing as it leaves that."""
    out, wide, deep = {}, {}, _deep(task.beside, rows, hand.inside)
    some, n = np.linspace(0, 1, 9), len(rows)
    many, k = Rows(np.repeat(rows.at, len(some), 0), np.repeat(rows.L, len(some), 0)), np.arange(n)
    for f, a in angles.items():
        of_palm = f == "thumb" and hand.swings
        back = straight(hand, f, a)
        every = (a[:, None] + some[:, None] * (back - a)[:, None]).reshape(-1, a.shape[1])
        d = ((1 - PRESSED) * hand.flesh[f][1] - many.far(task.beside, np.concatenate(_spots(places(hand, f, every))[int(of_palm):], 1))).max(1).reshape(n, len(some))
        clear = d <= 0
        i = np.where(clear.any(1), clear.argmax(1), d.argmin(1))
        j = np.maximum(i - 1, 0)
        m = np.where(clear[k, i] & (i > 0), some[j] + (some[i] - some[j]) * d[k, j] / np.maximum(d[k, j] - d[k, i], 1e-12), some[i])
        out[f], wide[f], deep = a + m[:, None] * (back - a), m, deep + np.maximum(d[k, i], 0.0)
    return out, wide, deep


def comes_on(task, one, hand, angles: dict) -> tuple | None:
    """How a hand comes to have a thing that lies on something, a table, and that it then holds in its palm: from above with bent fingers, their ends beside the thing, and the thing goes up into the palm
    as it leaves that. `one`: how it has it then, its fingers at `angles`. How far down in the hand the thing is before that, in its own frame, and the joints of its fingers there;
    None where it takes it as it holds it, with fingers that needn't be opened much for the table, or that way none get by the thing."""
    fs = [f for f in FINGERS if f in hand.bones]
    if task.beside is None or task.stays or len(set(fs) - {"thumb"}) < 2:
        return None
    _, wide, _ = cleared(task, one, hand, {f: np.asarray(a, float)[None] for f, a in angles.items()})
    if np.mean([float(wide[f][0]) for f in fs if f != "thumb"]) < STRAIGHTENED:
        return None
    down, long, best = task.down @ one.L[0], _long(hand), None
    if down[2] < .5:  # its palm looks down on it
        return None
    ways = {f: _arched(f, hand) for f in fs}
    seen = {f: np.concatenate(_spots(places(hand, f, a))[f == "thumb" and hand.swings:], 1) for f, a in ways.items()}
    for h in np.linspace(0, HIGHEST, 10):
        row = Rows(one.at + h * long * down, one.L)
        if h and (_deep(task.beside, row, hand.inside)[0] > .02 * long):
            continue
        cost, joints = COMES_UP * h, {}
        for f, a in ways.items():
            r, p = hand.flesh[f][1], seen[f]
            on, off = (row.far(field, p.reshape(1, -1, 3)).reshape(p.shape[:2]) - r for field in (task.beside, task.field))
            in_it = np.maximum(-.15 * r - np.minimum(on, off), 0.0).sum(1)
            each = np.maximum(off[:, -3:].min(1), 0.0) / r + LOW * np.maximum(on[:, -1], 0.0) / r + 30 * in_it / r + BENT_SO * ((a - a[0]) ** 2).sum(1)
            i = int(each.argmin())
            cost, joints[f] = cost + min(float(each[i]), 4.0) / len(ways), a[i]
        if best is None or cost < best[0] - 1e-9:
            best = cost, h * long, joints
    if best is None or best[1] < .05 * long or best[0] > ILL_SO:
        return None
    _, h, joints = best
    others = [f for f in fs if f != "thumb"]
    for f in others:  # none is far from its neighbours
        near = [joints[g] for g in others if abs(others.index(g) - others.index(f)) == 1]
        joints[f] = .7 * joints[f] + .3 * np.mean([shared(a, f, hand) for a in near], 0)
    return h * down, joints


def _arched(f: str, hand) -> np.ndarray:
    """Ways in which a finger is bent over something, the most usual first."""
    n, first = len(hand.bones[f]), f == "thumb" and hand.swings
    if f == "thumb":
        a, b = (v.ravel() for v in np.meshgrid(np.linspace(-.2, 1.0, 9), np.linspace(-.1, 1.1, 9), indexing="ij"))
        rows = np.stack([a, *[b] * (n - 1 - first)], 1)
        rows = np.concatenate([np.concatenate([np.full((len(rows), 1), v), rows], 1) for v in (.0, .3, .6, .9)]) if first else rows
        usual_ = np.r_[[.6] * first, .2, [.4] * (n - 1 - first)]
    else:
        a, b = (v.ravel() for v in np.meshgrid(np.linspace(-.2, 1.5, 14), np.linspace(.1, 1.7, 13), indexing="ij"))
        rows = np.stack([a, b, *[.6 * b] * (n - 2)][:n], 1)
        usual_ = np.r_[.5, .9, [.54] * (n - 2)][:n]
    return np.concatenate([usual_[None], rows])


def _touches(hand, f, d):
    """How well a finger's bones that are so far from a thing lie on it, the last of them above all."""
    return ((d < .1 * hand.flesh[f][1]) * np.r_[np.full(max(d.shape[1] - 3, 0), .3), .3, .7, 1.0][-d.shape[1]:]).sum(1) - 4 * np.maximum(-d, 0.0).sum(1) / _long(hand)


def _laid(task, rows, hand, skin, thick) -> Rows:
    """The rows, the thing in each moved from away toward the palm until it meets spots of the hand."""
    long, Z = _long(hand), np.array([0, 0, 1.0])
    h = np.linspace(-1.6, 1.6, 65)[::-1] * long
    n, k = len(rows), np.arange(len(rows))

    def off(h):
        """For rows of heights, some for each."""
        t = rows.of_thing(skin)[:, None] - (h[..., None, None] * np.einsum("nij,j->ni", rows.L, Z)[:, None, None])
        d = (task.field(t) - thick).min(2)
        return d if task.beside is None else np.minimum(d, (task.beside(t) - thick).min(2) + .03 * long)

    far = off(np.broadcast_to(h, (n, len(h))))
    met = far <= 0
    i = np.where(met.any(1), met.argmax(1), 0)
    a, b = far[k, np.maximum(i - 1, 0)], far[k, i]
    up = np.where(met.any(1), h[np.maximum(i - 1, 0)] + (h[i] - h[np.maximum(i - 1, 0)]) * np.where(i > 0, a / np.maximum(a - b, 1e-12), 0.0), 0.0)
    return Rows(rows.at + up[:, None] * Z, rows.L)


def lies(task, hand, flat: dict) -> np.ndarray | None:
    """The place of a thing that lies on a hand that is held so (`{finger: angles}`), its weight over the palm or not far from that; None where it would fall, a ring on its edge."""
    if _falls(task):
        return None
    under = task.at + task.weight - hand.grip("palm", None)
    far = float(np.linalg.norm(under[:2]))
    task = replace(task, at=task.at - under * (1.0, 1.0, 0.0) * max(1.0 - OVER_PALM * _long(hand) / max(far, 1e-12), 0.0))
    spots = {f: np.concatenate(_spots(places(hand, f, np.asarray(a, float)[None])), 1)[0] for f, a in flat.items() if f in hand.bones and f != "thumb"}
    one = _laid(task, Rows(task.at[None], np.eye(3)[None]), hand, np.concatenate([hand.inside, *spots.values()]), np.concatenate([np.zeros(len(hand.inside)), *(np.full(len(x), hand.flesh[f][1]) for f, x in spots.items())]))
    return one.at[0]


def _falls(task) -> bool:
    """Whether what lies on something flat tips over: a ring on its edge, a tall stick, not a ball or a mug."""
    side = T.unit(np.cross(task.down, (1.0, 0, 0) if abs(task.down[0]) < .8 else (0, 1.0, 0))[None])[0]
    a = np.linspace(0, 2 * np.pi, 16, endpoint=False)[:, None]
    ways = np.cos(TIPPED) * task.down + np.sin(TIPPED) * (np.cos(a) * side + np.sin(a) * np.cross(task.down, side))
    high = ((task.field.near - task.weight) @ np.concatenate([task.down[None], ways]).T).max(0)
    return bool(high[1:].min() < (1 - FALLS) * high[0])


def _in_palm(task, hand, Ls) -> Rows:
    """Where a thing lies in the palm, more or less far to the fingers, and where something lies beside it, to a side."""
    long, at = _long(hand), _about(task, hand, Ls)
    most = float(np.clip(.5 * np.ptp(task.field.near[:, 0]) / long, .5, 1.6))
    x, y = np.meshgrid(np.r_[np.linspace(-.35, .5, 6), np.arange(.68, most, .18)] * long, np.array([0.0] if task.beside is None else ASIDE) * long, indexing="ij")
    off = np.stack([x.ravel(), y.ravel(), 0 * x.ravel()], 1)
    under = (hand.grip("palm", None) - at - np.einsum("j,ljk->lk", task.weight, Ls)) * (1.0, 1.0, 0.0)  # and with its weight over the palm, or on the way to that
    some = np.concatenate([at[:, None] + off, at[:, None] + np.array([.5, 1.0])[:, None] * under[:, None]], 1)
    return _laid(task, Rows(some.reshape(-1, 3), np.repeat(Ls, some.shape[1], 0)), hand, hand.inside, 0.0)


def _about(task, hand, Ls) -> np.ndarray:
    """Where the thing is as the hand is turned about its palm."""
    palm = hand.grip("palm", None)
    return palm + np.einsum("j,ljk->lk", task.at - palm, Ls)


def _hung(task, hand, Ls) -> tuple:
    """Where some part of a thing lies with its underside on a finger, a ring that hangs, a bag by its handle, and how far closed the fingers come there."""
    field, long = task.field, _long(hand)
    under = field.near[:: max(len(field.near) // 1500, 1)]
    under = under[(field.out(under, .03 * long) @ task.down > .75) & (np.linalg.norm(under, axis=1) < 2.5 * long)]
    under = under[:: max(len(under) // 40, 1)]
    at, L, hooks = [np.zeros((0, 3))], [np.zeros((0, 3, 3))], [np.zeros(0)]
    flat = {f: row("flat", f, hand) for f in hand.bones if f != "thumb"}
    for hook in HOOKS if len(under) else ():
        joints = {f: places(hand, f, (a + hook * (row("fist", f, hand) - a))[None]) for f, a in flat.items()}
        spots = {f: np.concatenate(_spots(j), 1)[0] for f, j in joints.items()}
        every, thick = np.concatenate(list(spots.values())), np.concatenate([np.full(len(p), hand.flesh[f][1]) for f, p in spots.items()])
        for f in [f for f in ("index", "middle") if f in flat] or list(flat)[:2]:
            j = joints[f][0]
            for k, share in ((0, .85), (1, .5)) if len(j) > 2 else ((0, .5),):
                on = j[k] + share * (j[k + 1] - j[k]) - hand.flesh[f][1] * np.einsum("j,ljk->lk", task.down, Ls)
                rows = Rows((on[:, None] - np.einsum("mi,lij->lmj", under, Ls)).reshape(-1, 3), np.repeat(Ls, len(under), 0))
                deep = np.maximum(thick - rows.far(field, every), 0.0).sum(1) + 2 * _deep(field, rows, hand.inside)
                i = np.argsort(deep.reshape(len(Ls), -1), axis=1, kind="stable")[:, :4]
                i = (i + len(under) * np.arange(len(Ls))[:, None]).ravel()
                i = i[deep[i] < .2 * long]
                at.append(rows.at[i])
                L.append(rows.L[i])
                hooks.append(np.full(len(i), hook))
    return Rows(np.concatenate(at), np.concatenate(L)), np.concatenate(hooks)


def _contacts(task, one, hand, angles: dict) -> tuple:
    """Where skin meets skin: the places and the ways straight out of the thing there, from its own place, how wide each is, and how dear a force there is: the farther out on a finger the dearer."""
    P, r, dear = [hand.inside], [np.zeros(len(hand.inside))], [np.full(len(hand.inside), .8)]
    for f, a in angles.items():
        for k, s in enumerate(_spots(places(hand, f, np.asarray(a, float)[None]))):
            P.append(s[0])
            r.append(np.full(len(s[0]), hand.flesh[f][1]))
            dear.append(np.full(len(s[0]), (1 + k / max(len(a) - 1, 1)) * (1.2 if f == "thumb" else 1.0)))
    P, r, dear, long = one.of_thing(np.concatenate(P))[0], np.concatenate(r), np.concatenate(dear), _long(hand)
    d = task.field(P) - r
    on = (d < np.where(r > 0, .15 * r, .02 * long)) & (d > -np.where(r > 0, .8 * r, .15 * long))
    P, r, dear = P[on], r[on], dear[on]
    n = task.field.out(P, .03 * long) if len(P) else P
    return P - r[:, None] * n, n, np.where(r > 0, .6 * r, .06 * long), dear


def effort(task, one, hand, angles: dict) -> tuple:
    """How dearly a hand holds a thing that it has so, by the least forces of its skin, that push and rub, which carry the weight and keep it from tipping to any side: near 0
    for what lies on it or hangs from it, more for what is clamped, and 1 for what would fall. And whether it hangs."""
    from scipy.optimize import nnls

    x, n, wide, dear = _contacts(task, one, hand, angles)
    if len(x) == 0:
        return 1.0, False
    if len(x) > 14:  # as good as all of them
        x, n, wide, dear = (v[np.round(np.linspace(0, len(x) - 1, 14)).astype(int)] for v in (x, n, wide, dear))
    weight = x.mean(0) if task.stays else task.weight
    if task.other is not None:
        c, m = task.other
        x, n, wide, dear = np.concatenate([x, x - 2 * ((x - c) @ m)[:, None] * m]), np.concatenate([n, n - 2 * (n @ m)[:, None] * m]), np.tile(wide, 2), np.tile(dear, 2)
    t = T.unit(np.cross(n, np.where(np.abs(n[:, 2:]) < .8, [[0, 0, 1.0]], [[1.0, 0, 0]])))
    b, far, F, M = np.cross(n, t), .6 * _long(hand), [], []
    for u, v in ((t, b), (b, t)):
        for side in (1, -1):
            for way in (1, -1):
                f = -n + RUBS * way * v
                F.append(f)
                M.append(np.cross(x + side * wide[:, None] * u - weight, f) / far)
    A = np.concatenate([np.concatenate(F).T, np.concatenate(M).T, task.heavy * EFFORT * np.tile(dear, 8)[None]])
    up = -task.down
    push, much = nnls(A, np.r_[up, 0, 0, 0, 0])
    borne = push.reshape(8, -1).sum(0)
    if not task.stays and borne.sum() > 0 and (borne @ x / borne.sum() - task.weight) @ up > HANGS * _long(hand):  # its weight is below what it hangs by: as the hand tips it swings, and bones carry it more than what bends them
        return .75 * float(min(much, 1.2)), True
    side = T.unit(np.cross(up, (1.0, 0, 0) if abs(up[0]) < .8 else (0, 1.0, 0))[None])[0]
    other = np.cross(up, side)
    return .4 * float(min(much, 1.2)) + .15 * float(sum(min(nnls(A, np.r_[up + lean, 0, 0, 0, 0])[1], 1.2) for lean in (.35 * side, -.35 * side, .35 * other, -.35 * other))), False


def _over_opening(task, spots, long: float) -> float:
    """How much of a hand is right over what a cup or a bowl has in it: below it there is the thing's hollow, and its skin only then."""
    under = spots[:, None] + np.linspace(.05, .8, 7)[None, :, None] * long * task.down
    off, deep = task.field(under), task.field.within(under)
    return float(((np.where(off > 0, deep, 0.0) > .12 * long).any(1) & (task.field(spots) > 0)).mean())


def _swung(task, tip) -> tuple:
    """How far the end of a thing is from a place that works, and how much of a tool that is swung it is, a hammer, a ladle: how much nearer its weight is to that place than to that end, 1 there."""
    whole = float(np.linalg.norm(task.field.near - tip, axis=1).max())
    return whole, max(1 - 2 * float(np.linalg.norm(task.weight - tip)) / max(whole, 1e-9), 0.0)


def swings(task) -> float:
    """How much of a tool that is swung a thing is, by the places of it that are put somewhere."""
    return 0.0 if task.tips is None else min(2 * float(np.mean([_swung(task, tip)[1] for tip in task.tips])), 1.0)


def _dear(task, one, hand, angles: dict, idle: bool = True, rim: tuple = (0.0, 0.0), pinch: bool = False) -> float:
    """What a way of having a thing costs besides how it was found: its effort, bones that go through a skin, fingers that touch nothing. `rim`: how much of a cup it is, and how high that ends. `pinch`: it is told to be one."""
    joints = {f: places(hand, f, np.asarray(a, float)[None])[0] for f, a in angles.items()}
    roots = np.stack([j[0] for f, j in joints.items() if f != "thumb"])  # the hand itself is from the wrist to these, and from each of them to the next
    a = np.concatenate([np.zeros_like(roots), roots[:-1], *(j[:-1] for j in joints.values())])
    b = np.concatenate([roots, roots[1:], *(j[1:] for j in joints.values())])
    t = one.of_thing(np.concatenate([a, b]))[0]
    much, hangs = effort(task, one, hand, angles)
    swung = swings(task)  # its weight, far from the hand, is what one wants of it
    cost = (HIDES * _hidden(task, one, hand, angles) if pinch else 0.0) + 2.5 * much * (1 - LIGHT * swung) + 1.5 * float(task.field.through(t[:len(a)], t[len(a):]).sum()) + 6 * float(np.maximum(.8 * _thick(hand) - task.field(one.of_thing(roots[None])), 0.0).sum()) / _long(hand)
    for f, j in joints.items():
        spots, thick = one.of_thing(np.concatenate(_spots(j[None]), 1)), hand.flesh[f][1]
        off = task.field(spots)
        far = float((off if idle else off[:, -len(ALONG[1]):]).min()) - thick  # of a usual hold its last bone, that one sees run on beside the thing
        cost += (IDLE if idle else HANGS_BY)[f == "thumb"] * min(max(far, 0.0) / (.3 * thick), 1.0)
        if not task.told and rim[0]:
            cost += OVER_RIM * rim[0] * min(max(float((spots[0] @ -task.down).max()) + thick - rim[1], 0.0) / (.2 * _long(hand)), 1.0)
        if not task.told and not (hangs and f != "thumb"):
            within = np.where(off > 0, task.field.within(spots), -np.inf)[0] / thick
            cost += IN_IT[f == "thumb"] * float(np.clip(within, 0.0, 1.0).max())
            deep = np.clip(within + LOWER, 0.0, 1.0)
            if (in_it := deep > .3).any():
                p, far_ = spots[0][in_it], 3 * _long(hand) * task.down * (-1 if task.stays else 1)
                cost += IN_CUP * float((deep[in_it] * (task.field.through(p, p + far_) & ~task.field.through(p, p - far_))).max())
    if not idle and not task.stays:
        cost += OVER_CUP * min(3 * _over_opening(task, one.of_thing(np.concatenate([hand.inside, *(np.concatenate(_spots(j[None]), 1)[0] for j in joints.values())]))[0], _long(hand)), 1.0)
    if task.beside is not None:
        _, wide, deep = cleared(task, one, hand, {f: np.asarray(a, float)[None] for f, a in angles.items()})
        takes = task.what is not None and task.what[usual.FOR.index("take")] > .3  # and what is beside is somebody's hand
        cost += float(sum(OPENED[f == "thumb"] * (1.0 if idle else .3) * w[0] for f, w in wide.items()) + (12 if idle or takes else 3) * deep[0] / _long(hand))
        if not (idle or takes):  # fingers may be in a table a little for the moment until they lift the thing, the hand itself not
            cost += 9 * float(_deep(task.beside, one, hand.inside)[0]) / _long(hand)
    return cost


def _tried(task, hand, ways, turned, free, best_yet=np.inf) -> list:
    """The best way of having a thing for each of some turns of the hand, as vectors: `[(a cost, a row, {finger: angles}, the turn)]`. Some turns at a time, beside each other."""
    some = [turned[i:i + AT_ONCE] for i in range(0, len(turned), AT_ONCE)]
    if len(some) == 1:
        return _tried_these(task, hand, ways, turned, free, best_yet)
    from concurrent.futures import ThreadPoolExecutor  # with `queue`, whose name a script's own module may have

    with ThreadPoolExecutor(min(len(some), os.cpu_count() or 1)) as pool:
        return [g for got in pool.map(lambda t: _tried_these(task, hand, ways, t, free, best_yet), some) for g in got]


def _tried_these(task, hand, ways, turned, free, best_yet) -> list:
    own = TURNED * (turned ** 2 * ROLLS).sum(1) / max(free, 1e-9)
    turned, own = turned[near := own < best_yet + ALMOST], own[near]
    if not len(turned):
        return []
    a = np.linalg.norm(turned, axis=1)
    Ls = T.from_axis(turned / np.maximum(a, 1e-12)[:, None] + (a < 1e-12)[:, None] * (1.0, 0, 0), a)
    long, got = _long(hand), [[] for _ in Ls]
    if task.elbow is not None:
        bend = np.maximum(np.arccos(np.clip(-T.unit(np.einsum("j,njk->nk", task.elbow, Ls))[:, 0], -1, 1)) - .9, 0.0)
        own = own + BENT * bend ** 2
    whose = lambda one: int(np.abs(Ls - one.L).sum((1, 2)).argmin())  # noqa: E731
    if "pinch" in ways and {"thumb", "index"} <= set(hand.bones):
        for cost, one, angles in _pinches(task, hand, Ls):
            got[whose(one)].append((.25 + .5 * cost, one, angles))
    if "palm" in ways:
        rows, flat = _in_palm(task, hand, Ls), {f: row("flat", f, hand) for f in hand.bones if f != "thumb"}
        hung, hooks = _hung(task, hand, Ls)
        many, rows, hooks = len(rows), rows.with_(hung), np.r_[np.zeros(len(rows)), hooks]
        angles, touch = _round(task, rows, hand, {f: a + hooks[:, None] * (row("fist", f, hand) - a) for f, a in flat.items()})
        arm = task.arm(rows.L)
        deep = _deep(task.field, rows, hand.inside, -.02 * long) + _deep(task.beside, rows, hand.inside) + sum(_deep(x, rows, arm, THICK * long) for x in (task.field, task.beside))
        cost = .5 - .12 * np.minimum(touch, ENOUGH) - .01 * touch + 6 * deep / long + task.away * np.maximum(np.linalg.norm(rows.at - hand.grip("palm", None), axis=1) / long - .3, 0.0)
        order, of = np.argsort(cost, kind="stable"), np.abs(rows.L[:, None] - Ls).sum((2, 3)).argmin(1)
        for k in range(len(Ls)):
            mine = order[of[order] == k]
            for i in dict.fromkeys([*mine[mine < many][:4], (k + 1) * many // len(Ls) - 1, *mine[mine >= many][:4]]):  # the one with its weight over the palm among them
                got[k].append((float(cost[i]), rows[[i]], {f: a[i] for f, a in angles.items()}))
    if task.reach is not None:  # it is no hold where the arm doesn't come
        shoulder, much = np.asarray(task.reach[:3]), task.reach[3]
        for k, L in enumerate(Ls):
            got[k] = [(cost + arms.OUT_OF_REACH * max(float(np.linalg.norm(task.at - one.at[0] @ L.T - shoulder)) - much, 0.0) / long, one, angles) for cost, one, angles in got[k]]
    if task.later is not None:
        for k, L in enumerate(Ls):
            if got[k]:
                got[k] = [(cost + more, one, angles) for (cost, one, angles), more in zip(got[k], arms.cost(task.later, long, np.concatenate([one.at for _, one, _ in got[k]]), np.repeat(L[None], len(got[k]), 0)))]
    every = sorted(((cost + own[k], k, one, angles) for k, rows in enumerate(got) for cost, one, angles in rows), key=lambda g: g[0])
    best: dict = {}
    for cost, k, one, angles in every:  # what it costs besides is not nothing, so what is dear already needs no closer look
        if cost + AT_LEAST > min([best_yet, *(g[0] for g in best.values())]) + ALMOST:
            break
        cost += _dear(task, one, hand, angles, pinch=ways == ("pinch",))
        if k not in best or cost < best[k][0]:
            best[k] = cost, one, angles, turned[k]
    return list(best.values())


def _toward(u, shares, twists) -> np.ndarray:
    """Turns of a hand toward having its palm look the way `u`, some of the way, and round that, as vectors."""
    axis, angle = np.cross((0, 0, 1.0), u), float(np.arccos(np.clip(u[2], -1, 1)))
    axis = axis / np.linalg.norm(axis) if np.linalg.norm(axis) > 1e-6 else np.array([1.0, 0, 0])
    share, twist = (v.ravel() for v in np.meshgrid(shares, twists, indexing="ij"))
    q = T.to_quat(T.from_axis(np.tile(axis, (len(share), 1)), share * angle) @ T.from_axis(np.tile((0, 0, 1.0), (len(share), 1)), twist))
    sine = np.linalg.norm(q[:, 1:], axis=1)
    return q[:, 1:] / np.maximum(sine, 1e-9)[:, None] * 2 * np.arctan2(sine, q[:, 0])[:, None]


def _sides(task, hand) -> np.ndarray:
    """Turns of a hand that are worth a try whatever it is turned to: its palm under a thing, and over what that lies on or stands against, from where it comes to it."""
    under = _toward(-task.down, (.7, 1.0), (-.8, 0.0, .8))
    if task.beside is None:
        return under
    return np.concatenate([under, _toward(-task.beside.out(task.weight[None], .05 * _long(hand))[0], (.5, .75, 1.0), (-1.6, -.8, 0.0, .8, 1.6))])


def _as_usual(task, hand, ways, free: float) -> tuple | None:
    """The best of the usual holds that fit a thing (`usual.py`), as `_tried` gives it: easy for the arm there and wherever that goes with it, or, where a pose says how the hand is turned, near that."""
    long, at_ease, up = _long(hand), task.later is not None and free == 1.0, -task.down
    top = float((task.field.near @ up).max()) if len(task.field.near) else 0.0  # of a cup its rim: one has it by its side, and not from above, however well that holds it
    opens = 0.0 if task.stays or not task.field.round else _over_opening(task, (task.weight + (top + .05 * long - task.weight @ up) * up)[None], long)
    flat = np.concatenate([hand.inside, (hand.knuckles - hand.wrist) @ hand.frame + long * np.array([(.25, 0.0, .1), (.5, 0.0, .2), (.7, 0.0, .3)])])

    def turned(rows, rough=False):
        more = arms.cost(task.later, long, rows.at, rows.L, not rough, arms.ROUND_TO[::3] if rough else arms.ROUND_TO)
        if task.leaves is not None:
            fingers = rows.of_thing(np.array([[(1.3 * long, 0.0, .4 * long)]]))
            more = more + LEAVES * np.maximum(1.0 - np.linalg.norm(fingers - task.leaves, axis=2).min(1) / long, 0.0)
        for tip in () if task.tips is None else task.tips:
            way = rows.at + tip @ rows.L - (.8 * long, 0.0, .2 * long)
            off = np.linalg.norm(way, axis=1)
            more = more + WORKS * np.maximum(.35 - way @ (.7, .7 * usual._thumb_side(hand), 0.0) / np.maximum(off, 1e-9), 0.0) * np.minimum(off / long, 1.0) / len(task.tips)
            whole, swung = _swung(task, tip)
            more = more + FAR_END * swung * np.maximum(1 - off / (.8 * whole), 0.0) / len(task.tips)
        if opens:
            more = more + LID * opens * np.clip((rows.of_thing(np.broadcast_to(flat, (len(rows), *flat.shape))) @ up - top) / (.15 * long), 0.0, 1.0).mean(1)
        if at_ease:
            return more
        v = _vector(rows.L)
        more = more + TURNED * (v ** 2 * ROLLS).sum(1) / max(free, 1e-9)
        if task.elbow is not None:
            more += BENT * np.maximum(np.arccos(np.clip(-T.unit(np.einsum("j,njk->nk", task.elbow, rows.L))[:, 0], -1, 1)) - .9, 0.0) ** 2
        if task.reach is not None:
            more += arms.OUT_OF_REACH * np.maximum(np.linalg.norm(task.at - np.einsum("nj,nkj->nk", rows.at, rows.L) - np.asarray(task.reach[:3]), axis=1) - task.reach[3], 0.0) / long
        return more

    got = [(cost + _dear(task, one, hand, angles, idle=False, rim=(opens, top), pinch=ways == ("pinch",)), one, angles, cost, None, None) for cost, one, angles in usual.fitted(task, hand, ways, turned, task.what)[:RECKONED]]
    if got and swings(task) > .1:  # and along its handle, from how people have those of other lengths to the end of this one
        tip = task.tips.mean(0)
        way = np.linalg.svd(task.field.near - task.field.near.mean(0), full_matrices=False)[2][0]
        way = way if (task.field.near.mean(0) - tip) @ way > 0 else -way
        end = float((task.field.near @ way).max()) - END * long
        takes = task.later.which == task.later.which.min() if task.slides and at_ease else None
        for _, one, angles, cost, *_ in sorted(got, key=lambda g: g[0])[:3]:
            fits, first = cost - float(turned(one)[0]), end - float(one.of_thing(np.array([[(.8 * long, 0.0, .2 * long)]]))[0, 0] @ way)
            along = np.linspace(0, first, max(int(first / (.15 * long)), 0) + 2) if first > 0 else ()
            for by in along[1:]:
                there = Rows(one.at - by * way @ one.L, one.L)
                easy = float(turned(there)[0])
                got.append((fits + easy + _dear(task, there, hand, angles, idle=False, rim=(opens, top), pinch=ways == ("pinch",)), there, angles, fits + easy, easy, None))
            if len(along) and takes is not None and not takes.all():  # taken where it is at hand, and slid through the hand to its end on the way to where it works
                from_ = Rows(one.at - along[:, None] * way @ one.L[0], one.L.repeat(len(along), 0))
                costs = np.maximum(arms.cost(task.later[takes], long, from_.at, from_.L), arms.cost(task.later[~takes], long, there.at, there.L)[0]) + SLIDES[0] + SLIDES[1] * (first - along) / long
                k = int(costs[:-1].argmin())
                easy += float(costs[k]) - float(arms.cost(task.later, long, there.at, there.L)[0])
                got.append((fits + easy + _dear(task, there, hand, angles, idle=False, rim=(opens, top), pinch=ways == ("pinch",)), there, angles, fits + easy, easy, (first - along[k]) * way @ one.L[0]))
    if not got:
        return None
    cost, one, angles, fits, arm, slid = min(got, key=lambda g: g[0])
    arm = float(turned(one)[0]) if arm is None else arm
    return None if fits - arm > USUAL[0] or cost - arm > USUAL[1] else (cost, one, angles, _vector(one.L)[0], slid)


def _vector(L) -> np.ndarray:
    """Turns as vectors."""
    q = T.to_quat(L)
    q = q * np.where(q[:, :1] < 0, -1.0, 1.0)
    sine = np.linalg.norm(q[:, 1:], axis=1)
    return q[:, 1:] / np.maximum(sine, 1e-9)[:, None] * 2 * np.arctan2(sine, q[:, 0])[:, None]


def solved(task, hand, ways=WAYS, free: float = 0.0) -> tuple | None:
    """How a hand holds a thing: `(its place in the hand, {finger: angles}, the turn of the hand that this takes, as a vector in its own frame, what it costs, its fingers as what lies beside the thing leaves them, and how much farther along the thing is in the hand as it is taken)`. The hand is turned as
    little as helps, `free` to: 0 not at all, 1 as far as a wrist goes. None where nothing of the thing is at hand."""
    if free and (got := _as_usual(task, hand, ways, free)) is not None:
        cost, one, angles, v, slid = got
        return one.at[0], angles, v, cost, clear_of(task, one, hand, angles), slid
    best = _tried(task, hand, ways, np.zeros((1, 3)), 1.0)
    if free:
        some = np.concatenate([.7 * WAYS_ROUND, 1.4 * WAYS_ROUND[[0, 3]], _sides(task, hand)])
        least = lambda: min((g[0] for g in best), default=np.inf)  # noqa: E731
        best += _tried(task, hand, ways, some[:len(WAYS_ROUND)], free, least())
        best += _tried(task, hand, ways, some[len(WAYS_ROUND):], free, least())
        for step, many in ((.35, 2), (.17, 1)):
            about = []
            for g in sorted(best, key=lambda g: g[0]):
                if len(about) < many and all(np.linalg.norm(g[3] - v) > .5 for v in about):
                    about.append(g[3])
            best += _tried(task, hand, ways, np.concatenate([v + step * WAYS_ROUND[:6] for v in about]), free, least()) if about else []
    if not best:
        return None
    cost, one, angles, v = min(best, key=lambda g: g[0])
    _by_neighbours(task, one, hand, angles)
    return one.at[0], angles, v, cost, clear_of(task, one, hand, angles), None


def found(hand, ways, tris, at, still: bool | str, elbow, weight, down, heavy: float, away: float, beside, free: float, reach=None, flat=(), later=None, stays: bool = False, other=None, what=None, leaves=None, tips=None, slides=False) -> tuple | None:
    """How a hand has a thing by its triangles, `weight` and what lies `beside` it in the hand's own frame, about the place that is to be `at` in the hand (None: in its palm): the
    new place, the fingers' joints and the hand's own turn, and how it comes on it from above first (`comes_on`). `still`: the hand is not on it, and only its fingers go there; "kept", they do and the thing stays where it is in the hand. `flat`: how much of which drawings a hand is held in that
    it only lies on; what would fall from it is held. `reach`: where its shoulder is and how long its arm. `later`: where the hand brings it, from its place. `later`, `stays`, `other`, `what`, `leaves`, `tips`, `slides`: as a `Task` has them."""
    long, palm = _long(hand), hand.grip("palm", None)  # of a limb of its own too
    start = np.asarray(at, float) if at is not None else palm
    off = skin.nearest(tris, palm - start) - (palm - start)
    off = off[np.linalg.norm(off, axis=1).argmin()]
    if not flat and still != "kept" and (np.linalg.norm(off) > 1.2 * long or "palm" in ways and np.linalg.norm(off[:2]) > .4 * long):  # past what is larger than a hand, or in pieces: to the side of it that the palm comes from
        if still:
            return None
        c = palm - start
        c = c - np.array([0, 0, 1.0]) * np.clip(c[2] - tris[..., 2].min(), 0.0, None)
        near = skin.nearest(tris, c)
        far = np.linalg.norm(near - c, axis=1) + (0.0 if elbow is None else np.linalg.norm(near - (np.asarray(elbow) - start), axis=1))
        start = palm - near[far.argmin()]
    middle, nothing = palm - start, (0.0, 0.0, 0.0)
    field = lambda t: skin.Field(t - middle, nothing, 3.2 * long, seen_from=None if t is tris else -down)  # noqa: E731
    near = None if beside is None or flat else field(beside)
    task = Task(field(tris), start + middle, weight - middle, down, elbow, near if near is not None and len(near.near) else None, heavy, away > .15, away,
                None if reach is None or at is None else (*(np.asarray(reach[:3]) - at + start), reach[3]),
                None if later is None else later.about(middle), what, None if tips is None else tips - middle, None if leaves is None else leaves - middle, stays, None if other is None else (other[0] - middle, other[1]), slides)
    if flat:
        if (on_it := lies(task, hand, {f: sum(v * row(d, f, hand) for d, v in flat) for f in hand.bones})) is not None:
            return on_it - middle, {}, nothing, None
        free = max(free, HELD_SO)
    if still:
        return start, round_it(task, hand), nothing, None
    got = wrapped(task, hand) if hand.wraps else solved(task, hand, ways, free)
    if (got := got or solved(task, hand)) is None:
        return None
    turn = np.asarray(got[2], float)
    much = float(np.linalg.norm(turn))
    L = T.from_axis(turn[None] / max(much, 1e-12) if much > 1e-12 else np.array([[1.0, 0, 0]]), np.array([much]))[0]
    slid = got[5]
    takes = Rows((np.asarray(got[0], float) + (0.0 if slid is None else slid))[None], L[None])
    comes = None if ways == ("pinch",) or hand.wraps else comes_on(task, takes, hand, got[1])
    if slid is not None:
        comes = (slid, clear_of(task, takes, hand, got[1])) if comes is None else (slid + comes[0], comes[1])
    return got[0] - middle @ L, got[1], tuple(turn.tolist()), comes


def clear_of(task, one, hand, angles: dict) -> dict:
    """The angles of one row, clear of what lies beside the thing (`cleared`)."""
    return angles if task.beside is None else {f: a[0] for f, a in cleared(task, one, hand, {f: np.asarray(a, float)[None] for f, a in angles.items()})[0].items()}


def round_it(task, hand) -> dict:
    """The fingers alone, closed on a thing that stays where it is."""
    rows = Rows(task.at[None], np.eye(3)[None])
    angles = {f: a[0] for f, a in _round(task, rows, hand, {f: row("flat", f, hand) for f in hand.bones if f != "thumb"})[0].items()}
    _by_neighbours(task, rows, hand, angles)
    return angles


def _by_neighbours(task, one, hand, angles: dict) -> None:
    """Fingers that pass the thing by go as far as their neighbours."""
    touches = lambda f: (closes(task, one, hand, f, angles[f], angles[f])[1] < .15 * hand.flesh[f][1]).any()  # noqa: E731
    others = [f for f in angles if f != "thumb"]
    meets = [f for f in others if touches(f)]
    for f in others:
        if f not in meets:
            to = np.mean([shared(angles[g], f, hand) for g in meets], 0) if meets else MEETS_NONE * row("fist", f, hand)
            angles[f] = closes(task, one, hand, f, np.minimum(row("flat", f, hand), to), to)[0][0]


def wrapped(task, hand) -> tuple | None:
    """The same of one finger that goes round a thing to whatever side is best, the tip of a trunk: its joints' angles are of two ways each, first all of the one and then
    all of the other."""
    f, = hand.bones
    best = None
    for angle in np.arange(8) * np.pi / 4:
        one = hand.beside(angle)
        R = hand.frame.T @ one.frame
        if (got := solved(task.leant(R), one, ("palm",))) is None:
            continue
        at, angles, _, cost, *_ = got
        cost += .1 * (1 - np.cos(angle))
        if best is None or cost < best[0] - 1e-9:
            best = cost, R @ at, {f: np.r_[np.cos(angle) * angles[f], np.sin(angle) * angles[f]]}
    return None if best is None else (best[1], best[2], np.zeros(3), best[0], best[2], None)
