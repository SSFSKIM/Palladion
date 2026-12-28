"""Hands on hands, for drawn figures and solid ones: two that are joined, `{"left hand": {"joins": girl["right hand"]}}` in the one's pose and the same of this one in the
other's, and one that goes round somebody's wrist, `{"at": girl["left wrist"], "hold": 1}`.

Of two who are joined neither goes to where the other's hand is, for that one goes to theirs. Both work out the same place (`meeting`) from the two roots of their limbs,
which no hand has moved, and lie there across each other (`across`). What is said here of numbers holds for the picture's plane and for space; the rest is of drawn hands."""

from __future__ import annotations

import math
import weakref

import numpy as np

from palladion import expr as X

from .holding import Thing
from .reads import now

#: How much of its length an arm uses that hangs there, and how sharply the lower of two places gives way to the higher, in metres.
STRAIGHT, SOFT = .95, .02
#: How far across each other two hands lie at best, so that the fingers of each come round the edge of the other, and how far a wrist bends for it from the way its arm comes, in radians.
ACROSS, BENDS = 1.9, .35
#: How far a drawn hand goes from the way its forearm comes, at most, to lie across what it is round, in radians: as far as a wrist bends without a strain.
ROUND = .4

#: How far beside a limb a hand is as it comes for it, in lengths of the hand.
CLEAR = 1.2

def meeting(p, q, a, b, sqrt, soft=SOFT) -> tuple:
    """Where two are joined whose limbs begin at `p` and `q`, places in space, and are `a` and `b` long: halfway between them, and as low as both reach, so that the arm of
    the taller one hangs and that of the smaller one goes up to it. And how far apart the two are over the ground."""
    flat = sqrt((q[0] - p[0]) ** 2 + (q[1] - p[1]) ** 2 + 1e-8)
    low = lambda s, long: s[2] - sqrt((over := (STRAIGHT * long) ** 2 - .25 * flat ** 2) / 2 + sqrt(over ** 2 / 4 + (.15 * long) ** 4))  # noqa: E731
    u, v = low(p, a), low(q, b)
    return ((p[0] + q[0]) / 2, (p[1] + q[1]) / 2, (u + v + sqrt((u - v) ** 2 + soft ** 2)) / 2), flat


def across(comes, way, up) -> list[float]:
    """How the fingers of two hands go that lie on each other: for each the angle from straight down toward the other. `comes`: which way the arm of each comes there; `way`:
    from the one to the other."""
    way, up = np.asarray(way, float), np.asarray(up, float)
    lie = [math.atan2(float(u @ to), max(float(u @ -up), -.2)) for u, to in zip(comes, (way, -way))]
    more = min(max((ACROSS - sum(lie)) / 2, -BENDS), BENDS)
    return [a + more for a in lie]


def alone(limb: str, says) -> None:
    """Refuses what a pose says beside `joins` that this says already."""
    if both := says.keys() & {"at", "by", "gives", "holds", "with", "fingers", "palm"}:
        raise ValueError(f"{limb}: it joins another hand where the two arms meet, so `{sorted(both)[0]}` beside it says nothing; to have it somewhere say `at` alone")


# -- of drawn figures ----------------------------------------------------------------------
class Turning:
    """A way of the scene that a hand goes on turning with, from how it lies as a pose is said. `first`: its angle then, in the figure's coordinates."""

    def __init__(self, way, first: float):
        self.way, self.first = way, first
        self._by = tuple(id(v) if isinstance(v, X.Expr) else float(v) for v in way)

    def __eq__(self, other) -> bool:
        return isinstance(other, Turning) and other._by == self._by and other.first == self.first

    def __hash__(self) -> int:
        return hash((self._by, self.first))

    def __repr__(self) -> str:
        return "a way that turns"

    def since(self, figure):
        """How far it has turned since, in the figure's coordinates, at every moment."""
        (x, y), c, s = figure._from_scene(*self.way), math.cos(self.first), math.sin(self.first)
        return X.arctan2(c * y - s * x, c * x + s * y)


class Across(Turning):
    """The way in which a hand lies across a limb, as far as a wrist bends from its own forearm: straight on where the two lie square or along each other. `comes`: from where its
    arm begins to where it is, by which the forearm lies as the elbow goes; `hand`: the one that lies there."""

    def __init__(self, way, comes, hand: str, first: float = 0.0):
        super().__init__(way, first)
        self.comes, self.hand = comes, hand
        self._by += (hand, *map(id, comes))

    def since(self, figure):
        s, grip = figure.skeleton, figure._grips.get(self.hand)
        a, b = math.hypot(*s.bone(s.parent[self.hand])), math.hypot(*s.bone(self.hand)) + (math.hypot(*grip.parts["palm"]) if grip is not None and grip.parts else 0.0)
        (x, y), (u, v), c, sn = figure._from_scene(*self.way), figure._from_scene(*self.comes), math.cos(self.first), math.sin(self.first)
        far, side = X.sqrt(u * u + v * v + 1e-12), figure._side_said(self.hand)
        u, v = u / far, v / far
        side = s.drawn_side(self.hand) if side is None else side(u, v, X) if callable(side) else side
        along = (a * a - b * b + far * far) / (2 * far)
        out = side * X.sqrt(X.maximum(a * a - along * along, 0.0))
        u, v = u * (far - along) + v * out, v * (far - along) - u * out
        off = ROUND * 2 * (u * y - v * x) * (u * x + v * y) / ((x * x + y * y) * (u * u + v * v) + 1e-12)
        return X.arctan2(c * v - sn * u, c * u + sn * v) - off


class Clasp(Thing):
    """The hand that a hand is joined with, for as long as it is there: not the arm that comes to it."""

    def __eq__(self, other) -> bool:
        return isinstance(other, Clasp) and other.of is self.of

    def __hash__(self) -> int:
        return hash((Clasp, id(self.of)))


def _limb(figure, hand: str) -> tuple:
    """The joint that a hand's limb begins with, and how long that is up to its palm, in the figure's own coordinates."""
    s, grip = figure.skeleton, figure._grips.get(hand)
    middle = s.parent[hand]
    return s.parent[middle], sum(math.hypot(*s.bone(j)) for j in (hand, middle)) + (math.hypot(*grip.parts["palm"]) if grip is not None and grip.parts else 0.0)


def _seen(figure, joint: str) -> tuple:
    """Where a joint is in the scene, at every moment, by its place alone: how it is turned goes by where its hand is, and `.live` reads both."""
    figure._itself._settle()  # a play before this line may have said something of it for the first time
    node = figure._places[joint].node
    (x, y), (a, b, m, n, dx, dy) = (node.read("translation", i) for i in (0, 1)), (figure.node.read_world(i) for i in (0, 1, 4, 5, 12, 13))
    return a * x + m * y + dx, b * x + n * y + dy


class Joined:
    """What two drawn hands have together that are joined."""

    def __init__(self, one, hand: str, other, its: str):
        self.ends = [(weakref.ref(f), h, *_limb(f, h)) for f, h in ((one, hand), (other, its))]
        roots = [_seen(f, root) for f, (_, _, root, _) in zip((one, other), self.ends)]
        sizes = [long * X.sqrt(abs(f.node.read_world(0) * f.node.read_world(5) - f.node.read_world(1) * f.node.read_world(4))) for f, (*_, long) in zip((one, other), self.ends)]
        (x, _, y), _ = meeting(*((x, 0.0, y) for x, y in roots), *sizes, X.sqrt, .03 * self.ends[0][3])
        self.at = x, y
        self.way = roots[1][0] - roots[0][0], roots[1][1] - roots[0][1]
        px, py, qx, qy, mx, my = now([*roots[0], *roots[1], *self.at], "where two are joined").tolist()
        to = np.array([math.copysign(1.0, qx - px), 0.0])
        comes = [np.array([mx - a, my - b]) / max(math.hypot(mx - a, my - b), 1e-9) for a, b in ((px, py), (qx, qy))]
        self.fingers = {(id(f), h): (math.sin(a) * w, -math.cos(a)) for f, h, a, w in zip((one, other), (hand, its), across(comes, to, (0.0, 1.0)), (to[0], -to[0]))}

    def of(self, one, hand: str, other, its: str) -> bool:
        return {(f(), h) for f, h, *_ in self.ends} == {(one, hand), (other, its)}


def joined(figure, hand: str, says) -> tuple[dict, dict]:
    """What a pose says of a drawn hand that joins another: the rest of what it says, and the controls of this."""
    from . import between
    from .points import Joint

    says = dict(says)
    part, one = says.pop("joins"), getattr(figure, "_itself", None)
    other = part.rig._itself if isinstance(part, Joint) else None
    if one is None or other is None or not hasattr(other, "_clasps"):
        raise ValueError(f"{hand}: `joins` is a hand of another drawn figure of the scene, {{\"joins\": girl[\"right hand\"]}}, and that one's pose says the same of this one, not {part!r}")
    if other is one and part.name == hand:
        raise ValueError(f"{hand}: a hand joins another one, not itself")
    its, limbs = other.skeleton, other.skeleton.limbs()
    hands = [n for n in its.ends if n in limbs and its.parent[its.parent[n]] in limbs]
    if not hands:
        raise ValueError(f"{hand}: what it joins is the hand of an arm of one side, and the figure of {part!r} has none: call the chain of its arm \"left arm\" or \"right arm\"")
    if part.name not in hands:
        raise ValueError(f"{hand}: what it joins is a hand of a figure, one of {', '.join(map(repr, hands))}, not {part.name!r}; to lay a hand on a part of somebody say `at`")
    alone(hand, says)
    its = next((j for f in (one, other) for j in f._clasps if j.of(one, hand, other, part.name)), None)
    if its is None:
        its = Joined(one, hand, other, part.name)
        one._clasps.append(its), other._clasps.append(its)
    between.ROUND[0] = True
    out = _placed(hand, its.at) | {(hand, ("round", Clasp(other._places[part.name]))): 1.0, (hand, "stays"): 1.0}
    return says, out | _turned(one, hand, its.fingers[id(one), hand], its.way)


def _placed(hand: str, at) -> dict:
    from .places import Follow

    on = Follow(*at)
    return {(hand, "reach"): 1.0, (hand, ("on", on)): 1.0, (hand, ("by x", on)): 0.0, (hand, ("by y", on)): 0.0}


def _turned(figure, hand: str, fingers, way) -> dict:
    """The controls of a hand whose fingers point some way of the scene now, and go on turning with another."""
    a, b, u, v = now([*figure._from_scene(*fingers), *figure._from_scene(*way)], "which way a hand points").tolist()
    return {(hand, "points"): 1.0, (hand, "way"): math.atan2(b, a), (hand, ("turns", Turning(way, math.atan2(v, u)))): 1.0}


def limb_round(joint) -> str | None:
    """Of a joint in a limb that a hand goes round, a wrist, an elbow, a knee: the joint before it, from which that part of the limb comes; None of any other."""
    from .points import Joint

    if not isinstance(joint, Joint):
        return None
    s = joint.rig.skeleton
    before = s.parent.get(joint.name)
    return before if joint.name in (limbs := s.limbs()) and before in limbs and s.bone(joint.name) != (0, 0) else None


def held_on(figure, hand: str, joint, says) -> dict:
    """What a pose says besides of a drawn hand that has hold of a limb: how it is turned, its fingers across that and on from where its own arm comes, unless it is told."""
    figure = figure._itself
    if joint.rig._itself is figure and joint.name == hand:
        raise ValueError(f"{hand}: it has hold of another wrist, not its own")
    if "fingers" in says or (before := limb_round(joint)) is None:
        return {}
    its = joint.rig._itself
    (x, y), (a, b), (p, q) = _seen(its, joint.name), _seen(its, before), _seen(figure, _limb(figure, hand)[0])
    way, comes = (x - a, y - b), (x - p, y - q)
    first = float(now([Across(way, comes, hand).since(figure)], "how a hand lies across a limb")[0])
    return {(hand, "points"): 1.0, (hand, "way"): first, (hand, ("turns", Across(way, comes, hand, first))): 1.0}


def beside(figure, hand: str, joint) -> tuple:
    """How far beside a limb, in the scene, a hand is as it comes for it: clear of it, on the side of its own shoulder, so that it comes to it across it and over nothing else."""
    its = joint.rig._itself
    v = now([*_seen(its, joint.name), *_seen(its, limb_round(joint)), *_seen(figure, _limb(figure, hand)[0]), *(figure.node.read_world(i) for i in (0, 1, 4, 5))], "from where a hand comes").tolist()
    (x, y), (a, b), (p, q), M = v[:2], v[2:4], v[4:6], v[6:]
    way, far = (b - y, x - a), CLEAR * figure._hand_long(hand) * abs(M[0] * M[3] - M[1] * M[2]) ** .5
    side = far * math.copysign(1.0, way[0] * (p - x) + way[1] * (q - y)) / max(math.hypot(*way), 1e-9)
    return way[0] * side, way[1] * side


__all__ = ["ACROSS", "BENDS", "SOFT", "STRAIGHT", "Clasp", "Joined", "Turning", "across", "alone", "beside", "held_on", "joined", "limb_round", "meeting"]
