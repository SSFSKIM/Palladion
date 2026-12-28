"""What a body does for its hands, its feet and its eyes: where hips, chest and shoulders are of somebody whose hands and feet are at places and
work there.

**A body is in balance.** What its hands push against pushes back, what they lift weighs, and all of that together with the body's own weight comes
to the ground at one place, which lies under its feet. So who pushes hard leans into it with a foot far behind, who pulls sits back into the rope, who lifts
has the thing close and his hips over his heels, and nobody has to say so. Among all ways to stand that are in balance and in which the hands get where they are to be,
this is the one that is least trouble (`answers`): the back stays out of the way of the force, knees and elbows stay out of their last tenth, and
what is left is shared between arm, chest and hips as people share it (`people.REACHES`, `people.LOOKS`).

**It is a body in space**, for drawn and solid figures alike, and knows nothing of either: `Body` is some lengths and weights, `Told` what is said at each of some moments, and what comes out are
turns and places in the body's own ways, forward, to its left, up. A drawing shows of that what is seen from its side (`answering`).

Everything here is worked out while a script is built, in numbers, many moments at once."""

from __future__ import annotations

import math
from dataclasses import dataclass, fields, replace

import numpy as np

#: The parts of a body, by their share of its weight, and how far down from its upper joint the middle of each is, as a share of its length (de Leva 1996, women and men, the mean).
WEIGHS = {"head": .068, "upper trunk": .235, "lower trunk": .195, "upper arm": .0263, "forearm": .015, "hand": .0058, "thigh": .1447, "shin": .0457, "foot": .0133}
MIDDLES = {"upper arm": .576, "forearm": .456, "thigh": .385, "shin": .442}
#: What the answer is made of, in this order: the hips' way (legs), turn, nod and tilt; the chest's on the hips; each shoulder's way forward and up (arms), the left one first; and each foot's way over the ground (legs).
WAYS = ("hips f", "hips l", "hips z", "hips yaw", "hips nod", "hips tilt", "chest yaw", "chest nod", "chest tilt", "left shoulder f", "left shoulder z", "right shoulder f", "right shoulder z",
        "left foot f", "left foot l", "right foot f", "right foot l")
#: How dear each of them is, as the square of so much, by itself.
DEAR = np.array([.70, 1.0, .85, .45, .30, 1.1, .13, .40, .9, 1.2, 1.2, 1.2, 1.2, .30, .8, .30, .8])
#: How far each goes at the most, and how dear it is to have it farther.
AT_MOST = np.array([2.0, 2.0, 1.0, .55, 1.8, .5, .85, .9, .5, .13, .10, .13, .10, 9.0, 9.0, 9.0, 9.0]), np.array([0.0, 0.0, 0.0, 9.0, 4.0, 6.0, 8.0, 4.0, 6.0, 12.0, 12.0, 12.0, 12.0, 0.0, 0.0, 0.0, 0.0])
#: From what share of its length on an arm would rather not go further, and how dear that is; the same of a leg, that carries and that only stands there.
ARM, LEG = (.90, 9.0), (.965, 14.0)
#: How much of that counts of a leg whose foot is in the air.
IN_AIR = .3
#: How much longer a leg is that stands behind him on its ball, by how far that is from the ankle.
TIPS = .5
#: How near to its shoulder a hand is that works, at which bend of the elbow, by share of the arm: pushing and pulling. And how dear it is to be elsewhere, for the whole of a force.
WORKS_AT, FOR_WORK = {"push": .80, "pull": .96}, 1.4
#: How much dearer that is where something heavy hangs on the arms: these are ropes then, and the legs lift.
HANGS_ON = 2.2
#: How much dearer a shoulder's way is whose arm hangs.
HANGING = 5.0
#: How dear it is to have what is to lie on something a leg off it.
LIES = 14.0
#: How dear it is to have a knee or an end of a foot a leg inside what one works against, and how far before it they keep.
OUTSIDE = 7.0, .07
#: And how dear it is to be turned round there, by a radian.
SQUARE = 1.2
#: How dear it is to have a hand at work behind the chest, for each length of the arm.
BEHIND = 5.0
#: How dear it is to have what the hands do bend the back: about the hips, the chest and the shoulders, by the body's weight times its leg.
BENDS = 1.5, 1.7, 1.1
#: How much of that counts under a load; and how far, in radians, a chest bends back on the hips and a body leans back, and how dear more of it is.
BOWS_UNDER, BACK = .12, (.10, .20, 3.0)
#: Who works against something that stands before or behind him is one line from the foot that he pushes off from to his shoulders: how dear it is to be bent at the hips, and how much of the legs' slant the back has; and
#: how far apart, in legs, his feet are then for the whole of a force, one before the other.
LINE, APART = (.55, .85), (.62, .9)
#: How far apart he sets his feet at the most, one before the other: in any case, and how much farther against a push or a pull.
FARTHEST = .40, .55
#: How dear it is where the weight comes down beyond the feet, a leg off, and how dear away from where one stands easily.
FALLS, EASY = 26.0, .55
#: How far under the soles' edge the weight stays, in legs, and how wide a sole is to each side.
INSIDE, WIDE = .02, .05
#: The hardest that somebody pushes, by the body's weight, where nothing else is said than 1.
HARDEST = .75


@dataclass(frozen=True)
class Body:
    """A body in its own ways, forward, to its left and up, as it stands at rest: places from the ground between its feet. All that there are two of is left first. `arms` is empty of one that has none."""

    hips: np.ndarray
    chest: np.ndarray  #: where the back bends that carries the shoulders
    neck: np.ndarray
    head: np.ndarray  #: about the middle of the head
    shoulders: np.ndarray  #: 2 x 3
    sockets: np.ndarray  #: of the legs, 2 x 3
    ankles: np.ndarray  #: 2 x 3
    hands: np.ndarray  #: 2 x 3
    arm: tuple[float, float]  #: upper arm and forearm
    leg: tuple[float, float]  #: thigh and shin
    sole: tuple[float, float, float]  #: the ankle's height, from under it back to the heel and forward to the ball
    has_arms: bool = True

    @property
    def L(self) -> float:
        return sum(self.leg)

    @property
    def A(self) -> float:
        return sum(self.arm)


@dataclass
class Told:
    """What is said at each of `n` moments, one row each. Where nothing is said it is as the body stands at rest."""

    n: int
    hands: np.ndarray  #: n x 2 x 3, where they are put
    on: np.ndarray  #: n x 2, how much they are put there, 0 to 1
    force: np.ndarray  #: n x 2 x 3, with what force each works at what it is on, by the body's weight
    hang: np.ndarray  #: n x 2 x 3, of hands that aren't put anywhere: from the shoulder, in the chest's ways
    arm: np.ndarray  #: n x 2, how long each arm is, against its own length
    feet: np.ndarray  #: n x 2 x 3, the ankles
    turned: np.ndarray  #: n x 2, how far each foot is turned
    bears: np.ndarray  #: n x 2, by how much each stands on the ground
    steps: np.ndarray  #: n x 2, by how much each may go elsewhere
    look: np.ndarray  #: n x 2, how far the head is turned to its left from where the feet are, and up
    wants: np.ndarray  #: n x len(WAYS), where each way would rather be
    held: np.ndarray  #: n x len(WAYS), whether that is said and stays
    leans: np.ndarray  #: n x 2, where the weight would rather come down, from between the feet, by legs
    dear: np.ndarray  #: n, how much less than usual the body goes along: 1 usual
    going: np.ndarray  #: n x 3, how the middle of its weight gathers speed, by how what falls does (`moving`)
    pins: np.ndarray  #: n x len(WAYS), how dear it is besides to be elsewhere than `keeps`: of what is said by and by, and of what nobody had time to change
    keeps: np.ndarray  #: n x len(WAYS)
    presses: np.ndarray  #: n x 2, where on the ground it still presses, by itself
    still: np.ndarray  #: n, by how much it has to be there
    caught: np.ndarray  #: n, how far beyond the feet the weight may come down besides: of who begins out of balance, for nobody is back at once
    rests: np.ndarray  #: n x 2, by how much each of two places of the body itself lies on something
    spots: np.ndarray  #: n x 2 x 3, these, on the body as it stands at rest
    low: np.ndarray  #: n x 2, whether each belongs to the hips and not to the chest
    faces: np.ndarray  #: n x 2 x 3, a place of what each lies on
    outs: np.ndarray  #: n x 2 x 3, and the way out of that
    works: np.ndarray  #: n x 3, with what force it works there, by the body's weight

    @staticmethod
    def of(body: Body, n: int) -> "Told":
        full = lambda v: np.broadcast_to(np.asarray(v, float), (n, *np.shape(v))).copy()  # noqa: E731
        return Told(n, full(body.hands), np.zeros((n, 2)), np.zeros((n, 2, 3)), full(body.hands - body.shoulders), np.ones((n, 2)), full(body.ankles), np.zeros((n, 2)), np.ones((n, 2)),
                    np.zeros((n, 2)), np.zeros((n, 2)), np.zeros((n, len(WAYS))), np.zeros((n, len(WAYS)), bool), np.zeros((n, 2)), np.ones(n), np.zeros((n, 3)), np.zeros((n, len(WAYS))), np.zeros((n, len(WAYS))), np.zeros((n, 2)), np.zeros(n), np.zeros(n),
                    np.zeros((n, 2)), np.zeros((n, 2, 3)), np.zeros((n, 2)), np.zeros((n, 2, 3)), np.zeros((n, 2, 3)), np.zeros((n, 3)))

    def rows(self, which) -> "Told":
        return replace(self, n=int(np.sum(which)) if np.asarray(which).dtype == bool else len(which), **{k: getattr(self, k)[which] for k in _ROWS})

    @staticmethod
    def together(them: "list[Told]") -> "Told":
        """The moments of several in one."""
        return Told(sum(t.n for t in them), **{k: np.concatenate([getattr(t, k) for t in them]) for k in _ROWS})


_ROWS = ("hands", "on", "force", "hang", "arm", "feet", "turned", "bears", "steps", "look", "wants", "held", "leans", "dear", "going", "pins", "keeps", "presses", "still", "caught", "rests", "spots", "low", "faces", "outs", "works")


def _rolled(yaw, nod, tilt) -> np.ndarray:
    """The turn that has first the tilt, to its left, then the nod, forward, then the way round to its left."""
    (a, b), (c, d), (e, f) = ((np.cos(v), np.sin(v)) for v in (yaw, nod, tilt))
    o, i = np.zeros_like(a), np.ones_like(a)
    Z = np.stack([np.stack([a, -b, o], -1), np.stack([b, a, o], -1), np.stack([o, o, i], -1)], -2)
    N = np.stack([np.stack([c, o, d], -1), np.stack([o, i, o], -1), np.stack([-d, o, c], -1)], -2)
    T = np.stack([np.stack([i, o, o], -1), np.stack([o, e, f], -1), np.stack([o, -f, e], -1)], -2)
    return Z @ N @ T


@dataclass
class Bearing:
    """How a body stands at each of some moments."""

    x: np.ndarray  #: by `WAYS`
    hips: np.ndarray
    chest: np.ndarray
    neck: np.ndarray
    head: np.ndarray
    shoulders: np.ndarray
    sockets: np.ndarray
    hands: np.ndarray
    feet: np.ndarray
    knees: np.ndarray
    elbows: np.ndarray
    middle: np.ndarray  #: of all its weight
    comes_down: np.ndarray  #: where on the ground that and what its hands do comes to
    turns: tuple[np.ndarray, np.ndarray]  #: hips and chest
    reaches: np.ndarray | None = None  #: where the hands are to be, as far off as that is
    spots: np.ndarray | None = None  #: what of the body itself lies on something
    cost: np.ndarray | None = None  #: how much trouble it is

    def rows(self, which) -> "Bearing":
        return Bearing(**{f.name: tuple(v[which] for v in got) if isinstance(got := getattr(self, f.name), tuple) else None if got is None else got[which] for f in fields(self)})


def stands(body: Body, told: Told, x: np.ndarray) -> Bearing:
    """The places that the ways `x` come to."""
    L, A, n = body.L, body.A, len(x)
    H = body.hips + L * x[:, 0:3]
    Rh = _rolled(x[:, 3], x[:, 4], x[:, 5])
    Rc = Rh @ _rolled(x[:, 6], x[:, 7], x[:, 8])
    along = lambda R, v: np.einsum("nij,...j->n...i", R, v)  # noqa: E731
    C = H + along(Rh, body.chest - body.hips)
    N, top = C + along(Rc, body.neck - body.chest), C + along(Rc, body.head - body.chest)
    by = np.stack([np.stack([x[:, 9], 0 * x[:, 9], x[:, 10]], -1), np.stack([x[:, 11], 0 * x[:, 9], x[:, 12]], -1)], 1) * A
    S = C[:, None] + along(Rc, body.shoulders - body.chest) + np.einsum("nij,nkj->nki", Rc, by)
    J = H[:, None] + along(Rh, body.sockets - body.hips)
    F = told.feet.copy()
    F[:, 0, :2] += L * x[:, 13:15]
    F[:, 1, :2] += L * x[:, 15:17]
    free = S + np.einsum("nij,nkj->nki", _rolled(x[:, 3] + x[:, 6], .1 * (x[:, 4] + x[:, 7]), .1 * (x[:, 5] + x[:, 8])), told.hang)  # an arm that hangs hangs down
    P = free + told.on[..., None] * (told.hands - free)
    # A hand is no further from its shoulder than the arm is long.
    off = P - S
    far = np.linalg.norm(off, axis=-1, keepdims=True) + 1e-9
    P_ = S + off * np.minimum(1.0, .995 * A * told.arm[..., None] / far)
    knee = _between(J, F, body.leg, Rh[:, :, 0])
    elbow = _between(S, P_, body.arm, -.5 * Rc[:, :, 0] - np.array([0.0, 0.0, 1.0]))
    m = WEIGHS
    mid = lambda a, b, k: a + k * (b - a)  # noqa: E731
    parts = [(m["head"], top[:, None]), (m["upper trunk"], mid(C, N, .45)[:, None]), (m["lower trunk"], mid(H, C, .5)[:, None]), (m["thigh"], mid(J, knee, MIDDLES["thigh"])), (m["shin"], mid(knee, F, MIDDLES["shin"])), (m["foot"], F)]
    if body.has_arms:
        parts += [(m["upper arm"], mid(S, elbow, MIDDLES["upper arm"])), (m["forearm"], mid(elbow, P_, MIDDLES["forearm"])), (m["hand"], P_)]
    whole = sum(w * p.shape[1] for w, p in parts)
    com = sum(w * p.sum(1) for w, p in parts) / whole
    spots = np.where(told.low[..., None] > 0, H[:, None] + np.einsum("nij,nkj->nki", Rh, told.spots - body.hips), C[:, None] + np.einsum("nij,nkj->nki", Rc, told.spots - body.chest)) if told.rests.any() else None
    out = Bearing(x, H, C, N, top, S, J, P_, F, knee, elbow, com, com[:, :2], (Rh, Rc), reaches=P, spots=spots)
    out.comes_down = comes_down(told, out)
    return out


def comes_down(told: Told, b: Bearing) -> np.ndarray:
    """Where the weight comes down: about there what the hands are given back, the weight and what it takes to have that gather speed have no turn left."""
    back = -told.force * (told.on > .5)[..., None]
    heavy, z = 1.0 + told.going[:, 2:], b.hands[..., 2:3]
    down = b.middle[:, :2] * heavy - b.middle[:, 2:] * told.going[:, :2] - (b.hands[..., :2] * back[..., 2:3]).sum(1) + (z * back[..., :2]).sum(1)
    up = back[..., 2].sum(1)
    if b.spots is not None:
        shares, leant = _shares(told), -told.works
        at = (b.spots * shares[..., None]).sum(1)
        down, up = down + at[:, 2:] * leant[:, :2] - at[:, :2] * leant[:, 2:], up + leant[:, 2]
    return down / np.maximum(heavy - up[:, None], .25)


def _shares(told: Told) -> np.ndarray:
    """What of the force of what lies on something each of its places has."""
    return told.rests / np.maximum(told.rests.sum(1, keepdims=True), 1e-9)


def _between(a, b, longs, way) -> np.ndarray:
    """Where the joint is between two bones that lead from `a` to `b`, out to the side `way`."""
    d = b - a
    far = np.linalg.norm(d, axis=-1, keepdims=True) + 1e-9
    u = d / far
    l1, l2 = longs
    k = np.minimum(1.0, (l1 + l2) / far)  # stretched, it is on the line
    near = np.minimum(far, .9999 * (l1 + l2))
    s = (l1 * l1 - l2 * l2 + near * near) / (2 * near)
    h = np.sqrt(np.maximum(l1 * l1 - s * s, 0.0))
    w = way[:, None] if way.ndim == 2 else way
    w = w - (w * u).sum(-1, keepdims=True) * u
    w = w / (np.linalg.norm(w, axis=-1, keepdims=True) + 1e-9)
    return a + s / k * u + h * w


_ROUND = np.array([(math.cos(a), math.sin(a)) for a in np.arange(16) * math.pi / 8])


def edges(body: Body, told: Told, feet: np.ndarray) -> np.ndarray:
    """How far the soles that bear go each of sixteen ways round, from the body's own middle of the ground."""
    ankle, heel, ball = body.sole
    c, s = np.cos(told.turned), np.sin(told.turned)
    ends = np.stack([np.stack([feet[..., 0] + v * c, feet[..., 1] + v * s], -1) for v in (-heel, ball)], 2)  # n x 2 x 2 x 2
    far = np.einsum("nkej,rj->nkre", ends, _ROUND).max(-1) + WIDE * body.L - 50.0 * body.L * (1.0 - told.bears)[..., None]
    return far.max(1)


def _over(v):
    return np.maximum(v, 0.0)


def beyond(body: Body, told: Told, b: Bearing) -> np.ndarray:
    """How far beyond the edge of the feet that bear the weight comes down."""
    return _over(np.einsum("nj,rj->nr", b.comes_down, _ROUND) - edges(body, told, b.feet)).max(1) * (told.bears.max(1) > .5)


def trouble(body: Body, told: Told, b: Bearing, long: np.ndarray) -> np.ndarray:
    """All that is dear of standing so, one row a moment, to be squared and added."""
    x, L, A = b.x, body.L, body.A
    n = told.n
    strong = np.linalg.norm(told.force, axis=-1) * told.on  # n x 2
    effort = strong.sum(1) + np.linalg.norm(told.works, axis=1)
    pressed = (told.force * told.on[..., None]).sum(1) + told.works
    own = x - told.wants
    own[:, :2] -= (x[:, 13:15] + x[:, 15:17]) / 2  # the hips are at home between the feet, wherever these go
    out = [DEAR * np.sqrt(told.dear)[:, None] * own, told.pins * (x - told.keeps), AT_MOST[1] * _over(np.abs(x - told.wants) - AT_MOST[0])]
    # Arms: not all the way out, and where they work best.
    if body.has_arms:
        far = np.linalg.norm(b.reaches - b.shoulders, axis=-1) / (A * told.arm)
        out.append(told.on * ARM[1] * _over(far - ARM[0]) / (1.0 + _over(far - ARM[0])))  # nobody goes out of joint for what is out of reach
        away = told.hands - b.shoulders
        push = (told.force * away).sum(-1) / (np.linalg.norm(away, axis=-1) + 1e-9)  # how much of it goes away from the shoulder
        best = np.where(push > 0, WORKS_AT["push"], WORKS_AT["pull"])
        weighs = _over(told.force[..., 2]) / HARDEST * (_over(-away[..., 2]) / (np.linalg.norm(away, axis=-1) + 1e-9)) ** 4
        out.append((FOR_WORK * np.sqrt(strong) + HANGS_ON * np.sqrt(weighs)) * (far - best))
        out.append(told.on * 3.0 * _over(.30 - far))
        out.append(HANGING * np.repeat(1.0 - told.on, 2, 1) * (x - told.wants)[:, 9:13])
        out.append(told.on * BEHIND * _over(-np.einsum("ni,nki->nk", b.turns[1][:, :, 0], b.reaches - b.shoulders) / A - .10))
    # Legs: long enough, and one that carries doesn't stand on its last tenth.
    legs = np.linalg.norm(b.feet - b.sockets, axis=-1) / L
    behind = _over(b.sockets[..., 0] - b.feet[..., 0]) / L  # one that is behind comes up on its ball, and is so much the longer
    room = TIPS * body.sole[2] / L * np.minimum(behind / .4, 1.0)
    out.append((IN_AIR + (1.0 - IN_AIR) * told.bears) * LEG[1] * _over(legs - np.maximum(LEG[0], long) - room))
    out.append(2.0 * _over(.45 - legs))
    # The weight, and what the hands do, over the feet.
    stand = told.bears.max(1)
    beyond = _over(np.einsum("nj,rj->nr", b.comes_down, _ROUND) - edges(body, told, b.feet) + INSIDE * L - told.caught[:, None]) / L
    out.append(FALLS / 2.0 * (stand * (1.0 - told.still))[:, None] * beyond)
    out.append(FALLS / 2.0 * told.still[:, None] * (b.comes_down - told.presses) / L)
    whole = told.bears.sum(1, keepdims=True) + 1e-9
    toe = (body.sole[2] - body.sole[1]) / 2
    under = (told.bears[..., None] * (b.feet[..., :2] + toe * np.stack([np.cos(told.turned), np.sin(told.turned)], -1))).sum(1) / whole
    easy = EASY / (1.0 + 6.0 * effort)
    out.append((stand * easy)[:, None] * ((b.comes_down - under) / L - told.leans))
    # What the hands do bends the back about hips and chest and pulls at the shoulders, and what of the body is over these bends it too.
    if body.has_arms:
        back = -told.force * told.on[..., None]
        # Against a push or a pull it stands so that nothing bends it; under a load it bows as far as the arms need that.
        load = np.linalg.norm((told.force * told.on[..., None])[..., :2], axis=-1).sum(1) + np.linalg.norm(told.works[:, :2], axis=1) + BOWS_UNDER * np.abs(told.force[..., 2] * told.on).sum(1)
        m = WEIGHS
        up_c = (m["head"] * b.head + m["upper trunk"] * (b.chest + .45 * (b.neck - b.chest)) + .046 * (b.hands.sum(1) + b.shoulders.sum(1)) / 2) / (m["head"] + m["upper trunk"] + .092)
        up_h = b.chest + .1 * (b.neck - b.chest)
        share = np.sqrt(load / (load + .15))
        leant = None if b.spots is None else -told.works[:, None] * (_shares(told) * (1.0 - told.low))[..., None]
        for at, k, over, w in ((b.hips, BENDS[0], up_h, .59), (b.chest, BENDS[1], up_c, .395)):
            r = b.hands - at[:, None]
            t = np.cross(r, back).sum(1) + np.cross(over - at, np.array([0.0, 0.0, -w]))
            if leant is not None:
                t = t + np.cross(b.spots - at[:, None], leant).sum(1)
            out.append((k * share)[:, None] * t[:, :2] / L)
            out.append((.6 * k * share)[:, None] * t[:, 2:] / L)
        r = b.hands - b.shoulders
        out.append((BENDS[2] * np.cross(r, back) / A).reshape(n, -1))
    if b.spots is not None:  # what lies on something is there, neither off it nor in it
        out.append(LIES * told.rests * ((told.faces - b.spots) * told.outs).sum(-1) / L)
        out.append(SQUARE * told.rests * (x[:, 3] + x[:, 6])[:, None])
    # What he works against stands there: his knees, his toes and his heels are before it.
    foot = np.stack([np.cos(told.turned), np.sin(told.turned), 0 * told.turned], -1)
    knees = np.concatenate([b.knees, b.feet + body.sole[2] * foot, b.feet - body.sole[1] * foot], 1)
    before = []
    if b.spots is not None:
        before += [(told.rests[:, k], told.faces[:, k], -told.outs[:, k]) for k in (0, 1)]
    if body.has_arms and strong.any():
        level = np.linalg.norm(told.force[..., :2], axis=-1)
        push = level * told.on * (((told.hands - b.shoulders)[..., :2] * told.force[..., :2]).sum(-1) > 0)
        before += [(np.minimum(push[:, k] / HARDEST * 3.0, 1.0), told.hands[:, k], np.concatenate([told.force[:, k, :2] / (level[:, k:k + 1] + 1e-9), 0 * level[:, k:k + 1]], 1)) for k in (0, 1)]
    for much, at, into in before:
        out.append(OUTSIDE[0] * much[:, None] * _over(((knees - at[:, None]) * into[:, None]).sum(-1) / L + OUTSIDE[1]))
    aim = np.linalg.norm(pressed[:, :2], axis=1)
    legs_ = (b.hips - np.concatenate([b.comes_down, 0 * b.hips[:, 2:]], 1))
    slant = np.arctan2(legs_[:, 0], np.maximum(legs_[:, 2], .2 * L))
    out.append((LINE[0] * np.sqrt(aim) * stand)[:, None] * (x[:, 4] + x[:, 7] - LINE[1] * slant)[:, None])
    pulls = _over(-pressed[:, 0]) / HARDEST
    out.append((BACK[2] * _over(-x[:, 7] - BACK[0]))[:, None])
    out.append((BACK[2] * _over(-x[:, 4] - x[:, 7] - BACK[1] - .5 * pulls))[:, None])
    # Two feet that are free to step are about as far apart as one stands, and not in one place.
    may = told.steps.max(1)
    apart = b.feet[:, 0] - b.feet[:, 1]
    out.append((may * 2.0 * _over(.22 - np.abs(apart[:, 1]) / L - _over(np.abs(apart[:, 0]) / L - .3)))[:, None])
    out.append((may * 3.0 * _over(np.abs(apart[:, 0]) / L - FARTHEST[0] - FARTHEST[1] * np.minimum(aim / HARDEST / .5, 1.0)))[:, None])
    out.append((may * APART[1] * np.sqrt(aim) * _over(APART[0] * np.minimum(aim / HARDEST, 1.2) - np.abs(apart[:, 0]) / L))[:, None])
    return np.concatenate([o if o.ndim == 2 else o[:, None] for o in out], 1)


def legs_may(body: Body) -> np.ndarray:
    """How long its legs may be: as long as they are at rest, for many are drawn quite straight."""
    return np.minimum(np.linalg.norm(body.ankles - body.sockets, axis=-1) / body.L * .985, .985)


_KNOWN: dict = {}  # what was found last, by all that was asked: an act is worked out again where the script comes to it


def solve(body: Body, told: Told, start: np.ndarray | None = None, rounds: int = 24) -> Bearing:
    """The way to stand that is least trouble at each moment. `start`: from where it looks for that, unless given from where it would rather be."""
    key = tuple(v.tobytes() if isinstance(v, np.ndarray) else v for v in (*vars(body).values(), *(getattr(told, k) for k in _ROWS), start, rounds))
    if key not in _KNOWN:
        while len(_KNOWN) >= 512:
            del _KNOWN[next(iter(_KNOWN))]
        _KNOWN[key] = _solve(body, told, start, rounds)
    return _KNOWN[key]


def _solve(body: Body, told: Told, start: np.ndarray | None, rounds: int) -> Bearing:
    n, k, h = told.n, len(WAYS), 1e-5
    x, free = told.wants.copy(), ~told.held
    for i in (0, 1):
        free[:, 13 + 2 * i:15 + 2 * i] &= (told.steps[:, i] > 0)[:, None]
    if not body.has_arms:
        free[:, 9:13] = False
    if start is not None:
        x = np.where(free, start, x)
    ways = np.flatnonzero(free.any(0))
    long = np.broadcast_to(legs_may(body), (n, 2))
    each = told.rows(np.tile(np.arange(n), len(ways) + 1))
    longs = np.tile(long, (len(ways) + 1, 1))
    by = np.concatenate([np.zeros((1, k)), h * np.eye(k)[ways]])[:, None]

    def slopes(x) -> tuple:
        rows = trouble(body, each, stands(body, each, (x[None] + by).reshape(-1, k)), longs).reshape(len(ways) + 1, n, -1)
        return rows[0], np.moveaxis(rows[1:] - rows[:1], 0, 2) / h * free[:, None, ways]

    cost, damp = None, np.full(n, 1e-2)
    r, J = slopes(x)
    cost = (r * r).sum(1)
    for _ in range(rounds):
        g, N = np.einsum("nri,nr->ni", J, r), np.einsum("nri,nrj->nij", J, J)
        stiff = damp[:, None] * (np.einsum("nii->ni", N) + 1e-3) + ~free[:, ways]
        step = np.zeros((n, k))
        step[:, ways] = -np.linalg.solve(N + stiff[:, :, None] * np.eye(len(ways)), g[..., None])[..., 0] * free[:, ways]
        step *= np.minimum(1.0, .35 / np.maximum(np.abs(step).max(1, keepdims=True), 1e-12))
        new = x + step
        r_, J_ = slopes(new)
        c_ = (r_ * r_).sum(1)
        good = c_ < cost
        gained = np.where(good, cost - c_, 0.0).max(initial=0.0)
        x, r, J, cost = np.where(good[:, None], new, x), np.where(good[:, None], r_, r), np.where(good[:, None, None], J_, J), np.where(good, c_, cost)
        damp = np.where(good, damp * .25, damp * 6.0).clip(1e-9, 1e6)
        if good.all() and gained < 1e-7:
            break
    out = stands(body, told, x)
    out.cost = cost
    return out


__all__ = ["Bearing", "Body", "Told", "WAYS", "beyond", "comes_down", "edges", "legs_may", "solve", "stands", "trouble"]
