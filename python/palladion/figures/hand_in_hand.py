"""Two who are joined, hand in hand, paw in paw, a trunk round a tail: `{"left hand": {"joins": girl["right hand"]}}` in the one's pose and
`{"right hand": {"joins": mom["left hand"]}}` in the other's.

Neither goes to where the other's hand is, for that one goes to theirs. Both work out the same place from the two roots of their limbs, which no hand has moved: halfway between
them, and as low as both reach, so that the arm of the taller one hangs and that of the smaller one goes up to it. How the two lie on each other is settled as they join and stays so,
palm to palm and each across the other, and turns with the way from the one to the other; what they then do, walk, bow, sit down, moves the place, and each arm comes along."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.rig.grips import CURLS, GRIPS
from palladion.rig.reads import now

from . import grasp
from .record import _upright
from .words import HANDS, Follows, Goal

#: How much of its length an arm uses that hangs there, how sharply the lower of two places gives way to the higher, in metres.
STRAIGHT, SOFT = .95, .02
#: How far across each other two hands lie at best, so that the fingers of each come round the edge of the other, and how far a wrist bends for it from the way its arm comes, in radians.
ACROSS, BENDS = 1.9, .35
#: How far fingers close on a hand before it is known how that one does, as a share of a fist; and how much of the way to where two palms only touch they are apart.
CLOSES, PRESSED = .42, .8
#: How much of what its neighbours bend a finger does at least, though something of the other hand is in its way: that one gives.
AS_OTHERS = .8


class Meets(Follows):
    """The place where two are joined, and which way it is turned: two of its own ways, in the scene."""

    def __init__(self, joined):
        place, self.ways = joined.where(*joined.live(), X.sqrt)
        super().__init__(place)
        self.joined = joined

    def now(self):
        return np.array(self.joined.where(*self.joined.now(), math.sqrt)[0])

    def turned(self) -> list:
        """The two as they are at this line of the script."""
        return [np.array(way) for way in self.joined.where(*self.joined.now(), math.sqrt)[1]]


def _root(f, limb: str) -> tuple:
    """The part that a limb begins with, and how long it is up to what of it joins, in the figure's own metres."""
    F = f.plain
    if limb in F.chains:
        chain = F.chains[limb]
        return chain.limb.bones[0], .98 * chain.long
    side, B, c = limb.split(" ")[0], F.rig.bones, F.card
    at = [np.asarray(B[c.side(c.body[k], side)]["rest"], float)[:3, 3] for k in ("arm", "forearm", "hand") if k in c.body]
    shape = F.hand(side)
    more = 0.0 if shape is None else float(np.linalg.norm(shape.grip("palm", {k: np.atleast_2d(np.asarray(v, float)) for k, v in HANDS["relaxed"].items()})))
    return f"{side} shoulder" if "shoulder" in c.body else c.side(c.body["arm"], side), sum(float(np.linalg.norm(b - a)) for a, b in zip(at, at[1:])) + more


def _unit(v):
    v = np.asarray(v, float)
    return v / max(float(np.linalg.norm(v)), 1e-9)


def _looks(f, limb: str, way) -> np.ndarray:
    """Which way a palm looks by itself that goes some way: in to the body, and back where it hangs or down where it is before the body."""
    A = f._stands_at()[0]
    left, fore = _unit(A[:, 0]), -_unit(A[:, 1])
    hangs = max(-float(way[2]), 0.0)
    inward = left * (-1.0 if limb.startswith("left") else 1.0 if limb.startswith("right") else 0.0)
    return .5 * inward - hangs * fore + (1 - hangs) * np.array([0.0, 0.0, -1.0])


class Joined:
    """What two limbs have together that are joined."""

    def __init__(self, one, limb: str, other, its: str):
        self.ends = [(f, which, *_root(f, which)) for f, which in ((one, limb), (other, its))]
        p, q, *longs = self.now()
        if q[2] > p[2] + 1e-6:  # the taller one is the first of the two
            self.ends, p, q, longs = self.ends[::-1], q, p, longs[::-1]
        self.parts = [f._part(root, True) for f, _, root, _ in self.ends]
        # How the two lie on each other: about the way from the one to the other, as they stand now.
        self.lean = 1.0, 0.0, 1.0
        at, (way, *_) = self.where(p, q, *longs, math.sqrt, own=True)
        way, comes = np.array(way), [_unit(np.array(at) - s) for s in (p, q)]
        level, down = np.array([-way[1], way[0], 0.0]), np.array([0.0, 0.0, -1.0])
        n = 2 * _looks(*self.ends[0][:2], comes[0]) - _looks(*self.ends[1][:2], comes[1])
        by = math.atan2(float(n @ down), float(n @ level))
        c, s = math.cos(by), math.sin(by)
        self.lean = c, s, -1.0 if c < 0 else 1.0
        _, (x, z) = self.where(p, q, *longs, math.sqrt)
        x, z = np.array(x), np.array(z)
        own, self.lies = np.stack([x, np.cross(z, x), z], 1), {}
        lie = [math.atan2(float(u @ to), max(float(u @ -z), -.2)) for u, to in zip(comes, (way, -way))]  # from where the two hang to, toward each other
        more = min(max((ACROSS - sum(lie)) / 2, -BENDS), BENDS)
        for k, (f, which, _, _) in enumerate(self.ends):
            to = way if k == 0 else -way
            fingers, palm = math.sin(lie[k] + more) * to - math.cos(lie[k] + more) * z, x if k == 0 else -x
            self.lies[f._me, which] = (fingers @ own) * (1, -1, 1), (palm @ own) * (1, -1, 1)
        self._closes()
        self.at = Meets(self)

    def _closes(self) -> None:
        """How the fingers of each close on the other, and how far each palm stays off the place for the two to lie on each other and not in each other."""
        shapes = [f.plain.hand(which if which in f.plain.chains else which.split(" ")[0]) for f, which, _, _ in self.ends]
        self.angles, self.off = {}, {}
        turns, depth = [], []
        for (f, which, _, _), shape in zip(self.ends, shapes):
            fingers, palm = (v * (1, -1, 1) for v in self.lies[f._me, which])
            turns.append(np.stack([fingers, np.cross(palm, fingers), palm], 1))
            deep = 0.0
            if shape is not None:
                at, p = shape.grip("palm", None), shape.inside
                near = np.hypot(*(p - at)[:, :2].T) < .35 * grasp._long(shape)
                deep = PRESSED * (float(np.mean(p[near, 2])) - float(at[2])) if near.any() else 0.0
            depth.append(deep)
            self.off[f._me, which] = tuple((-deep * palm).tolist())
        if None in shapes:
            return
        sizes = [float(np.linalg.norm(f._stands_at()[0][:, 0])) for f, *_ in self.ends]
        angles = [{f: CLOSES * grasp.row("fist", f, shape) for f in shape.bones} for shape in shapes]
        aside = [{"thumb": grasp.row("open", "thumb", shape) - np.r_[0.0, np.full(len(shape.bones["thumb"]) - 1, .3)]} if "thumb" in shape.bones else {} for shape in shapes]  # out of the way of the other's fingers, over which it lies
        for k in (0, 1, 0):  # the second one on the first as that has closed, and the first once more
            (f, which, _, _), o = self.ends[k], 1 - k
            if (tris := _skin_of(*self.ends[o][:2], shapes[o], angles[o] | aside[o])) is None:
                return
            palms = [shape.grip("palm", None) + (0.0, 0.0, deep) for shape, deep in zip(shapes, depth)]
            tris = (tris - palms[o]) @ turns[o].T @ turns[k] * (sizes[o] / sizes[k])
            got = grasp.found(shapes[k], ("palm",), tris, palms[k], True, None, np.zeros(3), np.array([0.0, 0.0, 1.0]), .5, .15, None, 0.0)
            if got is not None:
                angles[k] = {name: np.maximum(row, AS_OTHERS * np.mean([grasp.shared(r, name, shapes[k]) for n, r in got[1].items() if n not in ("thumb", name)] or [row], 0)) if name != "thumb" else row for name, row in got[1].items()}
        self.angles = {(f._me, which): angles[k] for k, (f, which, _, _) in enumerate(self.ends)}

    def held(self, f, which: str) -> tuple | None:
        """The controls of the fingers of one of the two as they have closed on the other's, and as they come to that; None of what has none."""
        if (angles := self.angles.get((f._me, which))) is None:
            return None
        F, c = f.plain, f._controls
        shape = F.hand(which if which in F.chains else which.split(" ")[0])
        less = lambda f, k: HANDS["flat"][f][k] if which in c.hands else 0.0  # noqa: E731
        wide = lambda f, k: grasp.row("open", f, shape)[k] if f in grasp.FINGERS else 0.0  # noqa: E731
        flat = {(which, ("drawing", d)): float(d == "flat") for d in c.drawings.get(which, ())} | {(which, ("fitted",)): 1.0} | {(which, ("leans", i)): 0.0 for i in range(3)}
        return tuple(flat | {(which, ("joint", f, k)): float(a + m * (wide(f, k) - a) - less(f, k)) for f, row in angles.items() for k, a in enumerate(row)} for m in (0.0, grasp.COMES_OPEN))

    def now(self) -> tuple:
        """Where the two limbs begin and how long they are, in the scene, at this line of the script."""
        return *(f._part_now(root, True) for f, _, root, _ in self.ends), *(long * float(np.linalg.norm(f._stands_at()[0][:, 0])) for f, _, _, long in self.ends)

    def live(self) -> tuple:
        """The same at every moment."""
        return *(part._stays() for part in self.parts), *(long * X.sqrt(sum(f.node.read_world(i) ** 2 for i in range(3))) for f, _, _, long in self.ends)

    def where(self, p, q, a, b, sqrt, own=False) -> tuple:
        """The place, and its x, to where the first one's palm looks, and its z, away from where the two hang to; both across the way from the one to the other (`own`: that way instead)."""
        d = [y - x for x, y in zip(p, q)]
        flat = sqrt(d[0] ** 2 + d[1] ** 2 + 1e-8)
        low = lambda s, long: s[2] - sqrt((over := (STRAIGHT * long) ** 2 - .25 * flat ** 2) / 2 + sqrt(over ** 2 / 4 + (.15 * long) ** 4))  # noqa: E731
        u, v = low(p, a), low(q, b)
        x, y, (c, s, turn) = d[0] / flat, d[1] / flat, self.lean
        return ((p[0] + q[0]) / 2, (p[1] + q[1]) / 2, (u + v + sqrt((u - v) ** 2 + SOFT ** 2)) / 2), ((x, y, 0 * x),) if own else ((-y * c, x * c, 0 * x - s), (-y * s * turn, x * s * turn, 0 * x + c * turn))


def _skin_of(f, which: str, shape, angles: dict) -> np.ndarray | None:
    """The skin of a hand with its fingers so, as triangles in its own frame, its arm held away from its body."""
    F, c = f.plain, f._controls
    less = lambda name, k: HANDS["flat"][name][k] if which in c.hands else 0.0  # noqa: E731
    top, long = F.goes_with(_root(f, which)[0])[1], _root(f, which)[1]
    x = 1.0 if shape.x > 0 else -1.0
    values = {**c.rest, **F.stands, **c.pose({which: {"at": tuple(F._to_scene(top + .9 * long * np.array([.55 * x, -.8, .2])).tolist())}})._says}
    values |= {(which, ("drawing", d)): float(d == "flat") for d in c.drawings.get(which, ())} | {(which, ("joint", name, k)): float(a - less(name, k)) for name, row in angles.items() for k, a in enumerate(row)}
    S = F.rig(F.said(values, 1), 1)
    M = S.matrix(shape.bone)[0]
    turn = _upright(M[None, :3, :3])[0][0] @ np.asarray(F.rig.bones[shape.bone]["rest"], float)[:3, :3].T @ shape.frame
    tris = f._skin_near(S, M[:3, 3], 3 * grasp._long(shape))
    return None if tris is None else (tris - M[:3, 3]) @ turn


def of(figure, limb: str, part) -> Joined:
    """What two have together: one for both, whichever says it first."""
    one, other, its = figure._itself, part.figure._itself, part.name
    if one is other and its == limb:
        raise ValueError(f"{limb}: a hand joins another one, not itself")
    if its not in other._controls.limbs:
        raise ValueError(f"{limb}: what it joins is a hand or another limb of a figure that is put somewhere, {', '.join(map(repr, other._controls.limbs)) or 'and this one has none'}, not {its!r}; "
                         "to lay a hand on a part of somebody say `at`")
    got = one._joined.get((limb, other._me, its)) or other._joined.get((its, one._me, limb))
    if got is None:
        got = one._joined[limb, other._me, its] = other._joined[its, one._me, limb] = Joined(one, limb, other, its)
    return got


def told(figure, limb: str, v: dict) -> tuple:
    """What a pose says of a limb that joins another: the rest of what it says, and the controls of this."""
    v = dict(v)
    part = v.pop("joins")
    if figure is None or not hasattr(figure, "_itself") or not hasattr(getattr(part, "figure", None), "_joined"):
        raise ValueError(f"{limb}: `joins` is a hand of another figure of the scene, {{\"joins\": girl[\"right hand\"]}}, and that one's pose says the same of this one, not {part!r}")
    if both := v.keys() & {"at", "by", "gives", "holds", "with", "fingers", "palm"}:
        raise ValueError(f"{limb}: it joins another hand where the two arms meet, so `{sorted(both)[0]}` beside it says nothing; to have it somewhere say `at` alone")
    its = of(figure, limb, part)
    goal = Goal(its.at)
    goal.on = limb
    fingers, palm = its.lies[figure._itself._me, limb]
    out = {(limb, ("on", goal)): 1.0, (limb, ("along", goal)): 1.0} | {(limb, ("was", goal, i)): x for i, x in enumerate((1.0, 0.0, 0.0, 0.0, 0.0, 1.0))}
    out |= {(limb, (k, i)): float(x) for k, w in (("fingers", fingers), ("palm", palm)) for i, x in enumerate(w)}
    out |= {(limb, ("by", goal, i)): x for i, x in enumerate(its.off[figure._itself._me, limb])}
    if limb in figure._controls.hands:
        out |= {(limb, ("with", k)): float(k == "palm") for k in GRIPS}
    if not v.keys() & {*CURLS, *HANDS}:
        out |= (its.held(figure._itself, limb) or ({},))[0]
    return v, out
