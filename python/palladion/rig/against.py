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
from typing import Callable, Iterable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Path
from palladion.light.form import flattened
from palladion.mobject.frame import Frame
from palladion.mobject.membership import _PROBE, _affine, alone, to_scene
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold

from .bodies import Body, between, leans_on
from .chain import Chain
from .parts import Carried, all_along, edge_of, map_of, outlines
from .passing import Joined
from .places import GROUND, Follow
from .points import Place
from .reads import NONE3, Pair, _script, goes_by, now, world_of, write
from .skeleton import SIDES, Moves, Placed, _up_from
from .sheet import in_reach
from .shoved import shoved
from .skin import Added
from .under import Under

#: How hard something is pressed that nobody says it of.
PRESS = .3
#: How much it rubs there: 0 as on ice, 1 as on rough stone. What slides takes longer by so much for each of it (`SLOWER`), and comes late out of its place.
RUBS, SLOWER = .4, 2.5
#: How many places a skin has for each drawing at the most, one that a joint carries whole and one that bends; and by how much of its size they may fall short of the outline.
PLACES, NEAR = (24, 28), .003
#: From how many sides the outline of a head is looked at that can turn, all round.
SEEN_FROM = 49
#: Those that are less deep than the deepest by up to so much of the part's size count for where it touches.
ABOUT_IT = .05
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
#: A drawn place belongs to what is firm that goes by loose marks for no more than this; and so many ways are looked for what goes farthest from a loose mark.
HANGS_ON, TIPS = .2, 10
#: A leg on which somebody stands who rests on something is no longer than so much of its two bones: a knee that is quite straight snaps.
CARRIES = .995
#: How often it is looked at anew how far the parts are from their faces.
STEPS = 3
#: From how far it comes to what it is against, in lengths of its legs; from here to twice that it comes to stand by itself.
LIMIT = .7
#: Up to which sine of its turn a figure that is drawn from several sides stands on its plane's edge, as it faces us.
SIDEWAYS = .35
#: What points straight at a face as a pose has it, up to this sine to either side, goes past before it: an arm that is raised on that side is under the straight way first and over it then.
PASSES = .35
#: How firmly what bears somebody stays while the rest of the body goes to what it is on itself.
STAYS = .97
#: How much of a face looks up that bears who is on it: a seat, a bed, a shoulder under a head.
BEARS = .5
#: An edge that something rests on is straight for at least so much of how large the part is.
STRAIGHT = .8


# -- what a pose says ------------------------------------------------------------------------------------------------------
class Against:
    """What a part rests on: an object, or a joint of another figure. `side`: which of the sides of it that the part has come to in the film (`Rests._sides_come_to`), counted as they came."""

    def __init__(self, of, side: int = 0):
        self.of, self.side = of.__dict__.get("_real", of), side

    def __eq__(self, other) -> bool:
        return isinstance(other, Against) and other.of is self.of and other.side == self.side

    def __hash__(self) -> int:
        return hash((id(self.of), self.side))

    def __repr__(self) -> str:
        return repr(self.of)


#: The words of a pose that go with `against`.
WORDS = ("against", "press", "pushes", "rubs", "moves")


def told(name: str, says: Mapping, number: Callable) -> dict:
    """The controls of what a pose says of a part that rests on something."""
    from palladion.mobject.handle import Mobject

    out = {}
    for k, how in (("press", "how hard it lies there"), ("pushes", "how hard it works at what is to move"), ("rubs", "how much what slides along there is held back")):
        if k in says:
            v = number(name, says[k])
            if isinstance(v, float) and not 0 <= v <= 1:
                raise ValueError(f"{name!r}: {k!r} is {how}, from 0 to 1, not {v:g}")
            out[name, k] = v
    if "moves" in says:
        if says["moves"] not in (True, False, None, 0, 1):
            raise TypeError(f"{name!r}: `moves` is whether what it is against goes along with it, True or False, not {says['moves']!r}")
        out[name, "moves"] = float(bool(says["moves"]))
    if "against" not in says:
        return out
    thing = says["against"]
    if thing is None:
        return {(name, "rests"): 0.0}
    if not isinstance(thing, Mobject):
        raise TypeError(f"{name!r}: `against` is what it rests on, an object of the scene or a joint of another figure, not {thing!r}")
    return {(name, "rests"): 1.0, (name, ("against", Against(thing))): 1.0, (name, "press"): PRESS, (name, "pushes"): 0.0, (name, "rubs"): RUBS} | out


# -- skins -----------------------------------------------------------------------------------------------------------------
class Patch(NamedTuple):
    """Places of one drawing at a part: on which joint, or on which way of bending and by which weights of its values; or of a head on a joint, which has another outline from each side."""

    on: str | tuple
    points: np.ndarray
    weights: np.ndarray | None
    round: "Round | None" = None


class Round(NamedTuple):
    """The places of a head that are farthest each way from its joint, at the turns from which it is seen: `table` has x and y of each, a row for a turn. `turn`, `tilt`: how it is at a frame.
    They go by what its poses say of it and not by what it turns besides to look at something: where that is seen goes by where the head is."""

    table: X.SampledTable
    turn: object
    tilt: object

    @staticmethod
    def of(head, holder) -> "Round":
        from .head import ALONE

        back, (M, t), u = np.linalg.inv(holder._Mi), map_of(head, holder), np.linspace(0, 2 * math.pi, PLACES[0], endpoint=False)
        turn, tilt = (head._value((ALONE, ("number", n))).node.read("value", 0) for n in ("turn", "tilt"))
        least, most = head._goes_to()[0]
        them = head._rims(np.clip(np.linspace(-math.pi, math.pi, SEEN_FROM), least, most).tolist())
        rows = [q[(q @ np.stack([np.cos(u), np.sin(u)])).argmax(0)].ravel() for p in them for q in ((p @ M.T + t) @ back.T,)]
        all_round = math.isinf(least) or math.isinf(most)
        return Round(X.SampledTable(-math.pi, math.pi, np.array(rows)), X.mod(turn + math.pi, 2 * math.pi) - math.pi if all_round else X.clip(turn, least, most), tilt)

    def now(self) -> list[tuple]:
        return [tuple(X.sampled(self.table, self.turn, 2 * i + k) for k in (0, 1)) for i in range(self.table.dims // 2)]


class Skin(NamedTuple):
    """The outline round a part, and how large that is."""

    patches: tuple[Patch, ...]
    size: float


def farthest(points: np.ndarray, goes: Sequence[np.ndarray] = ()) -> np.ndarray:
    """Which of many places are enough to say how far they all go, any way: as they lie, and as each of `goes` has them."""
    every, u = np.array([points, *(points + g for g in goes)]), np.linspace(0, 2 * math.pi, 48, endpoint=False)
    out = every @ np.stack([np.cos(u), np.sin(u)])  # poses x places x ways
    size = float(np.ptp(points, axis=0).max()) or 1.0
    less = np.moveaxis(out.max(1, keepdims=True) - out, 1, 2).reshape(-1, len(points)) / size  # how far each falls short, a row for each way in each pose
    left, chosen = np.full(len(less), 1.0), []
    while len(chosen) < PLACES[bool(len(goes))] and left.max() > NEAR:
        chosen.append(int((np.minimum(left[:, None], less) ** 2).sum(0).argmin()))
        if (now := np.minimum(left, less[:, chosen[-1]])).sum() > left.sum() - 1e-9:
            break
        left = now
    for one in [*range(len(chosen))] * 3:  # each once more, now that the others are there: on a round they come to lie evenly
        left = less[:, chosen[:one] + chosen[one + 1:]].min(1) if len(chosen) > 1 else np.full(len(less), 1.0)
        chosen[one] = int((np.minimum(left[:, None], less) ** 2).sum(0).argmin())
    return np.array(sorted(set(chosen)))


# -- faces -----------------------------------------------------------------------------------------------------------------
class Outline:
    """The points by which something was drawn as a side of it was found: a copy of a figure has the same."""

    __slots__ = ("points",)

    def __init__(self, points):
        self.points = points


class Straight(NamedTuple):
    """A straight side of a thing: two places on it and one beside it, on the side that is rested on, in the coordinates of the object that has them. `toward`: the sign of the figure's x
    to which it lies from there. `drawn`: the outline as it was then, which an edit of the thing puts another in the place of (`Rests._as_edited`)."""

    of: object
    a: tuple
    b: tuple
    out: tuple
    toward: int = 1
    way: tuple = (0.0, 0.0)
    drawn: Outline | None = None

    def there(self, inwards: Callable) -> "Plane":
        """As it stands in the coordinates to which `inwards` takes a place of the scene."""
        m = world_of(self.of)
        return Plane.through(*(inwards((m[0] * p[0] + m[2] * p[1] + m[4], m[1] * p[0] + m[3] * p[1] + m[5])) for p in (self.a, self.b, self.out)))


class Plane(NamedTuple):
    """A face where it is straight: where it begins, the way out of it, and how far it goes on."""

    at: tuple
    out: tuple
    along: tuple = (0.0, 0.0)

    @staticmethod
    def through(a: tuple, b: tuple, before: tuple) -> "Plane":
        """The one on which two places are, and before which is a third."""
        (ax, ay), (bx, by), (ox, oy) = a, b, before
        tx, ty = bx - ax, by - ay
        long = X.sqrt(tx * tx + ty * ty + 1e-18)
        nx, ny = -ty / long, tx / long
        side = X.where(nx * (ox - ax) + ny * (oy - ay) < 0, -1.0, 1.0)
        return Plane((ax, ay), (side * nx, side * ny), (tx, ty))

    def depth(self, p: tuple):
        """How deep a place is in it, below 0 outside."""
        return (self.at[0] - p[0]) * self.out[0] + (self.at[1] - p[1]) * self.out[1]

    def beside(self, p: tuple):
        """Whether a place is before the face and not past one of its ends, 0 to 1."""
        (x, y), edge = self.along, .05
        t = ((p[0] - self.at[0]) * x + (p[1] - self.at[1]) * y) / (x * x + y * y + 1e-18)
        return _ease(1.0 + t / edge) * _ease(1.0 + (1.0 - t) / edge)


def face_of(thing, near: Sequence[float], size: float, what: str) -> Straight:
    """The side of a thing that is towards a place of the scene, all as it is at this line of the script. `size`: how large the part is that is there."""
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
                if long < STRAIGHT * size:
                    continue
                left = np.array([-way[1], way[0]]) / long
                if closed:  # out is away from what it holds
                    side = -1.0 if _holds(seen, p + .5 * way + left * 1e-4 * long) else 1.0
                else:
                    side = 1.0 if (near - p) @ left >= 0 else -1.0
                far -= .2 * float((near - p) @ left) * side  # of two sides that meet where it is nearest the one that it is more before
                if best is not None and far >= best[0] - 1e-9:
                    continue
                ends = (points[i], points[j]) if live else (tuple(line[i].tolist()), tuple(line[j].tolist()))
                best = far, h, ends, np.linalg.solve(M, left * side * .5 * long).tolist()
    if best is None:
        raise NotImplementedError(f"{what}: no side of {thing!r} is straight for as long as what is to rest there is large")
    _, h, (a, b), off = best
    return Straight(h, a, b, tuple(.5 * (a[k] + b[k]) + off[k] for k in (0, 1)), drawn=Outline(h.node.points))


def edited(face: Straight, size: float, what: str) -> Straight:
    """The same side of a thing whose outline has been edited since: moved, turned or made larger as a whole, or the nearest one to where that was."""
    node, was = face.of.node, face.drawn.points
    if isinstance(was, np.ndarray) and isinstance(node.points, np.ndarray) and was.shape == node.points.shape:
        before, after = (np.asarray(p, float).reshape(-1, 2) for p in (was, node.points))
        before = np.c_[before, np.ones(len(before))]
        by, *_ = np.linalg.lstsq(before, after, rcond=None)
        if np.abs(before @ by - after).max() <= 1e-7 * (np.ptp(after, axis=0).max() or 1.0):
            a, b, out = (tuple((np.array([*p, 1.0]) @ by).tolist()) for p in (face.a, face.b, face.out))
            return face._replace(a=a, b=b, out=out, drawn=Outline(node.points))
    M, t = stands(face.of)
    near = now([.7 * (p + q) / 2 + .3 * o for p, q, o in zip(face.a, face.b, face.out)], what) @ M.T + t
    return face_of(face.of, near, size, what)


def _body_of(thing, near: np.ndarray, what: str) -> Body | None:
    """Joints of a figure that something is told to rest on: one of its joints, or the figure, of which it is the nearest that has anything drawn; None of a thing."""
    if isinstance(thing, Rests):
        figure = thing._itself
        them = {j: np.linalg.norm(figure[j].get_center()[:2] - near) for j in figure.skeleton.order if figure._skin(j, or_none=True) is not None}
        if not them:
            raise ValueError(f"{what}: nothing is drawn on {thing!r} that it could rest on")
        return Body(figure, (min(them, key=them.get),))
    if not isinstance(thing, Place):
        return None
    figure = thing.rig._itself
    if not isinstance(figure, Rests) or thing.name not in figure.skeleton.rest:
        raise NotImplementedError(f"{what}: it can't rest on {thing!r}, which is no joint of a figure: name a joint, `her[\"left shoulder\"]`, or her")
    if figure._skin(thing.name, or_none=True) is None:
        raise ValueError(f"{what}: nothing is drawn at {thing!r} that it could rest on")
    return Body(figure, (thing.name,))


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
    """A part on a face: the joint that it is of, its skin, where the face is, by how much it is on that, how hard it is pressed and how much it works at it; to which
    side of the figure that lies; whether it lies there, or is only not to go into it, as what is between two parts of a chain that do; and how much of what would have it slide holds it
    where it bears the figure. `body`: whose face is found anew as the two figures stand (`Rests._meet`)."""

    joint: str
    skin: Skin
    face: Plane
    much: object
    press: object
    pushes: object
    toward: int
    lies: bool = True
    of: tuple = ()
    holds: object = None
    body: Body | None = None


class _Way(NamedTuple):
    """One thing the body can do to come to a face, and what it costs: it leans from its feet, it turns what hangs from a joint, or it goes "across" or "up"."""

    kind: str
    joint: str | None
    cost: float


def sliding(of, keys: Mapping[float, Mapping], start: Mapping) -> Callable:
    """`(control, a pose's moment)`: whether something that a control of the body carries rests on a thing in the pose before that one, whether it does in it, and how much it rubs there."""
    said: dict[str, list] = {}
    for name in dict.fromkeys(c[0] for p in (start, *keys.values()) for c in p if c[1] == "rests"):
        rests, rubs = start.get((name, "rests"), 0.0), start.get((name, "rubs"), RUBS)
        rows = said.setdefault(name, [(-1.0, rests, rubs)])
        for t in sorted(keys):
            rests, rubs = keys[t].get((name, "rests"), rests), keys[t].get((name, "rubs"), rubs)
            rows.append((t, rests, rubs))
    by = {n: {j for on in (of.find(n) if n not in of.rest else (n,)) for j in _up_from(of, on)} for n in said}

    def how(c, t: float) -> tuple[bool, bool, float]:
        before, there, rubs = False, False, 0.0
        for name, rows in said.items():
            if c[0] in by[name] and c[0] not in of.limbs() and isinstance(c[1], str) and c[1] in ("x", "y", "turn"):
                k = next(i for i, row in enumerate(rows) if row[0] == t)
                before, there = before or rows[k - 1][1] > .5, there or rows[k][1] > .5
                if rows[k - 1][1] > .5 and rows[k][1] > .5:
                    rubs = max(rubs, rows[k][2] if isinstance(rows[k][2], (int, float)) else RUBS)
        return before, there, rubs

    return how


def _ease(u):
    u = X.clip(u, 0.0, 1.0)
    return u * u * (3 - 2 * u)


def _deepest(places: Sequence[tuple], size: float, face: Plane) -> tuple:
    """How deep the deepest of some places is in a face, and where about that is: with those beside it, so that where a round thing touches goes on evenly as it rolls."""
    deep = [face.depth(p) for p in places]
    most = deep[0]
    for d in deep[1:]:
        most = X.maximum(most, d)
    counts = [near * near for d in deep for near in [X.maximum(1.0 + (d - most) / (ABOUT_IT * size), 0.0)]]
    whole = sum(counts[1:], counts[0])
    return most, tuple(sum((w * p[k] for w, p in zip(counts[1:], places[1:])), counts[0] * places[0][k]) / whole for k in (0, 1))


def _about(p: tuple, at: tuple, turn) -> tuple:
    """A place turned about another."""
    c, k = X.cos(turn), X.sin(turn)
    return at[0] + c * (p[0] - at[0]) - k * (p[1] - at[1]), at[1] + k * (p[0] - at[0]) + c * (p[1] - at[1])


class Rests:
    """What a figure does whose poses have parts of it against things."""

    def _begin_rests(self) -> None:
        self._leant: dict = {}  # the side of each thing that a part of it has rested on, by the part and the thing
        self._found_by: dict = {}  # of those which act has found it and hasn't come to be played yet: it may look again
        self._skins: tuple = None, {}  # of each joint that has rested on something, for the drawings that the figure has
        self._on: list = []  # the faces it rests on, each with by how much
        self._shoves: dict = {}  # what goes along with a part of it (`shoved`)
        self._set_back: dict = {}  # by how much it sets a foot back to push
        self._leans: set = set()  # what has been said of whom it leans on
        self._alone: dict = {}  # where joints of it would be if it leaned on nobody who leans on it, which others go by
        self._reached_for: Mapping = {}  # what its hands and feet reach for in the pose that was worked out last

    def _settles_others(self) -> None:
        """Has whom it leans on follow what has been said of them, by whom it goes, and of it, if they go by that."""
        real = self._itself
        says = {c for c in real._said if c[1][0] == "against" and isinstance(real._leant.get((c[0], c[1][1])), Body)}
        new, real._leans = says != real._leans, says
        for f in real._leant.values():
            if isinstance(f, Body):
                f.figure._unsettled = f.figure._unsettled or new and bool(f.figure._alone)
                if f.figure._unsettled:
                    f.figure._settle()

    def _joints_of(self, name: str) -> dict[str, bool]:
        """The joints whose drawings are the part of that name, and whether each lies there or only keeps out: a back lies on its hips and its shoulders, for between them it goes in or out,
        and a head is told to lie by its own name."""
        s = self.skeleton
        if name in s.rest:
            return {name: True}
        them = [j for j in s.chains[name] if j not in self._loose]
        if firm := [j for j in them if j == s.root or j in s.carriers]:
            return {j: j in firm for j in them[:them.index(firm[-1]) + 1]}
        return dict.fromkeys(s.find(name), True)

    def _face_to(self, name: str, of: Against, instead: Callable[[], Mapping] = dict) -> None:
        """Finds the side of a thing that a part is to rest on: the one that is towards it at the line of the script that says so, or, for an act, by what `instead` gives then."""
        real = self._itself
        if (name, of) not in real._leant:
            real._leant[name, of] = real._side_found(name, of, instead())
            if isinstance(real._leant[name, of], Body):
                real._goes_in_turn()

    def _side_found(self, name: str, of: Against, instead: Mapping) -> "Straight | Body":
        """What of a thing, or of somebody, is towards a part where that is now, or would be with other numbers `instead` of what some values are."""
        joints = self._joints_of(name)
        self._settle()
        if (t := self._said.get((name, "rests"))) is not None:  # as it comes, and not as it lay there before
            instead = {**instead, t.node.read("value", 0).owner: 0.0}
        world = [self.node.read_world(i) for i in (0, 1, 4, 5, 12, 13)]
        places = [[self._places[j].node.read("translation", i) for i in (0, 1)] for j in joints]
        at = now([[world[k] * x + world[k + 2] * y + world[k + 4] for k in (0, 1)] for x, y in places], f"where {name!r} is", instead=instead).mean(0)
        if (body := _body_of(of.of, at, repr(name))) is not None:
            if body.figure is self:
                raise NotImplementedError(f"{name!r}: it can't rest on {of!r}, a part of the same figure: a hand is put there, `{{\"right hand\": {{\"at\": figure[\"chest\"]}}}}`")
            there = np.mean([body.figure[j].get_center()[:2] for j in body.joints], axis=0)
            into = (there - at) / (np.linalg.norm(there - at) or 1.0)
            return body._replace(toward=1 if into[0] >= 0 else -1, way=into.tolist())
        return self._lies_to(face_of(of.of, at, self._wide_at(name), repr(name)))

    def _wide_at(self, name: str) -> float:
        """How large what is drawn at a part of it is, in the scene."""
        return max(self._skin(j).size for j, lies in self._joints_of(name).items() if lies) * self._size()

    def _lies_to(self, face: Straight) -> Straight:
        """A side of a thing with which way that is from the figure."""
        way = now([face.there(lambda p: self._inwards(p, captured=False, live=True)).out[0]], f"where {face.of!r} is")[0]
        into = now(face.there(lambda p: p).out, f"where {face.of!r} is")
        return face._replace(toward=1 if way <= 0 else -1, way=(-into).tolist())

    def _as_edited(self) -> None:
        """Has the sides that it rests on be those of the things as they are now: until the first play an edit of one, `door.shift(...)`, writes another outline of it."""
        for (name, of), f in self._leant.items():
            if isinstance(f, Straight) and f.drawn.points is not (points := f.of.node.points):
                if isinstance(points, np.ndarray) and np.array_equal(points, f.drawn.points):
                    f.drawn.points = points
                    continue
                self._leant[name, of] = self._lies_to(edited(f, self._wide_at(name), repr(name)))
                self._unsettled = True

    def _sides_come_to(self, poses: Mapping[float, Mapping], start: Mapping, instead: Callable[[float], Mapping] = lambda t: {}, by: object = None) -> dict:
        """Which side of a thing each part comes to that comes to one again in these poses, `{(moment, part): {as the pose has it: as it is}}`: whoever has left a wall and comes back from the
        other side of it lies on the side that is towards them then. `start`: the pose before; `instead(moment)`: what the figure's values are then; `by`: the act whose poses they are."""
        out: dict = {}
        for name in dict.fromkeys(c[0] for p in poses.values() for c, v in p.items() if c[1][0] == "against"):
            on = next((c[1][1] for c, v in start.items() if c[0] == name and c[1][0] == "against" and v and start.get((name, "rests"))), None)
            for t, p in sorted(poses.items()):
                if (name, "rests") in p and not isinstance(p[name, "rests"], X.Expr) and not p[name, "rests"]:
                    on = None
                    continue
                its = next((c[1][1] for c, v in p.items() if c[0] == name and c[1][0] == "against" and (isinstance(v, X.Expr) or v)), None)
                if its is None:
                    continue
                if on is None or on.of is not its.of:
                    on = self._side_of_it(name, its, instead(t), by)
                if on != its:
                    out[t, name] = {its: on}
        return out

    def _on_its_sides(self, pose):
        """The pose with the sides of the things on which it has parts of the figure."""
        if not any(isinstance(c[1], tuple) and c[1][0] == "against" for c in pose):
            return pose
        real = self._itself
        rests = {c for c in real._said if c[1] == "rests" or c[1][0] == "against"}
        if not (its := real._sides_come_to({0.0: pose}, real._pose_of(dict.fromkeys(rests)) if rests else {})):
            return pose
        return type(pose)({(c[0], ("against", its[0.0, c[0]].get(c[1][1], c[1][1]))) if c[1][0] == "against" and (0.0, c[0]) in its else c: v for c, v in pose.items()}, pose.of, pose.figure)

    def _side_of_it(self, name: str, of: Against, instead: Mapping, by: object) -> Against:
        """The side of a thing that is towards a part now, one that it has been on or another."""
        them = [k for n, k in self._leant if n == name and k.of is of.of]
        if not them:
            of = Against(of.of)
            self._leant[name, of], self._found_by[name, of] = self._side_found(name, of, instead), by
            if isinstance(self._leant[name, of], Body):
                self._goes_in_turn()
            return of
        if isinstance(self._leant[name, them[0]], Body):  # what parts two of them is found anew on every frame
            return them[0]
        self._settle()
        found = self._side_found(name, of, instead)
        for k in them:
            f = self._leant[name, k]
            if f.of is found.of and np.allclose(now([f.a, f.b], "a side"), now([found.a, found.b], "a side")):
                return k
        of = next((k for k in them if by is not None and self._found_by.get((name, k)) is by), None) or Against(of.of, len(them))
        self._leant[name, of], self._found_by[name, of], self._unsettled = found, by, True
        return of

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
        from .head import Acting

        s, loose, found, heads = self.skeleton, {*self._loose}, {}, []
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

        balls = [j for j in s.order if joint not in limbs and s.parent[j] == joint and j in limbs]
        for (on, *_), laid in self._laid.items():
            if laid.elsewhere is not None or not (drawn := laid.drawn(self)):
                continue
            points = np.concatenate([d.along if d.edge is None else d.edge for d in drawn])
            if isinstance(on, str):
                names = list(self._moved_by[laid.how][0])
                for ball in (j for j in balls if j in names):  # the seat under the hips, the shoulder on the chest: round, and there however the limb goes
                    far = np.stack([np.linalg.norm(points - s.rest[j], axis=1) / (BALL if j == ball else 1.0) for j in names if j in limbs])
                    if (mine := far[[j for j in names if j in limbs].index(ball)] <= far.min(0) + 1e-9).sum() > 2:
                        found.setdefault(joint, []).append(points[mine])
                if not loose & {*names[1:]}:
                    keep(laid.how, points, names + [j for j in tops(names) if j not in names])
            else:
                by = {j for n in on for j in (self._marks[n].by if n in self._marks else (n,))}
                if not by & loose:
                    among = [j for j in s.order if j in by or j in s.carriers and by & {*s.carriers}]
                    keep(laid.how, points, among + [j for j in tops(among) if j not in among])
        for h in self.get_family():
            if isinstance(h, Carried) and h._joint.rig is self and h._joint.name == joint:
                for head in (them := [m for m in h.get_family() if isinstance(m, Acting) and getattr(m, "_head", None) is None]):
                    heads.append(Round.of(head, h))
                keep(joint, _carried(h, s.rest[joint], them), [joint])
        if not found and not heads:
            return None
        out = [Patch(joint, s.rest[joint] + one.table.values.reshape(-1, 2), None, one) for one in heads]
        for on, them in found.items():
            points = np.concatenate(them)
            points = points[::max(1, len(points) // 800)]
            if isinstance(on, str):
                out.append(Patch(on, points[farthest(points)], None))
                continue
            way = self._own_way(on)
            weights = np.asarray(way.weights(points), float)
            if any(after := [n in self._marks and self._marks[n].loose is not None for n in self._moved_by[on][0]]):  # what comes after the rest on springs gives way to a face (`_gives`)
                if (mine := np.abs(weights[:, after]).sum(1) <= HANGS_ON * np.abs(weights).sum(1)).sum() < 3:
                    continue
                points, weights = points[mine], weights[mine]
            poses = way.poses((.7, 1.9) if self._moved_by[on][0][-1] in limbs else (.4, .9)) if isinstance(way, Chain) else in_reach(way)
            these = farthest(points, [weights @ np.asarray(m, float) for m in poses])
            out.append(Patch(on, points[these], weights[these]))
        return Skin(tuple(out), float(np.ptp(np.concatenate([*(p for them in found.values() for p in them), *(p.points for p in out if p.round is not None)]), axis=0).max())) if out else None

    def _drawn_round(self, mark: str) -> list[tuple]:
        """What is drawn round a loose mark or a joint of a loose chain, farthest from it each way: how far from there, and how much each of these places goes with this mark and the loose ones beside it."""
        if self._skins[0] is not self._build or self._build is None:
            self._skins = self._build, {}
        if (got := self._skins[1].get(("tips", mark))) is not None:
            return got
        out, at = [], np.array(self._rest(mark))
        way = lambda u=np.linspace(0, 2 * math.pi, TIPS, endpoint=False): np.stack([np.cos(u), np.sin(u)])  # noqa: E731
        for (on, *_), laid in self._laid.items():
            if mark in self._loose and isinstance(on, str) and laid.elsewhere is None and mark in (names := self._moved_by[laid.how][0]) and (drawn := laid.drawn(self)):
                points = np.concatenate([d.along if d.edge is None else d.edge for d in drawn])
                off = points[np.stack([np.linalg.norm(points - self._rest(j), axis=1) for j in names]).argmin(0) == list(names).index(mark)] - at
                out += [(*off[i].tolist(), 1.0) for i in dict.fromkeys((off @ way()).argmax(0).tolist())] if len(off) else []
            if isinstance(on, str) or mark not in on or laid.elsewhere is not None or not (drawn := laid.drawn(self)):
                continue
            points = np.concatenate([d.along if d.edge is None else d.edge for d in drawn])
            weights = np.asarray(self._own_way(laid.how).weights(points), float)
            names = list(self._moved_by[laid.how][0])
            if (mine := weights.argmax(1) == names.index(mark)).any():
                loose = [n in self._marks and self._marks[n].loose is not None for n in names]
                off, much = points[mine] - at, weights[mine][:, loose].sum(1)
                out += [(*off[i].tolist(), float(much[i])) for i in dict.fromkeys((off @ way()).argmax(0).tolist())]
        self._skins[1]["tips", mark] = out
        return out

    def _gives(self, mark: str, at: tuple, turn) -> tuple:
        """Where a loose mark or joint is with what the figure rests on beside it: the tips of hair, a hem and a sash lie down along that, for what hangs loose holds nobody off it."""
        x, y = at
        if self._on and (tips := self._drawn_round(mark)):
            c, k = X.cos(X.lift(turn)), X.sin(X.lift(turn))
            wide = 1.0 if self._views is None else self.skeleton.profile * self._faces(())[0]
            tips = [(c * dx * wide - k * dy, k * dx * wide + c * dy, min(max(much, .5), 2.0)) for dx, dy, much in tips]
            for face, much in self._on:
                by = 0.0
                for dx, dy, share in tips:
                    by = X.maximum(by, face.depth((x + dx, y + dy)) / share)
                by = _ease(8.0 * much) * face.beside((x, y)) * (1.0 - X.maximum(face.out[1], 0.0)) * by  # but on a floor, of which more is seen before what sits there
                x, y = x + by * face.out[0], y + by * face.out[1]
        return x, y

    def _own_way(self, how):
        """A way of bending without what the body does besides."""
        way = self._columns[how][0]
        while isinstance(way, (Joined, Under, Added)):
            way = way.first if isinstance(way, Added) else way.own
        return way

    def _skin_at(self, skin: Skin, placed: Mapping[str, Placed]) -> list[tuple]:
        """Where the places of a skin are in a pose, `placed` its joints."""
        out = []
        for on, points, weights, round_ in skin.patches:
            if round_ is not None:  # as it is seen in the picture, and from there in the plane in which the figure is posed
                j, wide = placed[on], 1.0 if self._views is None else 1.0 / self._foreshortens()
                turned = j.turn + round_.tilt * (1.0 if self._views is None else X.where(wide < 0, -1.0, 1.0))
                c, k = X.cos(X.lift(turned)), X.sin(X.lift(turned))
                out += [(j.x + c * wide * dx - k * dy, j.y + k * wide * dx + c * dy) for dx, dy in round_.now()]
                continue
            if weights is None:
                j, c, k = placed[on], X.cos(X.lift(placed[on].turn)), X.sin(X.lift(placed[on].turn))
                out += [(j.x + c * dx - k * dy, j.y + k * dx + c * dy) for dx, dy in (points - self.skeleton.rest[on]).tolist()]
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
            for p, row in zip(points.tolist(), weights.tolist()):
                mine = [(w, v) for w, v in zip(row, values) if abs(w) > 1e-6]
                out.append(tuple(sum((w * v[k] for w, v in mine), p[k]) for k in (0, 1)))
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
    def _posed_there(self, face: Plane, at: Sequence) -> Plane:
        """A face, told where it is seen, in the plane in which the figure is posed that has gone `at` in it: another one than the picture's for a figure that is drawn from several sides, which
        acts in the plane of its side and is seen from there turned (`staging.Stages._seen_from`)."""
        if self._views is None:
            return face
        s = self.skeleton
        gone = tuple(at) if (went := self._gone_as_seen()) is None else (went[0].node.read("value", 0), at[1] + went[0].node.read("value", 1))
        k, root = self._foreshortens(), s.rest[s.root][0]
        there = root + at[0] + (face.at[0] - root - gone[0]) / k, face.at[1] - gone[1] + at[1]
        x, y = face.out[0] * k, face.out[1]  # a normal goes the other way than the places
        long = X.sqrt(x * x + y * y + 1e-18)
        return Plane(there, (x / long, y / long), (face.along[0] / k, face.along[1]))

    def _foreshortens(self):
        """How wide what goes along the plane in which a figure of several sides is posed is seen in the picture, below 0 where that is seen from behind."""
        sine = self._faces(())[0]
        return self.skeleton.profile * X.where(sine < 0, X.minimum(sine, -SIDEWAYS), X.maximum(sine, SIDEWAYS))

    def _from_the_side(self):
        """By how much a figure that turns is seen from the side in which it acts, and so lies on anything: not at all as it faces us."""
        return 1.0 if self._views is None else _ease(2.0 * abs(self._faces(())[0]) - .7)

    def _contacts(self, at: Sequence = (0.0, 0.0), of: str | None = None) -> list[_Contact]:
        """What of it is on what, as its poses say it, or what `of` that part is, of a figure that has gone `at`."""
        read = lambda *c: self._said[c].node.read("value", 0) if c in self._said else 0.0  # noqa: E731
        out, self._on = [], []
        for name, what in self._said:
            if what[0] != "against" or of not in (None, name):
                continue
            of_it, much, face, body = self._leant[name, what[1]], read(name, "rests") * read(name, what) * self._from_the_side(), None, None
            if isinstance(of_it, Body):
                body = of_it
            else:
                seen = of_it.there(lambda p: self._inwards(p, captured=False, live=True))
                face = self._posed_there(seen, at)
                self._on.append((seen, much))
            holds = read(name, "rubs") if of_it.way[1] < -BEARS else None
            out += [_Contact(j, skin, face, much, read(name, "press"), read(name, "pushes"), of_it.toward, lies, (name, what[1]), holds, body)
                    for j, lies in self._joints_of(name).items() if (skin := self._skin(j, or_none=not lies)) is not None]
        return out

    def _short_of(self, name: str, instead: Mapping) -> tuple[float, float]:
        """How far a part is from what its poses have it against, in the scene, with other numbers `instead` of what some values are; and how long its legs are."""
        self._settle()
        placed = self._placed_now()
        them = [(c.much, self._touch(c, placed)[0]) for c in self._meet(self._contacts(self._goes, name), placed, self._goes) if c.lies]
        numbers = now([v for pair in them for v in pair], f"how far {name!r} is from what it is against", instead=instead).reshape(-1, 2)
        size = self._size()
        return max((-deep * size for much, deep in numbers if much > .99), default=0.0), self._legs_there()[0] * size

    def _placed_now(self, alone: bool = False) -> dict:
        """Where its joints are, as the frame has them, in the plane in which it is posed; `alone`: as they would be if it leaned on nobody who leans on it."""
        if alone:
            return {j: Placed(p.node.read("value", 0), p.node.read("value", 1), t.node.read("value", 0)) for j, (p, t) in self._alone.items()}
        if self._views is None:
            return {j: Placed(*(self._places[j].node.read("translation", i) for i in (0, 1)), self._places[j].node.read("angle")) for j in self.skeleton.rest}
        return {j: Placed(*(p.node.read("value", i) for i in (0, 1)), t.node.read("value", 0)) for j, (p, t) in self._flat.items()}

    # -- on another figure -------------------------------------------------------------------------------------------------
    def _skins_seen(self, joints: Iterable[str], placed: Mapping[str, Placed], at: Sequence) -> list[tuple]:
        """The places round the drawings at some joints, in the scene."""
        points = [p for j in joints if (skin := self._skin(j, or_none=True)) is not None for p in self._skin_at(skin, placed)]
        if self._views is not None:
            went, k, root = self._gone_as_seen(), self._foreshortens(), self.skeleton.rest[self.skeleton.root][0]
            gone = tuple(at) if went is None else (went[0].node.read("value", 0), at[1] + went[0].node.read("value", 1))
            points = [(root + gone[0] + k * (x - root - at[0]), y - at[1] + gone[1]) for x, y in points]
        a, b, c, d, x, y = (self.node.read_world(i) for i in (0, 1, 4, 5, 12, 13))
        return [(a * p[0] + c * p[1] + x, b * p[0] + d * p[1] + y) for p in points]

    def _meet(self, contacts: Sequence[_Contact], placed: Mapping[str, Placed], at: Sequence, begins: bool = True) -> list[_Contact]:
        """The contacts with the faces that part it from other figures, as it is `placed` and these stand. Not `begins`: once more, for one that has come nearer."""
        faces = {}
        for name, on in dict.fromkeys(c.of for c in contacts if c.body is not None):
            body = self._leant[name, on]
            other, joints, theirs, part = body.figure, [*self._joints_of(name)], [*body.joints], 0.0
            if both := other._says_it_too(self, joints, theirs):
                if not begins:
                    continue
                name_, on_ = both
                joints, theirs = dict.fromkeys(joints + [*other._leant[both].joints]), dict.fromkeys(theirs + [*other._joints_of(name_)])
                part = .5 * other._said[name_, "rests"].node.read("value", 0) * other._said[name_, ("against", on_)].node.read("value", 0) if (name_, ("against", on_)) in other._said else 0.0
            alone = bool(both) or self._goes_first(body)
            size = max(c.skin.size for c in contacts if c.of == (name, on)) * self._size()
            (x, y), (nx, ny) = between(self._skins_seen(joints, placed, at), other._skins_seen(theirs, other._placed_now(alone), other._goes), size, part)
            seen = Plane.through(*(self._inwards(p, captured=False, live=True) for p in ((x, y), (x - ny, y + nx), (x + nx, y + ny))))
            faces[name, on] = self._posed_there(seen, at)
        return [c._replace(face=faces[c.of]) if c.of in faces else c for c in contacts]

    def _says_it_too(self, other, joints: Iterable[str], mine: Iterable[str]) -> tuple | None:
        """What says of it that it leans with one of its joints `mine` on one of the `joints` of a figure that leans there on it."""
        return next((of for of, f in self._leant.items() if isinstance(f, Body) and f.figure is other and {*f.joints} & {*joints} and {*self._joints_of(of[0])} & {*mine}), None)

    def _goes_first(self, body: Body) -> bool:
        """Whether it goes by another as that would be without it, of two that lean on each other: the one that leans on what is nearer to the other's hips."""
        other = body.figure
        if not leans_on(other, self):
            return False
        far = lambda figure, joints: min(len(_up_from(figure.skeleton, j)) for j in joints)  # noqa: E731
        them = [f for f in other._leant.values() if isinstance(f, Body) and f.figure is self]
        return not them or far(other, body.joints) <= min(far(self, f.joints) for f in them)

    def _bears_others(self) -> dict:
        """Its joints on which others lie who go by where they are without what these do to it: they stay there, whatever else it does. Each with by how much somebody is on it."""
        out, others = {}, {id(f.figure): f.figure for f in self._leant.values() if isinstance(f, Body)}
        for other in others.values():
            for (name, on), f in other._leant.items():
                if isinstance(f, Body) and f.figure is self and other._goes_first(f) and not self._says_it_too(other, f.joints, other._joints_of(name)) and (name, ("against", on)) in other._said:
                    much = other._said[name, "rests"].node.read("value", 0) * other._said[name, ("against", on)].node.read("value", 0)
                    out |= {j: X.maximum(out.get(j, 0.0), much) for j in f.joints}
        return out

    def _goes_in_turn(self) -> None:
        """Some who lean on each other go by where the others would be without them, which these are to say."""
        def on(figure, seen: tuple) -> list:
            return [f for g in figure._leant.values() if isinstance(g, Body) for f in ([g.figure, *on(g.figure, (*seen, g.figure))] if all(g.figure is not x for x in seen) else [])]

        for figure in {id(f): f for f in (self, *on(self, (self,)))}.values():
            if not leans_on(figure, figure):
                continue
            needs = {j for name, _ in figure._leant for j in figure._joints_of(name)}
            needs |= {j for f in {id(f): f for f in (self, *on(self, (self,)))}.values() for g in f._leant.values() if isinstance(g, Body) and g.figure is figure for j in g.joints}
            for p in (p for j in needs if (skin := figure._skin(j, or_none=True)) is not None for p in skin.patches):
                for n in (p.on,) if isinstance(p.on, str) else figure._moved_by[p.on][0]:
                    for j in figure._marks[n].by if n in figure._marks else (n,):
                        if j not in figure._alone:
                            figure._alone[j] = figure._own(Pair()), figure._own(ValueTracker(0.0))
            figure._unsettled = True
        for f in on(self, (self,)):  # before anybody asks where they are, for till now they go by where this one is
            f._settle()

    def _by_itself_first(self, posed: Mapping, own: Moves, row, contacts: Sequence[_Contact]) -> Mapping:
        """What its poses say with what the body does for the things it rests on and for whom it leans on that doesn't lean on it, where that puts its joints said for those who do."""
        if firsts := [c for c in contacts if c.body is None or not leans_on(c.body.figure, self)]:
            posed = self._comes_to_rest(posed, own, row, firsts)
        placed = self.skeleton.placed(self._all_of(posed, Moves.said(posed) + own, own, row))
        for j, nodes in self._alone.items():
            for node, v in zip(nodes, (placed[j][:2], (placed[j].turn, 0.0))):
                write(node.node, "value", tuple(map(fold, v)))
        return posed

    # -- what the body does for it -----------------------------------------------------------------------------------------
    def _touch(self, contact: _Contact, placed: Mapping[str, Placed]) -> tuple:
        """How deep a part is in its face, below 0 for how far away it is, and where it is deepest or nearest."""
        return _deepest(self._skin_at(contact.skin, placed), contact.skin.size, contact.face)

    def _rested(self, posed: Mapping, own: Moves, row) -> dict:
        """The joints' part of what its poses say, with what the body does for the parts of it that are to rest on something."""
        contacts, self._set_back = self._contacts((Moves.said(posed) + own).at), {}
        if contacts:
            posed = self._pushing(contacts, posed, *self._legs_there())
        if self._alone:
            posed = self._by_itself_first(posed, own, row, contacts)
        return self._comes_to_rest(posed, own, row, contacts, *((False, self._bears_others()) if self._alone else ())) if contacts else posed

    def _comes_to_rest(self, posed: Mapping, own: Moves, row, contacts: Sequence[_Contact], shoves: bool = True, bears: Mapping = {}) -> dict:
        """The pose with which its parts are where `contacts` have them. `bears`: joints that stay where the pose has them, and by how much."""
        s, gone = self.skeleton, (Moves.said(posed) + own).at
        long, legs = self._legs_there()
        spine = [j for j in s.order if j != s.root and j not in s.limbs() and any(j in _up_from(s, c.joint)[1:] for c in contacts)]
        ways = [_Way("lean", None, LEANS * long ** 2)] if legs else []
        ways += [_Way("turn", s.root, TURNS * long ** 2), *(_Way("turn", j, (BENDS if j in s.carriers else NODS) * long ** 2) for j in spine),
                 _Way("across", None, SHIFTS if legs else 1.0), _Way("up", None, RISES if legs else 1.0)]
        does, said, was, lay, stood, about, start = [0.0] * len(ways), dict(posed), [], [], {}, None, None
        above = [j for j in s.chains[s.back] if j not in s.carriers and j != s.root and not all(j in _up_from(s, c.joint) for c in contacts if c.lies)] if s.back and legs else []
        drawn = lambda pairs: [(j, on, skin) for j, on in pairs if (skin := self._skin(on, or_none=True)) is not None]  # noqa: E731
        head = drawn([(above[0], above[-1])] if above else [])
        off, kept, past = [], [], []  # for each face of a thing: which contacts are on it, what is to keep off it, how far that has turned for it, and by how much it does
        for them in self._by_face(contacts):
            arms = [arm for a, b, c in (self._arms_near([contacts[i] for i in them]) if legs else ()) if (arm := drawn([(a, b), (b, c)]))]
            off.append((them, [*arms, head] if head else arms)), kept.append({})
        limbs = {n for c in contacts for p in c.skin.patches if not isinstance(p.on, str) for n in self._moved_by[p.on][0]} & s.limbs()
        limbs |= {n for _, those in off for them in those for j, *_ in them for n in s._down(j)} & s.limbs()

        told = [(hip, foot, self._said[foot, "reach"], CARRIES * sum(math.hypot(*s.bone(j)) for j in (knee, foot))) for hip, knee, foot in legs if (foot, "reach") in self._said]

        def whole():
            """By how much it rests on anything."""
            much = 0.0
            for c in contacts:
                much = X.maximum(much, c.much)
            return much

        def free(joint: str):
            """By how much a joint of the back that hangs from what rests on something isn't held by a contact of its own."""
            much = None
            for c in contacts if joint in above else ():
                if c.lies and joint in _up_from(s, c.joint):
                    much = c.much if much is None else X.maximum(much, c.much)
            return 1.0 if much is None else 1.0 - much

        def keeps_off(placed, by=()) -> dict:
            """Turns arms and the head out of the way, and gives the joints as they then are."""
            placed = dict(placed)
            for (on, those), had, by_it in zip(off, kept, past):
                c = contacts[on[0]]
                for i in on[1:]:
                    c = c._replace(much=X.maximum(c.much, contacts[i].much))
                for them, aside in zip(those, by_it):
                    turns = self._clears(them, c, placed, had, aside, lambda at, on=them[0][0]: sum((self._comes(w, on, c.face, at, placed, about) * v for w, v in zip(ways, by)), 0.0), free)
                    for j, turn in turns.items():
                        x, y, _ = placed[j]
                        for n in s._down(j):
                            p = placed[n]
                            placed[n] = Placed(*_about((p.x, p.y), (x, y), turn), p.turn + turn)
                        had[j], said[j, "turn"] = had.get(j, 0.0) + turn, said.get((j, "turn"), 0.0) + s.side[j] * turn
            return placed

        def brings(placed) -> list:
            """How far the body goes each way for the parts to be where they are to be."""
            touches = [self._touch(c, placed) for c in contacts]
            if not was:
                was.extend(d for d, _ in touches)
                lay.extend(placed[c.joint][:2] for c in contacts)
                stood.update({j: placed[j][:2] for j in bears})
            short, firm = [], []
            for c, first, (deep, _) in zip(contacts, was, touches):
                if c.lies:  # out of what it is in it is sooner than it comes to what it is away from
                    short.append(first - c.much * X.minimum(first, 0.0) - _ease(3.0 * c.much) * X.maximum(first, 0.0) - deep), firm.append(c.much)
                else:
                    short.append(-_ease(3.0 * c.much) * X.maximum(deep, 0.0)), firm.append(_ease(.5 + 25.0 * deep / c.skin.size))
            rows = [[self._comes(w, c.joint, c.face, at, placed, about) for w in ways] for c, (_, at) in zip(contacts, touches)]
            for c, first in zip(contacts, lay):  # what bears it doesn't slide there for what another part does
                if c.lies and c.holds is not None:
                    (nx, ny), p = c.face.out, placed[c.joint][:2]
                    rows.append([self._comes(w, c.joint, Plane(p, (-ny, nx)), p, placed, about) for w in ways])
                    short.append((p[1] - first[1]) * nx - (p[0] - first[0]) * ny), firm.append(c.much * _ease(3.0 * ny - 1.6) * X.minimum(2.0 * c.holds, 1.0))
            for j, much in bears.items():
                p, first = placed[j][:2], stood[j]
                for out in ((1.0, 0.0), (0.0, 1.0)):
                    rows.append([self._comes(w, j, Plane(p, out), p, placed, about) for w in ways])
                    short.append((p[0] - first[0]) * out[0] + (p[1] - first[1]) * out[1]), firm.append(much * STAYS)
            for hip, foot, goes, reach in told:  # and the hips no farther from where a foot is told to be than the leg reaches
                at, (tx, ty) = placed[hip][:2], self._reached_for[foot].to
                far = X.sqrt((at[0] - tx) ** 2 + (at[1] - ty) ** 2 + 1e-12)
                over, held = far - reach, goes.node.read("value", 0) * whole()
                rows.append([self._comes(w, hip, Plane((tx, ty), ((tx - at[0]) / far, (ty - at[1]) / far)), at, placed, about) for w in ways])
                short.append(-_ease(3.0 * held) * X.maximum(over, 0.0)), firm.append(held * _ease(.5 + 25.0 * over / long))
            return least(rows, [w.cost for w in ways], short, firm)

        for step in range(STEPS):
            placed = s.placed(self._all_of(said, Moves.said(said) + own, own, row, limbs=limbs))
            if step == 0:
                start = placed[s.root]
                about = self._between_feet(legs) if legs else start[:2]
            elif step < STEPS - 1:  # an arm that goes out of the way takes with it what lies there of the shoulder
                placed = keeps_off(placed)
            contacts = self._meet(contacts, placed, gone, step == 0)
            if step == 0:
                past.extend([self._goes_past(them, contacts[on[0]].face, placed) for them in those] for on, those in off)
            by = brings(placed)
            if step == 0 and shoves:
                self._takes_along(contacts, was)
            if step == 0 and legs:  # what goes farther away than it leans is let go of
                stays = dict.fromkeys((c.of for c in contacts), 1.0)
                for c, d in zip(contacts, was):
                    if c.lies:
                        stays[c.of] = X.minimum(stays[c.of], 1.0 - _ease(-d / (LIMIT * long) - 1.0))
                for c, d in zip(contacts, was):
                    if c.lies:
                        stays[c.of] = stays[c.of] + (1.0 - stays[c.of]) * _ease(20.0 * d / long)
                contacts = [c._replace(much=c.much * stays[c.of]) for c in contacts]
                by = brings(placed)
            if step == STEPS - 1:
                there = keeps_off(placed, by)
                keeps_off(there, by := brings(there))
            does = [a + b for a, b in zip(does, by)]
            turns, x, y, bent, nods = 0.0, 0.0, 0.0, 0.0, {}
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
                    bent, nods[w.joint] = bent + v, v
            said |= {(j, "turn"): posed.get((j, "turn"), 0.0) + v for j, v in nods.items()}
            for j in above:
                away = [had[j] for had in kept if j in had]
                said[j, "turn"] = posed.get((j, "turn"), 0.0) + s.side[j] * sum(away[1:], away[0] if away else 0.0) - free(j) * RIGHTS / len(above) * (turns + bent) + nods.get(j, 0.0)
            said |= {(s.root, what): posed.get((s.root, what), 0.0) + v for what, v in (("turn", turns), ("x", x), ("y", y))}
        return said

    def _takes_along(self, contacts: Sequence[_Contact], deep: Sequence) -> None:
        """Has what goes along with a part know how `deep` in it that would be by the figure's poses alone."""
        for name, on in dict.fromkeys(c.of for c in contacts if (c.of[0], "moves") in self._said):
            if isinstance(self._leant[name, on], Body):
                raise NotImplementedError(f"{name!r}: {on!r} is a figure's and goes by its own feet and poses: `moves` takes along things")
            them = [(c, d) for c, d in zip(contacts, deep) if c.of == (name, on) and c.lies]
            most = them[0][1]
            for _, d in them[1:]:
                most = X.maximum(most, d)
            if on not in self._shoves:
                self._shoves[on] = shoved(on.of)
            self._shoves[on].by(self, (name, on), self._leant[name, on].way, most * self._size(), them[0][0].much * self._said[name, "moves"].node.read("value", 0))

    def _by_face(self, contacts: Sequence[_Contact]) -> list[list[int]]:
        """Which of the contacts are on one face, for each face of a thing."""
        them: list[tuple[Straight, list[int]]] = []
        for i, c in enumerate(contacts):
            if c.body is None:
                f = self._leant[c.of]
                on = next((on for g, on in them if g.of is f.of and np.allclose(now([g.a, g.b], "a side"), now([f.a, f.b], "a side"))), None)
                if on is None:
                    them.append((f, on := []))
                on.append(i)
        return [on for _, on in them]

    def _arms_near(self, contacts: Sequence[_Contact]) -> list[tuple]:
        """The arms that can come to what the body leans on: of a figure that faces us those on that side."""
        s, side = self.skeleton, contacts[0].toward
        try:
            arms = self.limbs.arms
        except ValueError:
            return []
        return [arm for arm in arms if s.profile or side * (s.rest[arm[0]][0] - s.rest[s.root][0]) > 0]

    def _clears(self, them: Sequence[tuple[str, str, Skin]], contact: _Contact, placed: Mapping[str, Placed], kept: Mapping, past: Mapping, more: Callable, free: Callable = lambda joint: 1.0) -> dict:
        """How far a head turns on its neck, or an arm at its shoulder and then at its elbow, for that not to go into what the body leans on, whose face goes on past the part.
        `them`: joints, one beyond the other, and the skin of what each is to keep off; `kept`: how far they have turned for it already as they are `placed`, for this gives how much more; `past`: `_goes_past`;
        `more(place)`: how much deeper a place there comes by what the body has yet to do; `free(joint)`: by how much it is its to turn."""
        (nx, ny), out, went = contact.face.out, {}, []

        def goes(x, y, turned):
            for about, turn in turned:
                x, y = _about((x, y), about, turn)
            return x, y

        for joint, _, skin in them:
            (x, y), had, may, soft = goes(*placed[joint][:2], went), kept.get(joint, 0.0), None, .04 * skin.size
            places, high = [goes(*p, went) for p in self._skin_at(skin, placed)], contact.face.depth((x, y)) + more((x, y))
            for turn in (-had, 0.0):  # as if it had not turned, for how deep it may be; and then from where it is, for a round thing has turned another side to the face
                if may is not None and joint not in kept:
                    turn = goes_on
                deep, at = _deepest(places if isinstance(turn, float) and not turn else [goes(*p, [((x, y), turn)]) for p in places], skin.size, contact.face)
                deep = deep + more(at)
                into, aside = deep - high, (at[0] - x) * ny - (at[1] - y) * nx  # from the joint towards the face, and to the left of that
                long = X.sqrt(into * into + aside * aside + 1e-12)
                if may is None:
                    near = X.maximum(deep + soft, 0.0)
                    may = deep - X.where(deep < soft, near * near / (4 * soft), deep)
                    if joint in kept:
                        continue
                out_by, there = (X.arccos(X.clip(v / long, -1.0, 1.0)) for v in (may - high, into))  # from the straight way to the face
                to = X.where(aside * past[joint][1] >= 0, out_by - there, X.where(out_by > there, out_by + there, 0.0))
                goes_on = turn + X.where(past[joint][1] < 0, -to, to)
            out[joint] = _ease(2.0 * contact.much) * self._hangs_free(joint) * free(joint) * past[joint][0] * (had + goes_on) - had
            went.append(((x, y), out[joint]))
        return out

    def _goes_past(self, them: Sequence[tuple[str, str, Skin]], face: Plane, posed: Mapping[str, Placed]) -> dict:
        """By how much each of some joints turns out of the way of a face. One that a pose has point straight at it goes past before the thing: on its way from below to above an arm can't be kept
        out of a wall all the while by any turn, and would be on this side of it on one frame and on that on the next. And on which side of the straight way it is, by the pose too, for how the body
        comes to stand goes by the arm."""
        out, by = {}, 1.0
        for joint, on, _ in them:
            a, b = posed[joint], posed[on]
            x, y = b.x - a.x, b.y - a.y
            aside = x * face.out[1] - y * face.out[0]
            by = by * _ease(abs(aside) / (PASSES * X.sqrt(x * x + y * y + 1e-12)))  # and what hangs from it with it
            out[joint] = by, aside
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
        if self._views is not None and contacts[0].face is not None:  # it may turn round meanwhile
            side = X.where(contacts[0].face.out[0] > 0, -1.0, 1.0)
        for c in contacts:
            if not isinstance(c.pushes, X.Expr) and not c.pushes:
                continue
            much = X.maximum(much, c.much * c.pushes)
        if not legs or not isinstance(much, X.Expr):
            return dict(posed)
        goes, feet = _ease(much / SOON), sorted((leg[2] for leg in legs), key=lambda foot: s.rest[foot][0])
        for behind, steps in ((feet[0], side), (feet[-1], -side)) if self._views is not None else ((feet[0 if side > 0 else -1], 1.0),):
            it = goes * X.maximum(steps, 0.0) if self._views is not None else goes
            self._set_back[behind] = -side * BACK * long * it, LIFTED * long * 4.0 * it * (1.0 - it)
        read = lambda what: posed.get((s.root, what), 0.0)  # noqa: E731
        return {**posed, (s.root, "y"): read("y") - DOWN * long * much, (s.root, "turn"): read("turn") - side * FORWARD * much}

    def _comes(self, way: _Way, on: str, face: Plane, at: tuple, placed: Mapping[str, Placed], about: tuple):
        """How much deeper a place of what is drawn at the joint `on` comes into a face by one of the ways, for as much of that as 1. A joint's own turn takes what is drawn there half along and half
        not, which is left out."""
        nx, ny = face.out
        if way.kind in ("across", "up"):
            return -nx if way.kind == "across" else -ny
        if way.joint is not None and way.joint not in _up_from(self.skeleton, on)[0 if on == self.skeleton.root else 1:]:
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


def least(rows: Sequence[Sequence], costs: Sequence[float], short: Sequence, firm: Sequence | None = None) -> list:
    """Of all that makes each row's sum what it falls `short`, what costs least. `firm`: how much each row counts, 1 altogether; one that counts for little gives way to the others."""
    n = len(rows)
    a = [[sum((x * y / c for x, y, c in zip(p, q, costs)), 1e-9 if i == j else 0.0) for j, q in enumerate(rows)] for i, p in enumerate(rows)]
    for i, f in enumerate(firm or ()):
        a[i][i] = a[i][i] * (1.0 + .3 * (1.0 - f) / (f + 1e-3))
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


def _carried(holder, rest: Sequence[float], but: Sequence = ()) -> np.ndarray:
    """All along the outlines of what a joint carries whole, in the figure's coordinates as it was drawn, `but` the heads there. They are read and stay as they are: a part that bends has
    its own cut for that, one that doesn't may be lit by the outline it has."""
    turn, out, those = np.linalg.inv(holder._Mi), [], {id(h) for m in but for h in outlines(m)}
    for h in outlines(holder):
        if id(h) in those:
            continue
        node, bent = h.node, getattr(h, "_bent", None) is not None
        if not bent and (type(node) is not Path or getattr(h, "_expression_path", False)):
            continue
        try:
            M, t = map_of(h, holder)
        except (TypeError, ValueError, NotImplementedError):
            continue
        M, t = turn @ M, turn @ t + np.asarray(rest, float)
        if (edge := edge_of(h, M, t)) is None:
            edge = all_along(node.verbs, np.asarray(node.terms[0][0] if bent else node.points, float).reshape(-1, 2) @ M.T + t)
        out.append(edge)
    return np.concatenate(out) if out else np.zeros((0, 2))


__all__ = ["Against", "Rests", "WORDS", "told"]
