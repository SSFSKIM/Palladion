"""How one on four legs sits and lies down, by its own build (assets in 3D, "What must be true", 5).

No kind of animal is named here. What is asked of a body: where its bones are, how far its skin goes from them, which way each joint of a leg is bent as it
stands, and whether it goes on paws or on hooves. That a mesh doesn't say (the feet of a generated deer lie on as much ground, for the length of its legs, as a dog's), so
an author does. One on paws sits on its
haunches, and lies with its forearms flat ahead of it and its thighs folded beside its trunk; one on hooves doesn't sit, and lies on its breast with its forelegs
folded under it and its hind legs to one side. One whose legs go out to its sides, as a gecko's do, sinks between them.

A word is planned as a movement: at each of ``STEPS`` moments where trunk and feet are, a foot that stands staying where it is until it is lifted, and every leg
folded at its own joints to get there. Then the skin is asked: what would be in the ground is brought up out of it. What comes out are lines of a card, with as
many amounts as there are moments (``palladion.figures.card``). Places are the figure's: x to its left, y behind it, z up. In the plan ``ahead`` is -y.
Standard library only."""

from __future__ import annotations

import math
from typing import Mapping, NamedTuple, Sequence

Vec = tuple[float, float, float]
#: At how many moments of its way a word is told.
STEPS = 12
AHEAD, UP = (0.0, -1.0, 0.0), (0.0, 0.0, 1.0)


# -- vectors and turns -----------------------------------------------------------------------------------
def _add(a, b, much=1.0) -> Vec:
    return a[0] + much * b[0], a[1] + much * b[1], a[2] + much * b[2]


def _sub(a, b) -> Vec:
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


def _dot(a, b) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a, b) -> Vec:
    return a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]


def _unit(a) -> Vec:
    n = math.sqrt(_dot(a, a)) or 1.0
    return a[0] / n, a[1] / n, a[2] / n


def _long(a) -> float:
    return math.sqrt(_dot(a, a))


def _turn(R, v) -> Vec:
    return _dot(R[0], v), _dot(R[1], v), _dot(R[2], v)


def _mul(A, B):
    C = tuple(zip(*B))
    return tuple(tuple(_dot(r, c) for c in C) for r in A)


def _back(R):
    return tuple(zip(*R))


ONE = ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))


def _euler(x, y=0.0, z=0.0):
    """The turn that the lines of a card tell: about x first, then y, then z."""
    (a, b), (c, d), (e, f) = ((math.cos(v), math.sin(v)) for v in (x, y, z))
    return _mul(((e, -f, 0.0), (f, e, 0.0), (0.0, 0.0, 1.0)), _mul(((c, 0.0, d), (0.0, 1.0, 0.0), (-d, 0.0, c)), ((1.0, 0.0, 0.0), (0.0, a, -b), (0.0, b, a))))


def _angles(R) -> Vec:
    """And the lines that tell a turn."""
    return math.atan2(R[2][1], R[2][2]), math.asin(max(-1.0, min(1.0, -R[2][0]))), math.atan2(R[1][0], R[0][0])


def _within(a: float) -> float:
    return (a + math.pi) % (2 * math.pi) - math.pi


def _mix(a, b, t):
    return a + (b - a) * t


def _eased(t: float, since: float, until: float) -> float:
    u = max(0.0, min(1.0, (t - since) / (until - since)))
    return u * u * (3 - 2 * u)


# -- what it is built of ------------------------------------------------------------------------------------
class Point(NamedTuple):
    """One of the skin: where it is, and the bones that move it."""

    at: Vec
    shares: tuple[tuple[str, float], ...]


class Leg:
    """A leg, from where it hangs to the bone of its foot. ``kind``: "front" or "hind". Its parts are what an anatomist would call them, whatever the number of
    its bones: of a front one what lies above the upper arm, the upper arm, the forearm, and beyond the wrist what is left to the foot; of a hind one thigh, shin
    and what is left beyond the hock. Those that a build hasn't are None; the bones of one part keep to one another."""

    def __init__(self, name: str, bones: Sequence[str], at, kind: str, above: str):
        self.name, self.bones, self.kind, self.above = name, list(bones), kind, above
        self.toe = name.replace("leg", "toes") + " 1"
        self.side = 1.0 if name.startswith("left") else -1.0
        self.rest = [at(b) for b in bones]
        p = [(-q[1], q[2]) for q in self.rest]
        high = max(p[0][1] - p[-1][1], 1e-6)
        part = [(q[1] - p[-1][1]) / high for q in p]
        bent = [0.0]
        for a, b, c in zip(p, p[1:], p[2:]):
            v, w = (b[0] - a[0], b[1] - a[1]), (c[0] - b[0], c[1] - b[1])
            bent.append((v[0] * w[1] - v[1] * w[0]) / max(math.hypot(*v) * math.hypot(*w), 1e-9))  # above none: its joint is out behind
        inner = range(1, len(p) - 1)
        out = 1.0 if kind == "front" else -1.0  # an elbow is out behind, a knee ahead
        first = max((i for i in inner if .28 < part[i] < .8), key=lambda i: out * bent[i], default=min(inner, key=lambda i: abs(part[i] - .55), default=None))
        second = None if first is None else next((i for i in inner if i > first), None)
        #: The joints between which its parts lie.
        self.joints = [0, *(i for i in (first, second) if i is not None), len(p) - 1]
        self.joints = [*dict.fromkeys(self.joints)]
        if kind == "front" and first is not None and first > 1:
            self.joints.insert(1, first - 1)
        self.elbow = None if first is None else self.joints.index(first)  # the number of the part that begins there
        self.longs = [_long(_sub(self.rest[b], self.rest[a])) for a, b in zip(self.joints, self.joints[1:])]
        self.ways = [math.atan2(self.rest[b][2] - self.rest[a][2], self.rest[a][1] - self.rest[b][1]) for a, b in zip(self.joints, self.joints[1:])]  # over the level, seen from its left
        #: Where its elbow or its knee goes out; and where the joint does that the engine goes by, which is the one furthest out (``palladion.figures.limbs.Chain``).
        self.knee = (0.0, 1.0, 0.0) if kind == "front" else (0.0, -1.0, 0.0)
        self.along = _unit(_sub(self.rest[-1], self.rest[0]))
        off = [_add(v, self.along, -_dot(v, self.along)) for v in (_sub(p, self.rest[0]) for p in self.rest)]
        far = max(off, key=_long)
        self.straight = _long(far) < .04 * _long(_sub(self.rest[-1], self.rest[0]))
        self.up = _unit(_add(self.knee, self.along, -_dot(self.knee, self.along)) if self.straight else far)
        self.sign = 1.0 if _dot(self.up, self.knee) >= 0 else -1.0
        self.axis = _cross(self.along, self.up)
        self.first = []
        for a, b in zip(self.rest, self.rest[1:]):
            v = _sub(b, a)
            self.first.append(math.atan2(_dot(v, self.up), _dot(v, self.along)))
        chords = [_sub(self.rest[b], self.rest[a]) for a, b in zip(self.joints, self.joints[1:])]
        self.angles = tuple(math.atan2(_dot(v, self.up), _dot(v, self.along)) for v in chords)  # of its parts, from the line between its ends
        self.longs = [math.hypot(_dot(v, self.up), _dot(v, self.along)) for v in chords]  # in the plane that they fold in
        self.long = sum(self.longs)
        self.thick: list[float] = []  # how far its skin is from each of its bones' beginnings, across

    def away(self, p: Vec) -> float:
        """How far from its bones, and the way that they go on, something is."""
        best = _long(_sub(p, self.rest[-1]))
        for a, b in zip(self.rest, self.rest[1:]):
            v = _sub(b, a)
            t = max(0.0, min(1.0, _dot(_sub(p, a), v) / max(_dot(v, v), 1e-12)))
            best = min(best, _long(_sub(p, _add(a, v, t))))
        return best

    def usual(self, body, d) -> Vec:
        """Where its joints go out as nothing says it."""
        rest, inside = self.along, _turn(_back(body), d)
        both = _add(rest, inside)
        return _turn(body, _add(self.up, both, -_dot(inside, self.up) / max(1.0 + _dot(inside, rest), 1e-6)))


class Fold(NamedTuple):
    """How a leg is at a moment: each of its joints, the turn of each of its segments from how it is at rest, how far each turns on the one before about the axis of its joints, and the way that its joints go out."""

    points: list[Vec]
    turns: list
    lines: list[float]
    way: Vec


def _plane(leg: Leg, hang: Vec, to: Vec, body, way: Vec | None) -> tuple[Vec, Vec, float]:
    """The plane in which a leg folds between two places: along the line between them and across it, to where its joints go out; and how far it is."""
    d = _sub(to, hang)
    far = max(_long(d), 1e-9)
    d = _unit(d)
    usual = leg.usual(body, d)
    way = usual if way is None else _add(way, usual, max(1.0 - _long(way), 0.0))
    return d, _unit(_add(way, d, -_dot(way, d))), far


def _fold(leg: Leg, hang: Vec, to: Vec, body, wanted: Sequence[float], stiff: Sequence[float], way: Vec | None) -> tuple[Fold, float]:
    """A leg between two places, each part as near as can be to the angle from the line between them that is ``wanted`` of it, the ``stiff`` ones the more. And how much
    far its end stays from the place."""
    d, up, far = _plane(leg, hang, to, body, way)
    a = list(wanted)
    L, give = leg.longs, [1.0 / s for s in stiff]
    goal = min(far, .998 * leg.long)
    if len(L) == 2:
        lean = lambda p, q: math.acos(max(-1.0, min(1.0, (p * p + goal * goal - q * q) / (2 * p * goal))))  # noqa: E731
        a = [lean(*L), -lean(L[1], L[0])]
        a = a if wanted[0] >= wanted[1] else [-v for v in a]
    if len(L) > 2 and max(a) - min(a) < .05 and goal < .998 * leg.long:  # a straight one doesn't come nearer by any small turn: it bends out to where its joints go
        a = [w + math.sqrt(3 * (1 - goal / leg.long)) * (1 - 2 * k / (len(L) - 1)) for k, w in enumerate(a)]
    off = lambda a: (sum(l * math.cos(b) for l, b in zip(L, a)) - goal, sum(l * math.sin(b) for l, b in zip(L, a)))  # noqa: E731
    (x, y), soft = off(a), 1e-5 * sum(l * l for l in L)
    for _ in range(60 if len(L) > 2 else 0):  # each step a nearer one, or a shorter one
        if math.hypot(x, y) < 1e-7:
            break
        J = [(-l * math.sin(b), l * math.cos(b)) for l, b in zip(L, a)]
        p, q, r = (sum(g * j[i] * j[k] for g, j in zip(give, J)) for i, k in ((0, 0), (0, 1), (1, 1)))
        p, r = p + soft, r + soft
        det = p * r - q * q
        u, v = (r * x - q * y) / det, (p * y - q * x) / det
        new = [b - max(-.4, min(.4, g * (j[0] * u + j[1] * v))) for b, g, j in zip(a, give, J)]
        if math.hypot(*off(new)) < math.hypot(x, y):
            a, (x, y), soft = new, off(new), soft / 4
        else:
            soft *= 8
    # And of its segments: the bones of one part turn as one.
    h, points, turns, lines, was = _cross(d, up), [hang], [], [], 0.0
    frame = _back((leg.along, leg.up, leg.axis))
    for i, (p, q) in enumerate(zip(leg.rest, leg.rest[1:])):
        k = next(k for k, b in enumerate(leg.joints[1:]) if i < b)
        chord = _sub(leg.rest[leg.joints[k + 1]], leg.rest[leg.joints[k]])
        by = a[k] - math.atan2(_dot(chord, leg.up), _dot(chord, leg.along))
        c, s = math.cos(by), math.sin(by)
        R = _mul(_back((_add((c * d[0], c * d[1], c * d[2]), up, s), _add((c * up[0], c * up[1], c * up[2]), d, -s), h)), _back(frame))
        points.append(_add(points[-1], _turn(R, _sub(q, p))))
        turns.append(R)
        by = _within(by)
        lines.append(_within(by - was))
        was = by
    return Fold(points, turns, lines, up), _long(_sub(points[-1], to))


class Body:
    """An animal on four legs, as its card's writer knows it."""

    def __init__(self, bones: Mapping[str, tuple[str | None, Vec]], skin: Sequence[Point], ground: float, rows: Mapping[str, Sequence[str]], tip: Vec | None):
        self.bones = {n: (up, (p[0], p[1], p[2] - ground)) for n, (up, p) in bones.items()}
        self.ground = ground
        self.skin = [Point((p.at[0], p.at[1], p.at[2] - ground), p.shares) for p in skin]
        self.spine, self.neck, self.tail = (list(rows.get(n, ())) for n in ("spine", "neck", "tail"))
        self.over = [*self.neck, "head"] if "head" in self.bones else []
        self.tip = None if tip is None else (tip[0], tip[1], tip[2] - ground)
        at = lambda b: self.bones[b][1]  # noqa: E731
        above = lambda name: self.bones[rows[name][0]][0]  # noqa: E731
        self.legs = [Leg(n, rows[n], at, n.split(" ")[1], above(n)) for n in ("left front leg", "right front leg", "left hind leg", "right hind leg")]
        self.front, self.hind = self.legs[:2], self.legs[2:]
        self.trunk = ["hips", *self.spine]
        self.of = {n: next((leg for leg in self.legs if n in leg.bones or self._under(n, leg.bones[-1])), None) for n in self.bones}
        # What hangs on a leg by its weights and is no part of it, a twig that a generator left, or skin of the other foot, would keep it off the ground.
        far = {leg.name: sorted(leg.away(p.at) for p in self.skin if self.of.get(self._heavy(p)) is leg) for leg in self.legs}

        def its_own(p: Point) -> bool:
            leg = self.of.get(self._heavy(p))
            if leg is None:
                return True
            away, usual = leg.away(p.at), far[leg.name][len(far[leg.name]) // 2]
            return away < max(.3 * leg.long, 3 * usual) and (away < .12 * leg.long or all(2 * x.away(p.at) > away for x in self.legs if x is not leg))

        self.skin = [p for p in self.skin if its_own(p)]
        self._thick()
        self.hang = self._mean([leg.rest[0] for leg in self.hind])      # where its hind legs hang, the front ones, and how far that is
        self.withers = self._mean([leg.rest[0] for leg in self.front])
        self.high = self._mean([leg.rest[0] for leg in self.hind])[2]
        self.deep = self.withers[2] - min((p.at[2] for p in self.skin if self._heavy(p) in self.trunk and abs(p.at[1] - self.withers[1]) < .25 * self.stride), default=.5 * self.withers[2])

    @staticmethod
    def _mean(ps) -> Vec:
        return tuple(sum(p[k] for p in ps) / len(ps) for k in range(3))

    @staticmethod
    def _heavy(p: Point) -> str:
        return max(p.shares, key=lambda s: s[1])[0]

    @property
    def stride(self) -> float:
        return max(self.hang[1] - self.withers[1], 1e-3)

    def _under(self, bone: str, top: str) -> bool:
        while (bone := self.bones[bone][0]) is not None:
            if bone == top:
                return True
        return False

    def _thick(self) -> None:
        """How far the skin is from each joint of a leg, across it."""
        for leg in self.legs:
            whole = _long(_sub(leg.rest[-1], leg.rest[0]))
            for i, p in enumerate(leg.rest):
                way = _unit(_sub(leg.rest[min(i + 1, len(leg.rest) - 1)], leg.rest[max(i - 1, 0)]))
                off = []
                for q in self.skin:
                    n = self._heavy(q)
                    if n not in leg.bones or abs(leg.bones.index(n) - i + .5) > 1:
                        continue
                    v = _sub(q.at, p)
                    on = _dot(v, way)
                    if abs(on) < .07 * whole:
                        off.append(math.sqrt(max(_dot(v, v) - on * on, 0.0)))
                off.sort()
                leg.thick.append(off[len(off) // 3] if off else .05 * whole)

    @property
    def sprawls(self) -> bool:
        """Whether its legs go out to its sides and carry it low between them."""
        return all(abs(leg.rest[-1][0] - leg.rest[0][0]) > .8 * (leg.rest[0][2] - leg.rest[-1][2]) for leg in self.hind)

    def small(self) -> float:
        return .004 * self.high


# -- a moment ---------------------------------------------------------------------------------------------------
class Foot(NamedTuple):
    """Where a leg is to be: the place of its last joint, the turn of its foot, the angles of its parts from the line between its ends, how much each keeps to that, and where its
    joints go out."""

    to: Vec
    turn: Vec
    wanted: tuple[float, ...]
    stiff: tuple[float, ...]
    way: Vec | None
    level: float = 0.0  # how much of the foot's turn its toes don't share: 1 for those that lie on the ground as they stood


class Pose(NamedTuple):
    """All of it at one moment: how far its hips have gone, how they are turned, by how much its spine is bent, from one end to the other, about each axis; and its legs."""

    shift: Vec
    turn: Vec
    bend: Vec
    feet: tuple[Foot, ...]


class Made(NamedTuple):
    bones: dict  # each with its turn and its place
    folds: list[Fold]
    short: list[float]


def _trunk(b: Body, pose: Pose) -> dict:
    """Its hips and its spine: the turn and the place of each."""
    at = b.bones
    out = {"hips": (_euler(*pose.turn), _add(at["hips"][1], pose.shift))}
    share = 1.0 / max(len(b.spine), 1)
    for n in b.spine:
        R, p = out[at[n][0]]
        out[n] = _mul(R, _euler(*(v * share for v in pose.bend))), _add(p, _turn(R, _sub(at[n][1], at[at[n][0]][1])))
    return out


def _made(b: Body, pose: Pose, tail: Sequence[Vec] = (), over: Sequence[float] = (), longer: float = 0.0) -> Made:
    """``over``: the turns about x of the bones of its neck and of its head; ``longer``: how much its neck gives, as a share of it."""
    out, folds, short, at = _trunk(b, pose), [], [], b.bones
    for leg, foot in zip(b.legs, pose.feet):
        R, p = out[leg.above]
        hang = _add(p, _turn(R, _sub(leg.rest[0], at[leg.above][1])))
        fold, much = _fold(leg, hang, foot.to, R, foot.wanted, foot.stiff, foot.way)
        folds.append(fold)
        short.append(much)
        for i, n in enumerate(leg.bones[:-1]):
            out[n] = fold.turns[i], fold.points[i]
        out[leg.bones[-1]] = _euler(*foot.turn), fold.points[-1]
        if (toe := leg.toe) in at and foot.level:
            R, p = out[leg.bones[-1]]
            out[toe] = _mul(R, _euler(-foot.level * foot.turn[0])), _add(p, _turn(R, _sub(at[toe][1], leg.rest[-1])))
    for n, by in zip(b.tail, tail):
        R, p = out[at[n][0]]
        out[n] = _mul(R, _euler(*by)), _add(p, _turn(R, _sub(at[n][1], at[at[n][0]][1])))
    for n, by in zip(b.over, over):
        if at[n][0] in out:
            R, p = out[at[n][0]]
            out[n] = _mul(R, _euler(by)), _add(p, _turn(R, _sub(at[n][1], at[at[n][0]][1])), 1.0 + (longer if n != b.over[0] else 0.0))
    for n in sorted((n for n in at if n not in out), key=lambda n: _depth(at, n)):
        up = at[n][0]
        if up in out:
            R, p = out[up]
            out[n] = R, _add(p, _turn(R, _sub(at[n][1], at[up][1])))
    return Made(out, folds, short)


def _depth(bones, n) -> int:
    k = 0
    while (n := bones[n][0]) is not None:
        k += 1
    return k


def _skinned(b: Body, bones: dict, some: Sequence[Point]) -> list[Vec]:
    out = []
    for q in some:
        x, whole = (0.0, 0.0, 0.0), 0.0
        for n, w in q.shares:
            if n in bones:
                R, p = bones[n]
                x = _add(x, _add(p, _turn(R, _sub(q.at, b.bones[n][1]))), w)
                whole += w
        out.append((x[0] / whole, x[1] / whole, x[2] / whole) if whole > 0 else q.at)
    return out


# -- how it lies and sits --------------------------------------------------------------------------------------------
def _nod(pitch: float) -> float:
    """The line about x of what comes up in front by so much."""
    return -pitch


class Plan:
    """A word: how the trunk is at its end and each leg, and when what of it goes."""

    def __init__(self, b: Body, hooves: bool):
        self.b, self.hooves = b, hooves
        self.rest = [Foot(leg.rest[-1], (0.0, 0.0, 0.0), leg.angles, (1.0,) * len(leg.angles), None) for leg in b.legs]
        self.ground = [min((p.at[2] for p in b.skin if b.of.get(b._heavy(p)) is leg), default=0.0) for leg in b.legs]
        #: The skin of each foot, but for what goes up the leg from there, which stays with that; that of the trunk alone; and all but feet, neck and tail.
        self.soles = [[p for p in b.skin if ((n := b._heavy(p)) == leg.bones[-1] or b._under(n, leg.bones[-1])) and p.at[2] < leg.rest[-1][2] + .2 * leg.thick[-1]] for leg in b.legs]
        self.feet_skin = [[p for p in b.skin if (n := b._heavy(p)) == leg.bones[-1] or b._under(n, leg.bones[-1])] for leg in b.legs]
        self.gap = [0.0] * 4  # how far each foot is let down at the end of a word for its skin to be on the ground
        self.trunk_skin = [p for p in b.skin if sum(w for n, w in p.shares if n in b.trunk) > .75]
        soles = {id(p) for its in self.soles for p in its}
        above = {n for leg in b.legs for n in leg.bones} | set(b.trunk)
        lower = {n: k for k, leg in enumerate(b.legs) if k > 1 for n in leg.bones[leg.joints[min(2, len(leg.joints) - 1)]:-1]}
        its = [p for p in b.skin if id(p) not in soles and sum(w for n, w in p.shares if n in above) > .5]
        self.body_skin = [p for p in its if b._heavy(p) not in lower]
        self.haunches = [p for p in its if b.of.get(b._heavy(p)) in b.hind]
        #: What a hind leg has between hock and foot, that lies on the ground whatever the trunk does; and by how much its hock is up for that.
        near = lambda p, leg: _long(_sub(p.at, leg.rest[leg.joints[min(2, len(leg.joints) - 1)]])) < .5 * leg.longs[min(1, len(leg.longs) - 1)]  # noqa: E731
        self.shank = [[p for p in its if lower.get(b._heavy(p)) == k or k > 1 and b.of.get(b._heavy(p)) is leg and near(p, leg)] for k, leg in enumerate(b.legs)]
        shank = {id(p) for its in self.shank for p in its}
        self.body_skin = [p for p in self.body_skin if id(p) not in shank]
        self.hock = [0.0] * 4
        self.tail_skin = [p for p in b.skin if b._heavy(p) in b.tail]
        self.round = []  # how thick its tail is at each of its bones
        ends = [b.bones[n][1] for n in b.tail[1:]] + [b.tip]
        for n, end in zip(b.tail, ends if b.tip else ()):
            at = b.bones[n][1]
            way = _unit((0.0, end[1] - at[1], end[2] - at[2]))
            off = sorted(abs((p.at[1] - at[1]) * way[2] - (p.at[2] - at[2]) * way[1]) for p in b.skin if b._heavy(p) == n)
            self.round.append(off[len(off) // 3] if off else 0.0)
        self.folded = sum(2 * leg.thick[leg.joints[min(leg.elbow + 1 if leg.elbow is not None else 1, len(leg.joints) - 1)]] + .9 * leg.thick[leg.joints[1]] for leg in b.hind) / 2

    # -- places of the trunk --
    def trunk(self, hips: float, front: float, ahead: float, bend: float, roll: float = 0.0, unroll: float = 0.0) -> tuple[Vec, Vec, Vec]:
        """The shift, turn and bend with which its hind legs hang so high, its front ones so, and the middle between the two gone ahead by so much."""
        b = self.b
        pitch = 0.0
        for _ in range(12):
            it = _trunk(b, Pose((0.0, 0.0, 0.0), (_nod(pitch), roll, 0.0), (_nod(bend), unroll, 0.0), ()))
            h, w = self._hang(it, b.hind), self._hang(it, b.front)
            far = max(math.hypot(w[1] - h[1], w[2] - h[2]), 1e-6)
            now = math.asin(max(-1.0, min(1.0, (w[2] - h[2]) / far)))
            pitch += math.asin(max(-.97, min(.97, (front - hips) / far))) - now
        shift = (0.0, (b.hang[1] + b.withers[1]) / 2 - ahead - (h[1] + w[1]) / 2, hips - h[2])
        return shift, (_nod(pitch), roll, 0.0), (_nod(bend), unroll, 0.0)

    def _hang(self, it: dict, legs) -> Vec:
        ps = []
        for leg in legs:
            R, p = it[leg.above]
            ps.append(_add(p, _turn(R, _sub(leg.rest[0], self.b.bones[leg.above][1]))))
        return Body._mean(ps)

    def hung(self, trunk, k: int) -> Vec:
        leg = self.b.legs[k]
        R, p = _trunk(self.b, Pose(*trunk, ()))[leg.above]
        return _add(p, _turn(R, _sub(leg.rest[0], self.b.bones[leg.above][1])))

    def sole(self, k: int, turn: Vec, level: float = 0.0) -> float:
        """How high the last joint of a leg is over the ground as its foot, turned so, lies on it."""
        leg, R = self.b.legs[k], _euler(*turn)
        toe = self.b.bones.get(leg.toe, (None, leg.rest[-1]))[1]
        ball, T = _turn(R, _sub(toe, leg.rest[-1])), _mul(R, _euler(-level * turn[0]))
        return -min((_turn(R, _sub(p.at, leg.rest[-1]))[2] if self.b._heavy(p) == leg.bones[-1] else ball[2] + _turn(T, _sub(p.at, toe))[2] for p in self.soles[k]), default=-leg.rest[-1][2])

    def through(self, trunk, k: int, points: Sequence[Vec], to: Vec, turn: Vec, stiff, way: Vec | None, level: float = 0.0) -> Foot:
        """A leg whose joints are at these places, as nearly as one lies in a plane. ``way``: where its knee goes out."""
        leg = self.b.legs[k]
        way = None if way is None else tuple(leg.sign * v for v in way)
        d, up, _ = _plane(leg, points[0], to, _trunk(self.b, Pose(*trunk, ()))[leg.above][0], way)
        ways = [_sub(q, p) for p, q in zip(points, points[1:])]
        return Foot(to, turn, tuple(math.atan2(_dot(v, up), _dot(v, d)) for v in ways), tuple(stiff), way, level)

    def flat(self, k: int) -> float:
        """How far a foot is turned, about x, that lies flat ahead: from its last joint, which is as high as it is thick, to where its toes begin, or to its tip."""
        leg = self.b.legs[k]
        if leg.toe in self.b.bones:
            toe = self.b.bones[leg.toe][1]
        else:
            tip = min((p.at for p in self.soles[k]), key=lambda p: p[1], default=_add(leg.rest[-1], AHEAD, .1 * self.b.high))
            toe = (tip[0], tip[1], .3 * leg.rest[-1][2])
        v = _sub(toe, leg.rest[-1])
        long = max(math.hypot(v[1], v[2]), 1e-9)
        return min(math.atan2(v[2], -v[1]) - math.asin(max(-1.0, min(1.0, (toe[2] - leg.thick[-1]) / long))), 0.0)

    def haunch(self, trunk, k: int, out: float, tight: float, back: float) -> Foot:
        """A hind leg folded beside it: the hock on the ground under where the leg hangs, ``back`` behind it as a share of the shin, the knee ahead and ``out`` to the side, the foot
        flat ahead. ``tight``: the angle between thigh and shin that flesh leaves, at least."""
        leg = self.b.legs[k]
        hang = self.hung(trunk, k)
        thigh, shin = leg.longs[0], leg.longs[min(1, len(leg.longs) - 1)]
        hock = leg.joints[min(2, len(leg.joints) - 1)]
        high = 1.05 * leg.thick[hock] + self.hock[k]
        least = math.sqrt(max(thigh * thigh + shin * shin - 2 * thigh * shin * math.cos(tight), 1e-12))
        drop = hang[2] - high
        level = max(back * shin, math.sqrt(max(least * least - drop * drop, 0.0)))
        level = min(level, math.sqrt(max((.97 * (thigh + shin)) ** 2 - drop * drop, 0.0)))
        side = hang[0] + .35 * (leg.rest[-1][0] - hang[0]) + leg.side * .10 * thigh * out
        heel = (side, hang[1] + level, high)
        way = _unit((leg.side * out, -1.0, .15))  # of the knee
        line = _sub(heel, hang)
        far, line = max(_long(line), 1e-6), _unit(line)
        across = _unit(_add(way, line, -_dot(way, line)))
        lean = math.acos(max(-1.0, min(1.0, (thigh ** 2 + far ** 2 - shin ** 2) / (2 * thigh * far))))
        knee = _add(_add(hang, line, math.cos(lean) * thigh), across, math.sin(lean) * thigh)
        turn = (self.flat(k), 0.0, 0.0)
        if len(leg.longs) > 2:  # what is beyond the hock lies on the ground
            low = self.sole(k, turn, 1.0)
            end = (heel[0], heel[1] - math.sqrt(max(leg.longs[2] ** 2 - (heel[2] - low) ** 2, 0.0)), low)
            return self.through(trunk, k, (hang, knee, heel, end), end, turn, (1.0, 1.0, 1.0), way, 1.0)
        end = (heel[0], heel[1], self.sole(k, turn, 1.0))
        return self.through(trunk, k, (hang, knee, end)[: len(leg.joints)], end, turn, (1.0,) * len(leg.longs), way, 1.0)

    def props(self, trunk, k: int) -> Foot:
        """A front leg that stays where it stands under a trunk that is raised or lowered before: what lies above its upper arm goes with the trunk as far as the rest then reaches the ground."""
        leg, rest = self.b.legs[k], self.rest[k]
        e = leg.elbow
        if e is None or e < 2 or len(leg.longs) - e + 1 < 2:
            return rest
        hang, R = self.hung(trunk, k), _trunk(self.b, Pose(*trunk, ()))[leg.above][0]
        lean = math.atan2(R[2][1], R[2][2])
        arm, fore = leg.longs[e - 1], sum(leg.longs[e:])
        for much in (.8, .6, .4, .2, 0.0):
            at, through = hang, [hang]
            for n in range(e - 1):
                w = leg.ways[n] - much * lean
                at = _add(at, (0.0, -math.cos(w) * leg.longs[n], math.sin(w) * leg.longs[n]))
                through.append(at)
            v = _sub(rest.to, at)
            far = math.hypot(v[1], v[2])
            if far < .985 * (arm + fore):
                break
        else:
            return rest
        w = math.atan2(v[2], -v[1]) - math.acos(max(-1.0, min(1.0, (arm * arm + far * far - fore * fore) / (2 * arm * far))))  # the elbow out behind
        through.append(_add(at, (0.0, -math.cos(w) * arm, math.sin(w) * arm)))
        v = _unit(_sub(rest.to, through[-1]))
        for long in leg.longs[e:]:
            through.append(_add(through[-1], v, long))
        return self.through(trunk, k, through, rest.to, rest.turn, rest.stiff, None)

    def forearm(self, trunk, k: int) -> Foot:
        """A front leg that lies: the elbow on the ground under the shoulder, forearm and paw flat ahead of it."""
        leg = self.b.legs[k]
        hang = self.hung(trunk, k)
        e = leg.elbow
        if e is None:
            return self.rest[k]
        low = leg.thick[leg.joints[e]]
        R = _trunk(self.b, Pose(*trunk, ()))[leg.above][0]
        lean = math.atan2(R[2][1], R[2][2])
        at, through = hang, [hang]
        for n in range(e - 1):  # what goes with the trunk
            w = leg.ways[n] - .8 * lean
            at = _add(at, (0.0, -math.cos(w) * leg.longs[n], math.sin(w) * leg.longs[n]))
            through.append(at)
        arm = leg.longs[e - 1]
        drop = max(at[2] - low, 0.0)
        w = -math.pi + math.asin(min(drop / arm, .985)) if drop < .985 * arm else -math.pi / 2 - .17  # behind the shoulder
        elbow = _add(at, (0.0, -math.cos(w) * arm, math.sin(w) * arm))
        turn = (self.flat(k), 0.0, 0.0)
        end = self.sole(k, turn, 1.0)
        rest = sum(leg.longs[e:])
        dive = max(-.9, min(.2, math.asin(max(-1.0, min(1.0, (end - elbow[2]) / rest)))))
        to = (hang[0] + .6 * (leg.rest[-1][0] - hang[0]), elbow[1] - math.cos(dive) * rest, end)
        through.append(elbow)
        for long in leg.longs[e:]:
            through.append(_add(through[-1], (0.0, -math.cos(dive), math.sin(dive)), long))
        return self.through(trunk, k, through, to, turn, (*[3.0] * (e - 1), *[1.0] * (len(leg.longs) - e + 1)), None, 1.0)

    def under(self, trunk, k: int) -> Foot:
        """A front leg folded under the breast: the forearm ahead of the elbow, the wrist on the ground, and what is beyond it back under the forearm."""
        leg = self.b.legs[k]
        hang, e = self.hung(trunk, k), leg.elbow
        if e is None or len(leg.longs) - e < 2:  # no joint to fold there
            return self.forearm(trunk, k)
        wrist, end = leg.thick[leg.joints[e + 1]], leg.thick[-1]
        low = 2.0 * wrist + leg.thick[leg.joints[e]]
        at, through = hang, [hang]
        R = _trunk(self.b, Pose(*trunk, ()))[leg.above][0]
        lean = math.atan2(R[2][1], R[2][2])
        for n in range(e - 1):
            w = leg.ways[n] - .8 * lean
            at = _add(at, (0.0, -math.cos(w) * leg.longs[n], math.sin(w) * leg.longs[n]))
            through.append(at)
        arm, fore, beyond = leg.longs[e - 1], leg.longs[e], sum(leg.longs[e + 1:])
        drop = max(at[2] - low, 0.0)
        w = -math.pi + math.asin(min(drop / arm, .985)) if drop < .985 * arm else -math.pi / 2 - .17
        elbow = _add(at, (0.0, -math.cos(w) * arm, math.sin(w) * arm))
        dive = -math.asin(max(-1.0, min(1.0, (elbow[2] - wrist) / fore)))
        knee = _add(elbow, (0.0, -math.cos(dive) * fore, math.sin(dive) * fore))
        rise = math.asin(max(-1.0, min(1.0, (end - knee[2]) / beyond)))
        to = (hang[0] + .7 * (leg.rest[-1][0] - hang[0]), knee[1] + math.cos(rise) * beyond, end)
        way = math.pi - rise
        by = _within(way - leg.ways[-1])
        by = by - 2 * math.pi if by > 0 else by  # it goes back the way that a wrist bends
        turn = (_nod(by) + .5, 0.0, 0.0)
        through += [elbow, knee]
        for long in leg.longs[e + 1:]:
            through.append(_add(through[-1], (0.0, math.cos(rise), math.sin(rise)), long))
        return self.through(trunk, k, through, (to[0], to[1], max(end, self.sole(k, turn))), turn, (*[3.0] * (e - 1), *[1.0] * (len(leg.longs) - e + 1)), None)


    # -- the way there --
    def clear(self, trunk, k: int, foot: Foot, least: float) -> Foot:
        """A foot on its way ahead that is as far from where its leg hangs as that is when folded as tight as flesh lets it, or as at the end of its way,
        ``least``: a breast that comes down before it is out drives it on."""
        longs = self.b.legs[k].longs
        if len(longs) != 2:
            return foot
        a, b = longs
        near, hang = min(math.sqrt(a * a + b * b - 2 * a * b * math.cos(math.radians(36))), .97 * least), self.hung(trunk, k)
        x, y, z = _sub(foot.to, hang)
        if x * x + y * y + z * z >= near * near:
            return foot
        return foot._replace(to=(foot.to[0], hang[1] - math.sqrt(max(near * near - x * x - z * z, 0.0)), foot.to[2]))

    def pivot(self, k: int) -> Vec:
        """What of a foot stays where it is as that is raised behind: where its toes begin, or the foremost of it that is on the ground."""
        if (toe := self.b.legs[k].toe) in self.b.bones and not self.hooves:
            return self.b.bones[toe][1]
        low = min((p.at[2] for p in self.soles[k]), default=0.0)
        its = [p.at for p in self.soles[k] if p.at[2] < low + .03 * self.b.high]
        return min(its, key=lambda p: p[1], default=self.b.legs[k].rest[-1])

    def between(self, k: int, to: Foot, goes: float, turns: float, folds: float, lift: float) -> Foot:
        """A leg on its way from how it stands: how far its foot has gone and is turned, and how far it is folded; ``lift``: how high it comes."""
        leg, pivot = self.b.legs[k], self.pivot(k)
        arm = _sub(leg.rest[-1], pivot)
        there = _sub(to.to, _turn(_euler(*to.turn), arm))
        now = tuple(_mix(p, q, goes) for p, q in zip(pivot, there))
        turn = tuple(v * turns for v in to.turn)
        at = _add(now, _turn(_euler(*turn), arm))
        at = (at[0], at[1], max(at[2], self.sole(k, turn, to.level) - self.gap[k] * goes) + 4 * lift * goes * (1 - goes))
        wanted = tuple(w + _within(v - w) * folds for w, v in zip(leg.angles, to.wanted))
        return Foot(at, turn, wanted, tuple(_mix(1.0, v, folds) for v in to.stiff), None if to.way is None else tuple(v * folds for v in to.way), to.level)

    def tail(self, trunk) -> list[Vec]:
        """The turns of the bones of its tail with which it lies along the ground from where it comes to that, and none of its skin in it."""
        b, over = self.b, list(self.round)
        if not b.tail or b.tip is None:
            return []
        out = self._laid(trunk, over)
        for _ in range(6):
            its, bones = [[] for _ in over], _made(b, Pose(*trunk, tuple(self.rest)), out).bones
            for q, p in zip(self.tail_skin, _skinned(b, bones, self.tail_skin)):
                its[b.tail.index(b._heavy(q))].append(p[2])
            low = [max(-sorted(v)[len(v) // 12], 0.0) if v else 0.0 for v in its]  # single hairs give way
            if max(low) < .004 * b.high:
                break
            over = [v + max(low[i], low[min(i + 1, len(low) - 1)]) for i, v in enumerate(over)]  # where one ends the next begins
            out = self._laid(trunk, over)
        return out

    def _laid(self, trunk, over: Sequence[float]) -> list[Vec]:
        """Its tail with the end of each of its bones at least so high ``over`` the ground."""
        b, out = self.b, []
        rest = [b.bones[n][1] for n in b.tail] + [b.tip]
        it = _trunk(b, Pose(*trunk, ()))
        up = b.bones[b.tail[0]][0]
        own = R = it[up][0] if up in it else it["hips"][0]
        p = _add(it[up][1] if up in it else it["hips"][1], _turn(R, _sub(rest[0], b.bones[up][1])))
        for q, r, thick in zip(rest, rest[1:], over):
            v = _turn(own, _sub(r, q))  # as its trunk has it, whatever the bones before it had to do
            flat, by = math.hypot(v[0], v[1]), 0.0
            low = thick - p[2]
            if v[2] < low:  # raised about its own root until its end is on the ground
                long = max(_long(v), 1e-9)
                lean, least = math.atan2(v[2], max(flat, 1e-9) if v[1] >= 0 else -flat), math.asin(max(-1.0, min(1.0, low / long)))
                by = _within(least - lean)
            local = _mul(_back(R), _mul(_euler(by), own))
            out.append(_angles(local))
            R = _mul(R, local)
            p = _add(p, _turn(R, _sub(r, q)))
        return out

    def settled(self, end: tuple, feet) -> tuple[tuple, list[Foot]]:
        """The end of a word with all of the body on the ground and none of it in it: its hips and its breast each as low as their own skin has them. ``feet``: the legs,
        for a trunk."""
        b = self.b
        for turn in range(16):
            trunk = self.trunk(*end)
            legs = feet(trunk)
            made = _made(b, Pose(*trunk, tuple(legs)))
            skin = _skinned(b, made.bones, self.body_skin)
            up = [-v if v < 1e8 else 0.0 for v in self._lowest(self._pressed(skin, self.body_skin), trunk, 3)]
            root = b.bones[b.tail[0]] if b.tail else None
            if root is not None and root[0] in made.bones:  # where its tail comes out stays over it as well
                R, p = made.bones[root[0]]
                up[0] = max(up[0], .03 * b.high - _add(p, _turn(R, _sub(root[1], b.bones[root[0]][1])))[2])
            part = 1.0 if turn < 2 else .35  # a leg folds as the hips go down, so what is under them goes further than they
            end = (end[0] + part * up[0], end[1] + part * up[1], *end[2:])
            if self.arches:  # what sags between keeps a breast off the ground: the back is rounded over it
                chest = sorted(p[2] for p, q in zip(skin, self.body_skin) if b._heavy(q) in b.trunk and abs(q.at[1] - b.withers[1]) < .22 * b.stride)
                bend = max(-.4, min(0.0, end[3] - .5 * ((chest[min(3, len(chest) - 1)] if chest else 0.0) - .045 * b.high) / b.stride))
                up.append(b.stride * (bend - end[3]))
                end = (*end[:3], bend, *end[4:])
            for k in (2, 3):
                low = sorted(p[2] for p in _skinned(b, made.bones, self.shank[k]))
                more = max(-low[min(len(low) // 20, len(low) - 1)], -self.hock[k]) if low else 0.0
                self.hock[k] = min(self.hock[k] + more, .6 * b.legs[k].longs[-1])
                up.append(more)
            if max(map(abs, up)) < .002 * b.high:
                break
        trunk = self.trunk(*end)
        return end, self.down(trunk, feet(trunk))

    def down(self, trunk, legs: list[Foot]) -> list[Foot]:
        """The feet with their skin on the ground: what a joint takes along of the leg above it isn't where the foot alone would have it."""
        self.gap = [0.0] * 4
        for _ in range(3):
            made = _made(self.b, Pose(*trunk, tuple(legs)))
            for k, leg in enumerate(self.b.legs):
                if legs[k].to != self.rest[k].to and self.feet_skin[k]:
                    low = min(p[2] for p in _skinned(self.b, made.bones, self.feet_skin[k]))
                    by = max(-.06, min(.06, (self.gap[k] + low) / self.b.high)) * self.b.high - self.gap[k]
                    self.gap[k] += by
                    legs[k] = legs[k]._replace(to=(*legs[k].to[:2], legs[k].to[2] - by))
        return legs

    def _pressed(self, skin: Sequence[Vec], some: Sequence[Point]) -> list[Vec]:
        """Its skin as it is on the ground: a heavy hind end lies flat there, by as much as it ``gives``."""
        if not self.gives:
            return list(skin)
        b, middle = self.b, (self.b.hang[1] + self.b.withers[1]) / 2
        return [(p[0], p[1], p[2] + self.gives * _eased(q.at[1], middle - .25 * b.stride, middle)) if b._heavy(q) in b.trunk else p for p, q in zip(skin, some)]

    #: By how much the flesh under its hind end is pressed flat as that lies on the ground: a stout one's, that hangs so deep between its folded legs that its rump would stay up on it.
    gives = 0.0
    #: Whether its breast is held up, on its forelegs: then what is in the ground comes up by its hips alone.
    props_up = False
    #: Whether its back is rounded so that breast and belly both lie.
    arches = False

    def _lowest(self, skin: Sequence[Vec], trunk, nth: int = 0) -> tuple[float, float]:
        """How high its skin is over the ground behind and before, each by the lowest but so many, for a few may be stray ones; as heights of its hips and its breast."""
        h, w = self.hung(trunk, 2)[1], self.hung(trunk, 0)[1]
        if self.props_up:
            its = sorted(p[2] / min(1.0 - (h - p[1]) / max(h - w, 1e-6), 1.0) for p in skin if h - p[1] < .6 * (h - w))
            return its[min(nth, len(its) - 1)] if its else 1e9, 0.0
        its = [sorted(p[2] for p in skin if (p[1] > (h + w) / 2) == behind) for behind in (True, False)]
        return tuple(v[min(nth, len(v) - 1)] if v else 1e9 for v in its)

    def course(self, moments) -> list[tuple[Pose, list[Vec], list[float]]]:
        """Each of the moments made whole: no trunk in the ground, its head level and its tail laid. ``moments``: for each the trunk's six numbers and its legs."""
        b, out = self.b, []
        for (hips, front, *how), feet in moments:
            for _ in range(3):
                trunk = self.trunk(hips, front, *how)
                behind, before = self._lowest(self._pressed(_skinned(b, _trunk(b, Pose(*trunk, ())), self.trunk_skin), self.trunk_skin), trunk)
                if min(behind, before) >= 0:
                    break
                hips, front = hips - min(behind, 0.0), front - min(before, 0.0)
            for _ in range(8):  # and no knee: they are folded between hips and feet
                trunk = self.trunk(hips, front, *how)
                its = sorted(p[2] for p in _skinned(b, _made(b, Pose(*trunk, tuple(feet))).bones, self.haunches))
                if not its or its[2] > -.01 * b.high:
                    break
                hips -= .4 * its[2]
            pose = Pose(*trunk, tuple(feet))
            out.append((pose, self.tail(trunk), [-(trunk[1][0] + trunk[2][0]) / (len(b.neck) + 1)] * len(b.over)))
        return out


def _paws(plan: Plan, lies: bool):
    """How one on paws gets there: it goes down behind first, its feet stepping in under it, and then its forelegs walk out ahead and its breast comes down between them, or stay."""
    b = plan.b
    high = b.high
    if lies:
        plan.arches = True
        rump = [p.at[2] for p in b.skin if b._heavy(p) == "hips"]
        plan.gives = .4 * max((max(rump) - min(rump) if rump else 0.0) - .9 * high, 0.0)
        # Its forearms lie ahead of it by themselves (``forearm``), so what is on them holds up no breast.
        fore = {n for leg in b.front if leg.elbow is not None for n in leg.bones[leg.joints[leg.elbow]:]}
        plan.body_skin = [p for p in plan.body_skin if b._heavy(p) not in fore]
        end = (plan.folded, .98 * b.deep, .10 * b.stride, 0.0, 0.0, 0.0)
        end, feet = plan.settled(end, lambda trunk: [plan.forearm(trunk, k) for k in (0, 1)] + [plan.haunch(trunk, k, .9, math.radians(32), .12) for k in (2, 3)])
    else:
        plan.props_up = True
        legs = lambda trunk: [plan.props(trunk, k) for k in (0, 1)] + [plan.haunch(trunk, k, .6, math.radians(32), -.05) for k in (2, 3)]  # noqa: E731
        end = (plan.folded, .96 * b.withers[2], 0.0, .30, 0.0, 0.0)
        for _ in range(4):  # over its front feet, and no higher than its legs are long; one whose haunches are down as it stands rises before
            end, feet = plan.settled(end, legs)
            back = _long(_sub(b.withers, b.hang))  # and its back no steeper than such a one sits
            end = (end[0], min(max(end[0] + .7 * back, .96 * b.withers[2]), 1.3 * b.withers[2], max(end[0] + .78 * back, .87 * b.withers[2])), *end[2:])
            trunk = plan.trunk(*end)
            back = plan._hang(_trunk(b, Pose(*trunk, ())), b.front)[1] - b.withers[1] - .04 * high
            room = min(math.sqrt(max((.985 * leg.long) ** 2 - (plan.hung(trunk, k)[1] - leg.rest[-1][1]) ** 2, 0.0)) + leg.rest[-1][2] - plan.hung(trunk, k)[2] for k, leg in enumerate(b.front))
            end = (end[0], end[1] + min(room, 0.0), end[2] + back, *end[3:])
        feet = plan.down(plan.trunk(*end), legs(plan.trunk(*end)))
    moments, last = [], plan.trunk(*end)
    for i in range(1, STEPS + 1):
        t = i / STEPS
        if lies:
            behind, before, on, bow = _eased(t, .0, .62), _eased(t, .28, 1.0), _eased(t, .05, .95), .25 * math.sin(math.pi * _eased(t, 0.0, 1.0)) + end[3] * _eased(t, .4, 1.0)
            steps = (.46, .74), (.62, .92), (.06, .40), (.24, .60)
        else:
            behind, before, on = _eased(t, .0, .92), _eased(t, .1, 1.0), _eased(t, .05, .95)
            bow = end[3] * behind
            steps = (0.0, 1.0), (0.0, 1.0), (.18, .60), (.42, .88)
        now = (_mix(high, end[0], behind), _mix(b.withers[2], end[1], before), _mix(0.0, end[2], on), bow, 0.0, 0.0)
        legs = []
        for k, to in enumerate(feet):
            goes = _eased(t, *steps[k])
            if k < 2:
                foot = plan.between(k, to, goes, goes, goes if lies else before, .10 * high if lies else 0.0)
                legs.append(plan.clear(plan.trunk(*now), k, foot, _long(_sub(to.to, plan.hung(last, k)))) if goes else foot)
            else:
                legs.append(plan.between(k, to, goes, behind, behind, .05 * high))
        moments.append((now, legs))
    return plan.course(moments)


def _hooves(plan: Plan):
    """How one on hooves does: down on its wrists first, one after the other, then behind, onto one haunch, its hind legs to the other side."""
    b = plan.b
    high = b.high
    side = 1.0  # to which its hind legs lie
    lean = math.radians(14)
    end = (1.25 * plan.folded, .98 * b.deep, 0.0, 0.0, -side * lean, side * .7 * lean)
    end, feet = plan.settled(end, lambda trunk: [plan.under(trunk, k) for k in (0, 1)] + [plan.haunch(trunk, k, .9 if b.legs[k].side == side else .15, math.radians(35), .15) for k in (2, 3)])
    moments = []
    for i in range(1, STEPS + 1):
        t = i / STEPS
        before, behind = _eased(t, .06, .72), _eased(t, .30, 1.0)
        now = (_mix(high, end[0], behind), _mix(b.withers[2], end[1], before), 0.0, 0.0, end[4] * _eased(t, .5, 1.0), end[5] * _eased(t, .5, 1.0))
        legs = []
        for k, to in enumerate(feet):
            since = ((.02, .44), (.34, .70), (.40, .92), (.48, 1.0))[k]  # one knee, and the other as that is all but down
            goes = _eased(t, *since)
            legs.append(plan.between(k, to, goes, goes, goes, (.10 if k < 2 else .03) * high))
        moments.append((now, legs))
    return plan.course(moments)


def _eats(plan: Plan, mouth: Vec, by: str):
    """How it takes what lies on the ground before its feet: its neck goes down as far as that bends, its breast after it between the forelegs only by what is still wanting,
    and its hind legs stay. Its face comes to the ground steep, and what of it is lowest lies on that. ``by``: the bone that its mouth goes with. The moments, and where its mouth is at the end."""
    b = plan.b
    at = b.bones
    face = _sub(mouth, at["head"][1])
    lean_of_face = math.atan2(face[2], -face[1])
    snout = [p for p in b.skin if b._heavy(p) not in b.neck and (b._heavy(p) == "head" or b._under(b._heavy(p), "head")) and _dot(_sub(p.at, at["head"][1]), _unit(face)) > .6 * _long(face)]

    def made(k: float, turns: float, much: float = 1.0):
        """With ``k``, from 0 to 1, of what helps a neck that is too short: its breast lower, its back bowed, its face steeper, and its neck a little longer."""
        drop = .4 * k * b.withers[2]
        how = b.high, b.withers[2] - much * drop
        ahead = plan._hang(_trunk(b, Pose(*plan.trunk(*how, 0.0, -much * .4 * k), ())), b.hind)[1] - b.hang[1]
        trunk = plan.trunk(*how, ahead, -much * .4 * k)  # its hips stay where they are
        by = much * turns  # of its neck in all, down; and its head for the rest
        lean = trunk[1][0] + trunk[2][0]
        steep = min(-math.radians(55 + 25 * k) - lean_of_face, 0.0)
        over = [by / max(len(b.neck), 1)] * len(b.neck) + [-much * steep - lean - (by if b.neck else 0.0)]
        pose = Pose(*trunk, (*(plan.props(trunk, k) for k in (0, 1)), *plan.rest[2:]))  # its shoulder blades keep to the trunk
        longer = much * .15 * min(3 * k, 1.0)
        return pose, over, _made(b, pose, (), over, longer), longer

    def lowest(it, some) -> float:
        its = sorted(p[2] for p in _skinned(b, it.bones, some))
        low = its[min(3, len(its) - 1)] if its else 0.0
        return min(low, _skinned(b, it.bones, [Point(mouth, ((by, 1.0),))])[0][2]) if some is snout else low

    over_it = max(.03 * b.high, .08 * _long(face))  # a head that comes down swings on a little, and not into the ground
    helps, most = 0.0, min(.5 * len(b.over), 2.1)
    bends = b.sprawls or all(len(leg.longs) > 1 for leg in b.front)  # on forelegs without a joint its breast stays where it is
    while bends and helps < 1 and lowest((it := made(helps, most))[2], snout) > over_it:
        if helps and lowest(it[2], plan.trunk_skin) < .015 * b.high:  # its breast is on the ground
            helps -= .05 * b.sprawls  # of one that is so low from the first it stays as it was
            break
        helps += .05
    while bends and 1 <= helps < 1.4 and lowest((it := made(helps, most))[2], snout) > over_it and lowest(it[2], plan.trunk_skin) > .1 * b.high:
        # Half of its neck may be in its chest, as a generated skeleton has it: what bones it has there bend more, and it goes deeper on its forelegs.
        helps, most = helps + .05, min(most + .1, 1.6)
    lo, hi = 0.0, most
    for _ in range(24):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if lowest(made(helps, mid)[2], snout) > over_it else (lo, mid)
    out = []
    for i in range(1, STEPS + 1):
        pose, over, _, longer = made(helps, hi, _eased(i / STEPS, 0.0, 1.0))
        out.append((pose, plan.tail((pose.shift, pose.turn, pose.bend)), over, longer))
    end = made(helps, hi)[2]
    x = _skinned(b, end.bones, [Point(mouth, ((by, 1.0),))])[0]
    return out if lowest(end, snout) < over_it + .1 * b.high else None, (x[0], x[1], x[2] + b.ground)


def lines(b: Body, course) -> list[str]:
    """What the card says of it."""
    rows: dict[str, list[float]] = {}

    def put(name: str, k: int, v: float) -> None:
        rows.setdefault(name, [0.0] * len(course))[k] = v

    was = {}
    for i, (pose, tail, over, *longer) in enumerate(course):
        made = _made(b, pose, tail, over, *longer)
        for c, v, w, u in zip("xyz", pose.turn, pose.shift, pose.bend):
            put(f"hips turn.{c}", i, v)
            put(f"hips move.{c}", i, w)
            for n in b.spine:
                put(f"{n} turn.{c}", i, u / len(b.spine))
        for n, by in zip(b.over, over):
            put(f"{n} turn.x", i, by)
            if longer and n != b.over[0]:
                for c, v in zip("xyz", _sub(b.bones[n][1], b.bones[b.bones[n][0]][1])):
                    put(f"{n} move.{c}", i, longer[0] * v)
        for n, by in zip(b.tail, tail):
            for c, v in zip("xyz", by):
                put(f"{n} turn.{c}", i, v)
        for leg, foot, fold in zip(b.legs, pose.feet, made.folds):
            end = leg.name.replace("leg", "paw")
            for c, v, w, u in zip("xyz", _sub(fold.points[-1], leg.rest[-1]), foot.turn, foot.way or (0.0, 0.0, 0.0)):
                put(f"{end} move.{c}", i, v)
                put(f"{end} turn.{c}", i, w)
                put(f"{end} bends.{c}", i, u)
            if leg.toe in b.bones:
                put(f"{leg.toe} turn.x", i, -foot.level * foot.turn[0])
            about = max(range(3), key=lambda c: abs(leg.axis[c]))  # of a line what is about its joints' axis is all that counts, so one of the three says it
            for n, v in list(zip(leg.bones, fold.lines))[1:]:
                v = was[n] = v + 2 * math.pi * round((was.get(n, 0.0) - v) / (2 * math.pi))
                put(f"{n} turn.{'xyz'[about]}", i, v / leg.axis[about])
    out = []
    for name, its in rows.items():
        size = b.high if " move." in name else 1.0
        if max(map(abs, its)) > .002 * size:
            out.append(name + " " + " ".join(f"{round(v, 4) + 0.0:g}" for v in its))
    return out


#: What one on hooves answers to the word that it hasn't.
SITS_NOT = 'one on hooves doesn\'t sit on its haunches: it lies down, {"lies": 1}, or stands'
#: And one whose legs go out to its sides.
SPRAWLS_NOT = 'one whose legs go out to its sides doesn\'t sit: it is all but down as it stands; it lies down, {"lies": 1}'


#: And one whose mouth doesn't get there.
EATS_NOT = "its mouth stays {:.2f} m over the ground, for its neck is short and its legs don't fold for it: hold its food up to it"


def in_steps(rows: Sequence[str]) -> list[str]:
    """Lines that say how far a word goes, with where each is after every part of the way."""
    out = []
    for what, much in (row.rsplit(" ", 1) for row in rows):
        single = what[-2:] in (".x", ".y", ".z")  # and not one that has them already
        out.append(f"{what} " + (" ".join(f"{round(float(much) * k / STEPS, 4) + 0.0:g}" for k in range(1, STEPS + 1)) if single else much))
    return out


def words(b: Body, on_hooves: bool) -> dict[str, list[str]]:
    """The lines of ``lies``, and of ``sits`` for one on paws."""
    if on_hooves:
        return {"lies": lines(b, _hooves(Plan(b, True)))}
    return {"sits": lines(b, _paws(Plan(b, False), False)), "lies": lines(b, _paws(Plan(b, False), True))}


def eats(b: Body, on_hooves: bool, mouth: Vec, by: str) -> tuple[list[str] | None, Vec]:
    """The lines of ``eats``, and where its mouth is then, with its face on the ground; no lines where that doesn't come there."""
    course, food = _eats(Plan(b, on_hooves), (mouth[0], mouth[1], mouth[2] - b.ground), by)
    if course is None:
        return None, food
    legs = {n for leg in b.legs for n in (*leg.bones, leg.name.replace("leg", "paw"), leg.toe)} if b.sprawls else ()  # such legs are planned nowhere: they stay as they stand
    return [line for line in lines(b, course) if not any(line.startswith(n + " ") for n in legs)], food


def stride(b: Body) -> float | None:
    """How long the steps of one are against the usual ones, 1, whose legs are too short for those, or stand too far apart as it was made: it would go down between them at each step, by a
    quarter of its height and more. None where they do."""
    usual, down = 1.59, .64  # what the engine's walk has of a leg's height (`palladion.rig.paces`): how far it goes in a round, and for how much of that a foot stands
    legs = [(leg.rest[0][2] - leg.rest[-1][2], leg.long, abs(leg.rest[0][1] - leg.rest[-1][1])) for leg in b.legs]
    half = usual * down / 2 * sum(leg.rest[0][2] for leg in b.legs) / 4
    sinks = max(high - math.sqrt(max(long ** 2 - (off + half) ** 2, 0.0)) for high, long, off in legs)
    if sinks < .25 * b.high:
        return None
    return round(min(max(min(math.sqrt(max(long ** 2 - (high - .065 * b.high) ** 2, 0.0)) for high, long, _ in legs) / half, .4), 1.0), 2)


def breast(b: Body) -> Vec:
    """The lowest of its trunk between its forelegs, that no food may bring into the ground."""
    its = [p.at for p in b.skin if b._heavy(p) in b.trunk and abs(p.at[1] - b.withers[1]) < .25 * b.stride]
    low = min(its, key=lambda p: p[2], default=(0.0, b.withers[1], b.withers[2] - b.deep))
    return low[0], low[1], low[2] + b.ground


def seconds(b: Body) -> dict[str, float]:
    """How long each takes one of its size, as far as nothing else is said: as things fall, by the root of how high it stands."""
    return {"sits": round(max(2.2 * math.sqrt(b.high), .7), 1), "lies": round(max(3.0 * math.sqrt(b.high), 1.0), 1), "eats": round(max(2.0 * math.sqrt(b.high), .8), 1)}
