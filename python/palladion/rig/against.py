"""A body that rests on something with any part of it: `{"left shoulder": {"against": door}}`.

**The part's own outline lies on the thing's face and not in it**, wherever the thing goes, and the body behind the part does what that takes: it leans from its feet,
which stay where they stand, and bends as little as it can. Two things are made of drawings for this. A **skin** (`Skin`): places round what is drawn at a joint, which go with
the figure's bending, and of which the farthest one way is as far as the outline itself goes there. A **face** (`Straight`): where a thing begins, as it goes with that.

`Rests._rested` is a formula of the frame's values and has no memory: the figure as its pose alone has it, how deep its skins then are in the faces, and of all ways to
mend that the one that costs least (weighted least squares), looked at once more from there. So a frame by itself, a shard and a line of the script have the same.

In a pose these are controls like those of a hand's place (`places`): "rests", how much a part is against anything; `("against", face)`, against which; "press", how hard,
and "pushes", how much it works at what is to move."""

from __future__ import annotations

import math
from typing import Callable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.light.form import flattened
from palladion.mobject.frame import Frame
from palladion.mobject.membership import _PROBE, _affine, alone, to_scene

from .chain import Chain
from .parts import Carried, all_along, edge_of, map_of, outline_of, outlines
from .passing import Joined
from .places import GROUND, Follow
from .points import Place
from .reads import NONE3, _script, goes_by, now, world_of
from .skeleton import SIDES, Moves, Placed, _up_from
from .skin import Added
from .under import Under

#: How hard something is pressed that nobody says it of.
PRESS = .3
#: How many places a skin has for each drawing; and what is a corner there, in radians.
PLACES, CORNER = 16, .5
#: How near to a shoulder or a hip something is that belongs to it, against how near to the elbow or the knee: the ball of the joint alone, for the limb turns about that.
BALL = .45
#: What it costs a body whose legs are 1 long to lean from the feet by a radian; to turn at the hips alone; to bend at a joint of the back that carries limbs, and at
#: another, of the neck; and to go so far without leaning, across and up or down.
LEANS, TURNS, BENDS, NODS, SHIFTS, RISES = .5, 1.7, 1.0, 2.5, 14.0, 8.0
#: Of how far it turns with that, what stands on the back beyond the part rights itself by so much, the neck and the head between them.
RIGHTS = .7
#: Who pushes with all they have goes down by so much of the length of the legs, bends forward at the hips by so many radians, and sets the foot that is behind back by so much,
#: over which it is lifted so high; and has done that by such a share of the push.
DOWN, FORWARD, BACK, LIFTED, SOON = .16, .22, .5, .07, .4
#: How often it is looked at anew how far the parts are from their faces.
STEPS = 3
#: How far it leans to stay on what goes away from it, in radians; from here to twice that it comes to stand by itself.
LIMIT = .44
#: An edge that something rests on is straight for at least so much of how large the part is.
STRAIGHT = .8


# -- what a pose says ------------------------------------------------------------------------------------------------------
class Against:
    """What a part rests on: an object, or a joint of another figure."""

    def __init__(self, of):
        self.of = of.__dict__.get("_real", of)

    def __eq__(self, other) -> bool:
        return isinstance(other, Against) and other.of is self.of

    def __hash__(self) -> int:
        return hash(id(self.of))

    def __repr__(self) -> str:
        return repr(self.of)


#: The words of a pose that go with `against`.
WORDS = ("against", "press", "pushes")


def told(name: str, says: Mapping, number: Callable) -> dict:
    """The controls of what a pose says of a part that rests on something."""
    from palladion.mobject.handle import Mobject

    out = {}
    for k, how in (("press", "how hard it lies there"), ("pushes", "how hard it works at what is to move")):
        if k in says:
            v = number(name, says[k])
            if isinstance(v, float) and not 0 <= v <= 1:
                raise ValueError(f"{name!r}: {k!r} is {how}, from 0 to 1, not {v:g}")
            out[name, k] = v
    if "against" not in says:
        return out
    thing = says["against"]
    if thing is None:
        return {(name, "rests"): 0.0}
    if not isinstance(thing, Mobject):
        raise TypeError(f"{name!r}: `against` is what it rests on, an object of the scene or a joint of another figure, not {thing!r}")
    return {(name, "rests"): 1.0, (name, ("against", Against(thing))): 1.0, (name, "press"): PRESS, (name, "pushes"): 0.0} | out


# -- skins -----------------------------------------------------------------------------------------------------------------
class Patch(NamedTuple):
    """Places of one drawing at a part: on which joint, or on which way of bending and by which weights of its values; and what is added to how deep each is."""

    on: str | tuple
    points: np.ndarray
    weights: np.ndarray | None
    more: np.ndarray


class Skin(NamedTuple):
    """The outline round a part. `sharp`: by what how deep a place is is multiplied, for the deepest to count alone."""

    patches: tuple[Patch, ...]
    sharp: float
    size: float


def hull(points: np.ndarray) -> np.ndarray:
    """The corners of the smallest outline without a dent that holds the points, against the clock."""
    p = np.unique(np.round(points, 9), axis=0)
    if len(p) < 3:
        return p
    out = []
    for them in (p, p[::-1]):
        side: list = []
        for q in them:
            while len(side) > 1 and (side[-1][0] - side[-2][0]) * (q[1] - side[-2][1]) - (side[-1][1] - side[-2][1]) * (q[0] - side[-2][0]) <= 0:
                side.pop()
            side.append(q)
        out += side[:-1]
    return np.array(out)


def spread(round_it: np.ndarray, count: int = PLACES) -> tuple[np.ndarray, float]:
    """Places round an outline without a dent, its corners and more where it bends more, and by what how deep each is is multiplied for the log of the sum of their
    exponentials to be how far the outline goes, any way."""
    size = float(np.ptp(round_it, axis=0).max(initial=0)) or 1.0
    if len(round_it) < 3:
        return round_it, 200.0 / size
    way = np.roll(round_it, -1, 0) - round_it
    long, a = np.linalg.norm(way, axis=1), np.arctan2(way[:, 1], way[:, 0])
    turn, near = np.abs(np.angle(np.exp(1j * (a - np.roll(a, 1))))), (long + np.roll(long, 1)) / 2
    corners = round_it[turn > CORNER][:count // 2]
    turn = np.where(turn > CORNER, 0.0, turn)
    step, count = np.sqrt(turn * near) + .15 * near / math.sqrt(size), count - len(corners)
    at, whole = np.cumsum(step) - step / 2, float(step.sum())
    s = np.r_[at[-1] - whole, at, at[0] + whole]
    want = (np.arange(count) + .5) * whole / count
    places = np.r_[corners, np.stack([np.interp(want, s, np.r_[round_it[-1, k], round_it[:, k], round_it[0, k]]) for k in (0, 1)], 1)]
    first = 2 * math.pi * count ** 2 / whole ** 2  # what is right on a round
    return places, min((first * k for k in (1, 2, 4, 8)), key=lambda sharp: off_by(places, counted(places, round_it, sharp), round_it, sharp) + 2e-4 * size * sharp / first)


#: The ways by which a skin is made.
_WAYS = np.stack([f(np.linspace(0, 2 * math.pi, 128, endpoint=False)) for f in (np.cos, np.sin)])


def counted(places: np.ndarray, round_it: np.ndarray, sharp: float) -> np.ndarray:
    """What is added to how deep each place is, for `spread`'s sum to be right every way."""
    by = np.exp(np.clip(sharp * (places @ _WAYS - (round_it @ _WAYS).max(0)), -60, 60)).T  # what each place adds to each way's sum, which is to be 1
    counts = np.ones(len(places))
    for _ in range(200):
        counts *= (by.T @ (1 / np.maximum(by @ counts, 1e-30))) / np.maximum(by.sum(0), 1e-30)
    return np.log(np.maximum(counts, 1e-9)) / sharp


def off_by(places: np.ndarray, more: np.ndarray, round_it: np.ndarray, sharp: float) -> float:
    """How far that is from right at the most."""
    d = places @ _WAYS + more[:, None]
    most = d.max(0)
    return float(np.abs(most + np.log(np.exp(sharp * (d - most)).sum(0)) / sharp - (round_it @ _WAYS).max(0)).max())


# -- faces -----------------------------------------------------------------------------------------------------------------
class Straight(NamedTuple):
    """A straight side of a thing: two places on it and one beside it, on the side that is rested on, in the coordinates of the object that has them. `toward`: the sign of the figure's x
    to which it lies from there."""

    of: object
    a: tuple
    b: tuple
    out: tuple
    toward: int = 1

    def there(self, inwards: Callable) -> "Plane":
        """As it stands in the coordinates to which `inwards` takes a place of the scene."""
        m = world_of(self.of)
        (ax, ay), (bx, by), (ox, oy) = (inwards((m[0] * p[0] + m[2] * p[1] + m[4], m[1] * p[0] + m[3] * p[1] + m[5])) for p in (self.a, self.b, self.out))
        tx, ty = bx - ax, by - ay
        long = X.sqrt(tx * tx + ty * ty + 1e-18)
        nx, ny = -ty / long, tx / long
        side = X.where(nx * (ox - ax) + ny * (oy - ay) < 0, -1.0, 1.0)
        return Plane((ax, ay), (side * nx, side * ny))


class Plane(NamedTuple):
    """A face where it is straight: a place on it, and the way out of it."""

    at: tuple
    out: tuple

    def depth(self, p: tuple):
        """How deep a place is in it, below 0 outside."""
        return (self.at[0] - p[0]) * self.out[0] + (self.at[1] - p[1]) * self.out[1]


def face_of(thing, near: Sequence[float], size: float, what: str) -> Straight:
    """The side of a thing that is towards a place of the scene, all as it is at this line of the script. `size`: how large the part is that is there."""
    if isinstance(thing, Place):
        raise NotImplementedError(f"{what}: it can't rest on {thing!r} yet, a part of a figure")
    paths, near, best = outlines(thing), np.asarray(near, float), None
    if not paths:
        raise ValueError(f"{what}: {thing!r} has no outline to rest on")
    for h in paths:
        node, live = h.node, getattr(h, "_expression_path", False)
        M, t = stands(h)
        if live:  # its ends or its corners go by values
            points = list(zip(node.points[::2], node.points[1::2]))
            lines = [now(points, f"where {thing!r} is")]
        elif isinstance(node.points, tuple) or getattr(h, "_bent", None) is not None:
            raise NotImplementedError(f"{what}: it can't rest on {thing!r} yet, whose outline bends")
        else:
            points, lines = None, flattened(node.verbs, node.points)
        for line in lines:
            seen = line @ M.T + t
            closed = len(line) > 2 and np.linalg.norm(line[0] - line[-1]) < 1e-9 * (1 + np.abs(line).max())
            for i, j in straight(seen):
                p, way = seen[i], seen[j] - seen[i]
                long = float(np.linalg.norm(way))
                far = float(np.linalg.norm(p + np.clip((near - p) @ way / max(long, 1e-12) ** 2, 0, 1) * way - near))
                if long < STRAIGHT * size or best is not None and far >= best[0] - 1e-9:
                    continue
                left = np.array([-way[1], way[0]]) / long
                if closed:  # out is away from what it holds
                    side = -1.0 if _holds(seen, p + .5 * way + left * 1e-4 * long) else 1.0
                else:
                    side = 1.0 if (near - p) @ left >= 0 else -1.0
                ends = (points[i], points[j]) if live else (tuple(line[i].tolist()), tuple(line[j].tolist()))
                best = far, h, ends, np.linalg.solve(M, left * side * .5 * long).tolist()
    if best is None:
        raise NotImplementedError(f"{what}: no side of {thing!r} is straight for as long as what is to rest there is large")
    _, h, (a, b), off = best
    return Straight(h, a, b, tuple(.5 * (a[k] + b[k]) + off[k] for k in (0, 1)))


def stands(h) -> tuple[np.ndarray, np.ndarray]:
    """The map to the scene from an object's own coordinates, as it is at this line of the script."""
    state = _script()
    groups = Frame((h if state is None else state.state(h)).node).map_groups([(_PROBE.copy(), NONE3)])
    (a, off), = groups if alone(h) else to_scene(h, groups)
    A, b = _affine(a, off)
    numbers = now([*np.asarray(A)[:2, :2].flat, *b[:2]], f"where {h!r} is")
    return numbers[:4].reshape(2, 2), numbers[4:]


def straight(line: np.ndarray, off: float = 1e-4) -> list[tuple[int, int]]:
    """The straight pieces of an outline, each by the numbers of its first and its last place."""
    size = float(np.ptp(line, axis=0).max()) or 1.0

    def in_line(them: np.ndarray) -> bool:
        way = them[-1] - them[0]
        long = float(np.hypot(*way))
        return long > 1e-12 and np.abs((them - them[0]) @ (-way[1], way[0])).max() <= off * size * long

    out, a = [], 0
    while a < len(line) - 1:
        b = a + 1
        while b + 1 < len(line) and in_line(line[a:b + 2]):
            b += 1
        out.append((a, b))
        a = b
    if len(out) > 1 and np.allclose(line[0], line[-1]):  # one that goes on over the start
        (a, b), (c, d) = out[0], out[-1]
        if in_line(np.r_[line[c:d], line[a:b + 1]]):
            out = [(c, b), *out[1:-1]]
    return out


def _holds(line: np.ndarray, at: np.ndarray) -> bool:
    """Whether a closed line has a place inside."""
    a, b = line, np.roll(line, -1, 0)
    on = (a[:, 1] > at[1]) != (b[:, 1] > at[1])
    x = a[on, 0] + (at[1] - a[on, 1]) * (b[on, 0] - a[on, 0]) / (b[on, 1] - a[on, 1])
    return int((x > at[0]).sum()) % 2 == 1


# -- the body --------------------------------------------------------------------------------------------------------------
class _Contact(NamedTuple):
    """A part on a face: the joint that it is of, its skin, where the face is, by how much it is on that, how hard it is pressed and how much it works at it; and to
    which side of the figure that lies."""

    joint: str
    skin: Skin
    face: Plane
    much: object
    press: object
    pushes: object
    toward: int


class _Way(NamedTuple):
    """One thing the body can do to come to a face, and what it costs: it leans from its feet, it turns what hangs from a joint, or it goes "across" or "up"."""

    kind: str
    joint: str | None
    cost: float


def _ease(u):
    u = X.clip(u, 0.0, 1.0)
    return u * u * (3 - 2 * u)


def _about(p: tuple, at: tuple, turn) -> tuple:
    """A place turned about another."""
    c, k = X.cos(turn), X.sin(turn)
    return at[0] + c * (p[0] - at[0]) - k * (p[1] - at[1]), at[1] + k * (p[0] - at[0]) + c * (p[1] - at[1])


class Rests:
    """What a figure does whose poses have parts of it against things."""

    def _begin_rests(self) -> None:
        self._faces: dict = {}  # the side of each thing that a part of it has rested on, by the part and the thing
        self._skins: tuple = None, {}  # of each joint that has rested on something, for the drawings that the figure has
        self._set_back: dict = {}  # by how much it sets a foot back to push
        self._reached_for: Mapping = {}  # what its hands and feet reach for in the pose that was worked out last

    def _joints_of(self, name: str) -> tuple[str, ...]:
        """The joints whose drawings are the part of that name."""
        return (name,) if name in self.skeleton.rest else tuple(self.skeleton.find(name))

    def _face_to(self, name: str, of: Against) -> None:
        """Finds the side of a thing that a part is to rest on: the one that is towards it at the line of the script that first says so."""
        real = self._itself
        if (name, of) in real._faces:
            return
        if real._views is not None:
            raise NotImplementedError(f"{name!r}: a figure that is drawn from several sides can't rest on anything yet")
        joints = real._joints_of(name)
        at = now([v for j in joints for v in real._places[j].get_center()[:2]], f"where {name!r} is").reshape(-1, 2).mean(0)
        face = face_of(of.of, at, max(real._skin(j).size for j in joints) * real._size(), repr(name))
        way = now([face.there(lambda p: real._inwards(p, captured=False, live=True)).out[0]], f"where {of!r} is")[0]
        real._faces[name, of] = face._replace(toward=1 if way <= 0 else -1)

    # -- its skin ----------------------------------------------------------------------------------------------------------
    def _skin(self, joint: str, or_none: bool = False) -> Skin | None:
        if self._build is None:
            self._settle()
        if self._skins[0] is not self._build or self._build is None:
            self._skins = self._build, {}
        if joint not in self._skins[1]:
            self._skins[1][joint] = self._skin_of(joint)
        if (got := self._skins[1][joint]) is None and not or_none:
            raise ValueError(f"{joint!r}: nothing is drawn there that could rest on anything")
        return got

    def _skin_of(self, joint: str) -> Skin | None:
        """The places round what is drawn at a joint: of each drawing those nearer to it than to any other joint that the drawing goes with. What lies on the body belongs to
        the joints of the back, and at a shoulder to the shoulder too."""
        s, loose, found = self.skeleton, {*self._loose}, {}
        limbs = s.limbs()
        firsts = {next((j for j in s.own[c] if s.parent[j] is not None), None) for c in s.chains if c.startswith(SIDES)}
        tops = lambda on: [j for c in s.carries.values() if c.on in on for j in c.tops] if joint in limbs else []  # noqa: E731

        def keep(on, points: np.ndarray, among: Sequence[str]) -> None:
            if joint not in among:
                return
            far = np.stack([np.linalg.norm(points - s.rest[j], axis=1) / (BALL if j in firsts else 1.0) for j in among])
            mine = points[far[list(among).index(joint)] <= far.min(0) * (1 + 1e-6) + 1e-9]  # of two in one place, as from the side, both have it
            if len(mine) > 2 and np.ptp(mine, axis=0).max() > 1e-6:
                found.setdefault(on, []).append(mine)

        for (on, *_), laid in self._laid.items():
            if laid.elsewhere is not None or not (drawn := laid.drawn(self)):
                continue
            points = np.concatenate([d.along if d.edge is None else d.edge for d in drawn])
            if isinstance(on, str):
                names = list(self._moved_by[laid.how][0])
                if not loose & {*names[1:]}:
                    keep(laid.how, points, names + [j for j in tops(names) if j not in names])
            else:
                by = {j for n in on for j in (self._marks[n].by if n in self._marks else (n,))}
                if not by & loose:
                    among = [j for j in s.order if j in by or j in s.carriers and by & {*s.carriers}]
                    keep(laid.how, points, among + [j for j in tops(among) if j not in among])
        for h in self.get_family():
            if isinstance(h, Carried) and h._joint.rig is self and h._joint.name == joint:
                keep(joint, _carried(h, s.rest[joint]), [joint])
        if not found:
            return None
        rounds = {on: hull(np.concatenate(them)) for on, them in found.items()}
        places = {on: spread(line) for on, line in rounds.items()}
        sharp = max(k for _, k in places.values())
        patches = tuple(Patch(on, p, None if isinstance(on, str) else np.asarray(self._own_way(on).weights(p), float), counted(p, rounds[on], sharp)) for on, (p, _) in places.items())
        return Skin(patches, sharp, float(np.ptp(np.concatenate([*rounds.values()]), axis=0).max()))

    def _own_way(self, how):
        """A way of bending without what the body does besides."""
        way = self._columns[how][0]
        while isinstance(way, (Joined, Under, Added)):
            way = way.first if isinstance(way, Added) else way.own
        return way

    def _skin_at(self, skin: Skin, placed: Mapping[str, Placed]) -> list[tuple]:
        """Where the places of a skin are in a pose, `placed` its joints, and what is added to how deep each is."""
        out = []
        for on, points, weights, more in skin.patches:
            if weights is None:
                j, c, k = placed[on], X.cos(X.lift(placed[on].turn)), X.sin(X.lift(placed[on].turn))
                out += [(j.x + c * dx - k * dy, j.y + k * dx + c * dy, m) for (dx, dy), m in zip((points - self.skeleton.rest[on]).tolist(), more.tolist())]
                continue
            way, (names, tip, turned) = self._own_way(on), self._moved_by[on]
            if isinstance(way, Chain):
                at = [placed[n][:2] for n in names]
                if tip:
                    last = placed[names[-1]]
                    c, k = X.cos(X.lift(last.turn - turned)), X.sin(X.lift(last.turn - turned))
                    at.append((last.x + tip[0] * c - tip[1] * k, last.y + tip[0] * k + tip[1] * c))
                values = way.moves(at)
            else:
                values = [tuple(a - float(b) for a, b in zip(self._mark_in(n, placed), rest)) for n, rest in zip(names, way.rest)]
            for p, row, m in zip(points.tolist(), weights.tolist(), more.tolist()):
                mine = [(w, v) for w, v in zip(row, values) if abs(w) > 1e-6]
                out.append((*(sum((w * v[k] for w, v in mine), p[k]) for k in (0, 1)), m))
        return out

    def _mark_in(self, name: str, placed: Mapping[str, Placed]) -> tuple:
        """Where a mark is in a pose, by what it is on."""
        if name not in self._marks:
            return placed[name][:2]
        m, x, y = self._marks[name], 0.0, 0.0
        for on, share in m.by.items():
            j, (rx, ry) = placed[on], self._rest(on)
            dx, dy, c, k = m.at[0] - rx, m.at[1] - ry, X.cos(X.lift(j.turn)), X.sin(X.lift(j.turn))
            x, y = x + share * (j.x + c * dx - k * dy), y + share * (j.y + k * dx + c * dy)
        return x, y

    # -- what the body does ------------------------------------------------------------------------------------------------
    def _contacts(self) -> list[_Contact]:
        """What of it is on what, as its poses say it."""
        read = lambda *c: self._said[c].node.read("value", 0) if c in self._said else 0.0  # noqa: E731
        out = []
        for name, what in self._said:
            if what[0] != "against":
                continue
            face = self._faces[name, what[1]].there(lambda p: self._inwards(p, captured=False, live=True))
            much = read(name, "rests") * read(name, what)
            toward = self._faces[name, what[1]].toward
            out += [_Contact(j, self._skin(j), face, much, read(name, "press"), read(name, "pushes"), toward) for j in self._joints_of(name)]
        return out

    def _touch(self, contact: _Contact, placed: Mapping[str, Placed]) -> tuple:
        """How deep a part is in its face, below 0 for how far away it is, and where it is deepest or nearest."""
        return self._deepest(self._skin_at(contact.skin, placed), contact.skin.sharp, contact.face)

    @staticmethod
    def _deepest(places: Sequence[tuple], sharp: float, face: Plane) -> tuple:
        deep = [face.depth(p) + p[2] for p in places]
        most = deep[0]
        for d in deep[1:]:
            most = X.maximum(most, d)
        counts = [X.exp(sharp * (d - most)) for d in deep]
        whole = sum(counts[1:], counts[0])
        return most + X.log(whole) / sharp, tuple(sum((w * p[k] for w, p in zip(counts[1:], places[1:])), counts[0] * places[0][k]) / whole for k in (0, 1))

    def _rested(self, posed: Mapping, own: Moves, row) -> dict:
        """The joints' part of what its poses say, with what the body does for the parts of it that are to rest on something."""
        s, contacts, self._set_back = self.skeleton, self._contacts(), {}
        if not contacts:
            return posed
        long, legs = self._legs_there()
        posed = self._pushing(contacts, posed, long, legs)
        carry = {j for c in contacts for j in _up_from(s, c.joint)}
        spine = [j for j in s.order if j != s.root and j in carry and j not in s.limbs()]
        ways = [_Way("lean", None, LEANS * long ** 2)] if legs else []
        ways += [_Way("turn", s.root, TURNS * long ** 2), *(_Way("turn", j, (BENDS if j in s.carriers else NODS) * long ** 2) for j in spine),
                 _Way("across", None, SHIFTS if legs else 1.0), _Way("up", None, RISES if legs else 1.0)]
        does, said, was, about, start, kept = [0.0] * len(ways), dict(posed), [], None, None, {}
        above = [j for j in s.chains[s.back] if j not in carry and j not in s.carriers and j != s.root] if s.back and legs else []
        drawn = lambda pairs: [(j, skin) for j, on in pairs if (skin := self._skin(on, or_none=True)) is not None]  # noqa: E731
        head = drawn([(above[0], above[-1])] if above else [])
        arms = [them for a, b, c in (self._arms_near(contacts) if legs else ()) if (them := drawn([(a, b), (b, c)]))]
        limbs = {n for c in contacts for p in c.skin.patches if not isinstance(p.on, str) for n in self._moved_by[p.on][0]} & s.limbs()
        limbs |= {n for them in arms for j, _ in them for n in s._down(j)} & s.limbs()

        def keeps_off(those, placed, times: int, by=()) -> dict:
            """Turns arms and the head out of the way, and gives the joints as they then are."""
            placed, c = dict(placed), contacts[0]
            for them in those:
                turns = self._clears(them, c, placed, times, lambda at: sum((self._comes(w, c, at, placed, about) * v for w, v in zip(ways, by)), 0.0))
                for j, turn in turns.items():
                    turn = turn * self._hangs_free(j)
                    x, y, _ = placed[j]
                    for n in s._down(j):
                        p = placed[n]
                        placed[n] = Placed(*_about((p.x, p.y), (x, y), turn), p.turn + turn)
                    turn = turn if s.side[j] > 0 else -turn
                    kept[j], said[j, "turn"] = kept.get(j, 0.0) + turn, said.get((j, "turn"), 0.0) + turn
            return placed

        def brings(placed) -> list:
            """How far the body goes each way for the parts to be where they are to be."""
            touches = [self._touch(c, placed) for c in contacts]
            if not was:
                was.extend(d for d, _ in touches)
            # Out of what it is in it is sooner than it comes to what it is away from.
            short = [first - c.much * X.minimum(first, 0.0) - _ease(3.0 * c.much) * X.maximum(first, 0.0) - deep for c, first, (deep, _) in zip(contacts, was, touches)]
            return least([[self._comes(w, c, at, placed, about) for w in ways] for c, (_, at) in zip(contacts, touches)], [w.cost for w in ways], short)

        for step in range(STEPS):
            placed = s.placed(self._all_of(said, Moves.said(said) + own, own, row, limbs=limbs))
            if step == 0:
                start = placed[s.root]
                about = self._between_feet(legs) if legs else start[:2]
            elif step < STEPS - 1:  # an arm that goes out of the way takes with it what lies there of the shoulder
                placed = keeps_off(arms, placed, 2)
            by = brings(placed)
            if step == 0 and legs:  # what goes farther away than it leans is let go of
                stays = 1.0 - _ease(X.sqrt(by[0] * by[0] + 1e-12) / LIMIT - 1.0)
                for d in was:
                    stays = stays + (1.0 - stays) * _ease(20.0 * d / long)
                by, contacts = [stays * v for v in by], [c._replace(much=c.much * stays) for c in contacts]
            if step == STEPS - 1:
                if arms:
                    by = brings(keeps_off(arms, placed, 1, by))
                keeps_off([head], placed, 2, by)
            does = [a + b for a, b in zip(does, by)]
            turns, x, y, bent = 0.0, 0.0, 0.0, 0.0
            for w, v in zip(ways, does):
                if w.kind == "lean":
                    c, k, dx, dy = X.cos(v), X.sin(v), start.x - about[0], start.y - about[1]
                    x, y, turns = x + (c - 1.0) * dx - k * dy, y + k * dx + (c - 1.0) * dy, turns + v
                elif w.kind == "across":
                    x = x + v
                elif w.kind == "up":
                    y = y + v
                elif w.joint == s.root:
                    turns = turns + v
                else:
                    bent, said[w.joint, "turn"] = bent + v, posed.get((w.joint, "turn"), 0.0) + v
            said |= {(j, "turn"): posed.get((j, "turn"), 0.0) + kept.get(j, 0.0) - RIGHTS / len(above) * (turns + bent) for j in above}
            said |= {(s.root, what): posed.get((s.root, what), 0.0) + v for what, v in (("turn", turns), ("x", x), ("y", y))}
        return said

    def _arms_near(self, contacts: Sequence[_Contact]) -> list[tuple]:
        """The arms that can come to what the body leans on: of a figure that faces us those on that side."""
        s, side = self.skeleton, contacts[0].toward
        try:
            arms = self.limbs.arms
        except ValueError:
            return []
        return [arm for arm in arms if s.profile or side * (s.rest[arm[0]][0] - s.rest[s.root][0]) > 0]

    def _clears(self, them: Sequence[tuple[str, Skin]], contact: _Contact, placed: Mapping[str, Placed], times: int, more: Callable) -> dict:
        """How far a head turns on its neck, or an arm at its shoulder and then at its elbow, for that not to go into what the body leans on, whose face goes on past the part.
        `them`: joints, one beyond the other, and the skin of what each is to keep off; `times`: how often that is worked out, for a round thing turns another side to the face; `more(place)`: how
        much deeper a place there comes by what the body has yet to do."""
        (nx, ny), out, went = contact.face.out, {}, []

        def goes(x, y, by):
            for about, turn in by:
                x, y = _about((x, y), about, turn)
            return x, y

        for joint, skin in them:
            (x, y), turn, free, soft = goes(*placed[joint][:2], went), 0.0, None, .04 * skin.size
            places, high = [(*goes(px, py, went), more) for px, py, more in self._skin_at(skin, placed)], contact.face.depth((x, y)) + more((x, y))
            for _ in range(times):
                deep, at = self._deepest(places if free is None else [(*goes(px, py, [((x, y), turn)]), more) for px, py, more in places], skin.sharp, contact.face)
                deep = deep + more(at)
                if free is None:  # as deep as it may be, below 0
                    near = X.maximum(deep + soft, 0.0)
                    free = deep - X.where(deep < soft, near * near / (4 * soft), deep)
                into, aside = deep - high, (at[0] - x) * ny - (at[1] - y) * nx  # from the joint towards the face, and to the left of that
                long = X.sqrt(into * into + aside * aside + 1e-12)
                to = X.arccos(X.clip((free - high) / long, -1.0, 1.0)) - X.arccos(X.clip(into / long, -1.0, 1.0))
                turn = turn + X.where(aside < 0, -to, to)
            out[joint] = _ease(2.0 * contact.much) * turn
            went.append(((x, y), out[joint]))
        return out

    def _hangs_free(self, joint: str):
        """By how much a joint's own turn counts: not where poses, or what somebody has said of it, have the hand that hangs from it at a place."""
        s, free = self.skeleton, 1.0
        for end in s._down(joint):
            if (end, "reach") in self._said:
                free = free * (1.0 - self._said[end, "reach"].node.read("value", 0))
            if end in self._hands:
                free = free * (1.0 - self._hands[end][0].node.read("value", 0))
        return free

    def _pushing(self, contacts: Sequence[_Contact], posed: Mapping, long: float, legs: tuple) -> dict:
        """What a pose is of somebody who works at what the parts are against: lower, bent forward to it, with one foot set back."""
        s, much, side = self.skeleton, 0.0, contacts[0].toward
        for c in contacts:
            if not isinstance(c.pushes, X.Expr) and not c.pushes:
                continue
            much = X.maximum(much, c.much * c.pushes)
        if not legs or not isinstance(much, X.Expr):
            return dict(posed)
        behind = min((leg[2] for leg in legs), key=lambda foot: side * s.rest[foot][0])
        goes = _ease(much / SOON)
        self._set_back[behind] = -side * BACK * long * goes, LIFTED * long * 4.0 * goes * (1.0 - goes)
        read = lambda what: posed.get((s.root, what), 0.0)  # noqa: E731
        return {**posed, (s.root, "y"): read("y") - DOWN * long * much, (s.root, "turn"): read("turn") - side * FORWARD * much}

    def _comes(self, way: _Way, contact: _Contact, at: tuple, placed: Mapping[str, Placed], about: tuple):
        """How much deeper a part comes into its face by one of the ways, for as much of that as 1."""
        nx, ny = contact.face.out
        if way.kind in ("across", "up"):
            return -nx if way.kind == "across" else -ny
        if way.joint is not None and way.joint not in _up_from(self.skeleton, contact.joint):
            return 0.0
        x, y = about if way.joint is None else placed[way.joint][:2]
        return nx * (at[1] - y) - ny * (at[0] - x)

    def _goes_free(self, end: str, feet: set, limbs: set) -> bool:
        """Whether a hand or a foot counts for how a part of it stands: one of a limb that is drawn there, or that it stands on, and that goes to nothing that goes by the figure."""
        if end not in feet and end not in limbs:
            return False
        mine = [j.node for j in self._places.values()]
        points = [c[1][1] for c in self._said if c[0] == end and isinstance(c[1], tuple) and c[1][0] == "on"]
        goals = [there for there, _, _ in self._hands.get(end, (None, ()))[1] if there is not None]
        return not any(isinstance(p, str) and p != GROUND or isinstance(p, Follow) and goes_by(p.point, mine) for p in points) and not any(goes_by(g, mine) for g in goals)

    def _legs_there(self) -> tuple:
        """How long its legs are, and these, of one that stands on them; else half as much as it is large."""
        try:
            if legs := self._stands_on():
                return self.limbs.leg, legs
        except ValueError:
            pass
        return .5 * float(np.ptp(list(self.skeleton.rest.values()), axis=0).max()) or 1.0, ()

    def _between_feet(self, legs: tuple) -> tuple:
        """The place about which it leans: between its feet, as they stand."""
        held = self._reached_for
        them = [held[leg[2]].to if leg[2] in held else self.skeleton.rest[leg[2]] for leg in legs]
        return tuple(sum(p[k] for p in them) / len(them) for k in (0, 1))


def least(rows: Sequence[Sequence], costs: Sequence[float], short: Sequence) -> list:
    """Of all that makes each row's sum what it falls `short`, what costs least."""
    n = len(rows)
    a = [[sum((x * y / c for x, y, c in zip(p, q, costs)), 1e-9 if i == j else 0.0) for j, q in enumerate(rows)] for i, p in enumerate(rows)]
    b = list(short)
    for i in range(n):  # the rows in their order: such a matrix, its own mirror picture, needs no larger one looked for
        for k in range(i + 1, n):
            f = a[k][i] / a[i][i]
            a[k] = [u - f * v if j >= i else u for j, (u, v) in enumerate(zip(a[k], a[i]))]
            b[k] = b[k] - f * b[i]
    out: list = [0.0] * n
    for i in reversed(range(n)):
        out[i] = (b[i] - sum((a[i][j] * out[j] for j in range(i + 1, n)), 0.0)) / a[i][i]
    return [sum((r[k] * v for r, v in zip(rows, out)), 0.0) / c for k, c in enumerate(costs)]


def _carried(holder, rest: Sequence[float]) -> np.ndarray:
    """All along the outlines of what a joint carries whole, in the figure's coordinates as it was drawn."""
    turn, out = np.linalg.inv(holder._Mi), []
    for h in outlines(holder):
        try:
            M, t = map_of(h, holder)
            verbs, points = (h.node.verbs, np.asarray(h.node.terms[0][0], float)) if getattr(h, "_bent", None) is not None else outline_of(h)
        except (TypeError, ValueError, NotImplementedError):
            continue
        M, t = turn @ M, turn @ t + np.asarray(rest, float)
        edge = edge_of(h, M, t)
        out.append(all_along(verbs, points @ M.T + t) if edge is None else edge)
    return np.concatenate(out) if out else np.zeros((0, 2))


__all__ = ["Against", "Rests", "WORDS", "told"]
