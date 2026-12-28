"""The body of a drawn figure answers its hands, feet and eyes: `P.Rig(..., answers=1)`.

A pose says what the ends of a figure do and what for: `{"right hand": {"at": crate, "pushes": .8}}`. What hips, back, shoulders and feet do for that is worked out here at each pose of
an act, by a body in space that has to be in balance (`balance`), and comes to the figure as **values of its own, added to what the pose says**, as a walk's are. So a pose is what
the author said: he names it, saves it and mixes it, and what he says of a part stays as he said it. In a frame nothing is solved: it reads those values.

**Each part at its time.** What works goes from the ground up: a foot is set, the hips go, then the chest, the shoulders and the hand. What only reaches, points or looks begins with eyes
and hand, and the body comes after. The harder it works the more it is the first (`FIRST`).

The controls are all of one name, `ANSWERS`. An author says "much" of it and how hard a hand works, `(hand, one of WORKS)`; the rest are what comes of it, `(joint, "x" | "y" | "turn" | "twist")`
of a foot how far it has gone and how far its heel is up, `(foot, "goes x" | "goes y" | "tips")`, and of a figure drawn from several sides, which is posed in the plane that it was drawn in from the side, how
far its hips are to its left of that, `(the hips, "aside")`."""

from __future__ import annotations

import math
from typing import Callable, Mapping, NamedTuple, Sequence
from zlib import crc32

import numpy as np

from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.values import fold

from . import balance
from .balance import HARDEST, Body, Told, solve
from .forces import ANSWERS, GIVES, LEFT, MUCH, WORKS, amount, is_answer, is_said
from .gaze import AT, GAZE, is_share
from .moving import FALLS_AT, goes
from .paces import Legs
from .places import Follow, is_place, is_rest
from .pose import TURN, Pose, Way, _slopes, act
from .reads import by_itself, goes_with, leaves_of, now, write
from .skeleton import HIPS, SHOULDERS, SIDES, Moves, Skeleton
from .waiting import STANDS, stands
from .walk import sole_of

#: How long before a pose the body is thought to set out for it, in seconds, where the way there is looked for (`moving`).
TAKES = .5
#: What of the body's lean the head doesn't take along when it does nothing but look ahead, what of it when he pushes with all he has, and when he pulls so; and how far his chin comes in under a load, in radians.
UPRIGHT, PUSHES, PULLS, LOADED = .74, .22, 1.05, .20
#: What of a lean arms that hang or are held up in the air don't take along.
HANGS = .90
#: How many moments a second the body is worked out at; how long it has to come to rest after the last pose, how long after one that nobody saw the end of, and how long before and after anything changes it may be on its way.
EACH, RESTS, HOLDS, NEAR = 16, 1.0, .6, .9
#: With what force somebody leans on something who doesn't push, for all of its `press`, by the body's weight.
LEANS_ON = .25
#: How long it takes a force to come on, and how much longer the hardest. And how long what gives way holds yet.
COMES_ON, AT_ONCE = (.12, .30), .05
#: Nobody pushes evenly with all he has: by how much of it he heaves, and how long each time takes, in seconds.
HEAVES = .13, 1.15
#: How long it takes somebody to do anything about that, in seconds, and how long the foot that catches him is on its way.
STARTLED, CATCHES = .14, .27
#: And how far that foot comes by then at the most, in legs.
SWINGS = 1.6
#: What is left of how far off his weight he pressed the ground: legs that nothing holds against any more push less.
YIELDS = .7
#: How dear it is that he bends or straightens until that foot is down, and how much of it that he goes up or down; and how much farther he tips over that way, whom nothing holds now, in radians.
STIFF, TIPPED = (2.2, .4), .34
#: Who is out of balance where an act begins, because something else has put him there, is in it again after so many seconds.
BACK_IN = .7
#: How long after that he comes to stand as one stands.
RECOVERS = .55
#: How long one step takes, in seconds, how much longer for each leg that it goes, and the least while he keeps up with something; how high the foot comes, by how far it goes and at most, in legs.
STEP, LIFTS = (.30, .16, .20), (.20, .11)
#: How much quicker he is at the most where there is less time, but where he keeps up with what goes along with his hands.
HURRIES = .70
#: And the least that one takes whose foot a pose has somewhere at its moment, or before what he works against gives way.
SQUEEZED = .06
#: Who goes down for something has set his feet when so much of the time to there is still to come.
FIRST = .5
#: Farther than so many legs both feet go by turns, in steps that are no longer.
ONE_STEP = .55
#: How much easier it has to be elsewhere for the feet to go there.
STAYS = .030
#: How dear it is to go back to where he stood, for each leg that this is far: who has gone along with something is there now.
BACK = .6
#: How much more so while he works as hard as he can; and what is left of a push or a pull while a foot is off the ground.
BRACED, STEPPING = 12.0, .2
#: After how many legs that a thing goes with his hands he looks again where he stands.
ALONG = .42
#: How far past the other foot one is set then, in legs; and how dear a step is that is shorter than half a leg.
PASSES, SHORT = .28, .4
#: How dear it is to stay with the feet apart where nothing asks for it, from how far on, in legs.
ASTRIDE = .22, 1.6

#: How long a turn takes that isn't told, in seconds, and how much longer for each radian; from how far on he steps round, and from where in three steps.
TURNS, ROUND = (.40, .28), (.45, 1.9)

#: How far his hips go over the foot that stands meanwhile, and how long before that they set out and after it are back, in seconds.
OVER, SETTLES = .7, .12
#: How much sooner than the body the head goes round, in seconds.
AHEAD = .22
#: Who looks aside by so many radians, how far that takes his chest on his hips, and his hips: what people do (`people.LOOKS`) from where a drawn head is well round on its neck.
TWISTS = (.6, .0, .0), (1.05, .13, .10), (1.57, .35, .26), (2.3, .55, .50), (3.2, .6, .6)

_OF_JOINT = ("x", "y", "turn", "twist")
_FEET = ("goes x", "goes y", "tips")
#: How much of standing as one stands who is told nothing (`waiting`) there is of hips and of chest: none of it while he works. And how many seconds of that he has stood so.
HIPS_REST, CHEST_REST, STOOD = ((ANSWERS, ("rests", k)) for k in ("hips", "chest", "seconds"))


# -- a figure as a body --------------------------------------------------------------------------
class _Frame(NamedTuple):
    """A figure as a body in space (`Body`), and which of its joints is what. All that there are two of is left first."""

    body: Body
    legs: tuple
    arms: tuple
    spine: tuple[str, ...]  #: the joints of the back that turn what carries the arms, from the one after the hips on
    above: tuple[str, ...]  #: what the back has over them, a neck and a head
    x: float  #: where between its feet is
    ground: float
    side: int  #: of one that faces us the sign of x at its left, and 0 for one seen from the side
    profile: int
    still: np.ndarray  #: what comes out for it as it was drawn, of which nothing is made

    @property
    def axis(self) -> int:
        """Which way over the ground is seen: forward, or to its left."""
        return 0 if self.profile else 1

    @property
    def sign(self) -> int:
        """And that way's sign in the drawing."""
        return self.profile or self.side

    @property
    def own(self) -> bool:
        """Whether each arm has a shoulder of its own."""
        return bool(self.arms) and self.arms[0][0] != self.arms[1][0]

    def inwards(self, x, y) -> tuple:
        """What a place of its drawing is as forward and left, up."""
        return (self.profile * (x - self.x), 0.0, y - self.ground) if self.profile else (0.0, self.side * (x - self.x), y - self.ground)

    def along(self, x, y) -> tuple:
        """And a way in it."""
        return (self.profile * x, 0.0, y) if self.profile else (0.0, self.side * x, y)

    def by_joints(self, s: Skeleton, W: Mapping) -> dict:
        """What ways of the body, by `balance.WAYS`, are of the joints of its drawing, numbers or expressions."""
        b, P, sign = self.body, self.profile, self.sign
        lean, bend = (W["hips nod"], W["chest nod"]) if P else (W["hips tilt"], W["chest tilt"])
        out = {(s.root, "x"): sign * b.L * W["hips f" if P else "hips l"], (s.root, "y"): b.L * W["hips z"], (s.root, "turn"): -sign * lean}
        for j in self.spine:
            out[j, "turn"] = -sign * bend / len(self.spine)
        if s.root in s.carriers:
            out[s.root, "twist"] = -W["hips yaw"]
        if self.spine and self.spine[-1] in s.carriers:
            out[self.spine[-1], "twist"] = -(W["hips yaw"] + W["chest yaw"])
        for side, (top, _, _) in zip(SIDES, self.arms if self.own else ()):
            if f"{side} shoulder f" in W:
                out[top, "x"], out[top, "y"] = P * b.A * W[f"{side} shoulder f"], b.A * W[f"{side} shoulder z"]
        return out


def _frame(rig) -> _Frame | None:
    s = rig.skeleton
    try:
        limbs = rig.limbs
    except ValueError:
        return None
    if isinstance(limbs, Legs) or limbs.back is None or not rig._stands_on():
        return None
    legs, arms, sole = limbs.legs, limbs.arms, rig._sole or sole_of(limbs.leg)
    back = [j for j in s.chains[limbs.back] if j != s.root]
    if not back:
        return None
    carrier = (s.parent[arms[0][0]] if arms[0][0] != arms[1][0] else arms[0][0]) if arms else back[0]
    if carrier in back:
        k = back.index(carrier) + 1
        spine, above = tuple(back[:k]), tuple(back[k:])
    elif carrier == s.root:
        spine, above = (), tuple(back)
    else:
        return None
    middle = sum(s.rest[leg[2]][0] for leg in legs) / 2
    ground = min(s.rest[leg[2]][1] for leg in legs) - sole.ankle
    left, right = legs
    side = 0 if s.profile else 1 if s.rest[left[0]][0] + s.rest[left[2]][0] >= s.rest[right[0]][0] + s.rest[right[2]][0] else -1
    views = getattr(rig, "_views", None)

    def place(j: str, wide: float = 0.0) -> np.ndarray:
        x, y = s.rest[j]
        if s.profile:
            aside = views.across[j] if views is not None else wide * limbs.leg * (1 if j.startswith(SIDES[0]) else -1 if j.startswith(SIDES[1]) else 0)
            return np.array([s.profile * (x - middle), aside, y - ground])
        return np.array([0.0, side * (x - middle), y - ground])

    long = lambda j: math.hypot(*s.bone(j))  # noqa: E731
    hips = place(s.root)
    # A back of several joints bends as at the middle of them.
    chest = np.mean([place(j) for j in spine], axis=0) if spine else hips + .4 * (place(above[0]) - hips)
    neck = place(above[0]) if above else chest + (chest - hips)
    top = place(above[-1]) if above else neck
    up = top - hips
    head = top + .16 * up if len(above) > 1 or not above else neck + .3 * up
    both = lambda k, wide, among: np.stack([place(limb[k], wide) for limb in among])  # noqa: E731
    if arms:
        shoulders, hands, arm = both(0, SHOULDERS, arms), both(2, SHOULDERS, arms), tuple(min(long(a[k]) for a in arms) for k in (1, 2))
    else:
        shoulders, hands, arm = np.stack([chest, chest]), np.stack([chest, chest]), (1.0, 1.0)
    body = Body(hips, chest, neck, head, shoulders, both(0, HIPS, legs), both(2, HIPS, legs), hands, arm, tuple(min(long(a[k]) for a in legs) for k in (1, 2)), (sole.ankle, sole.heel, sole.ball), bool(arms))
    return _Frame(body, legs, arms, spine, above, middle, ground, side, s.profile, solve(body, Told.of(body, 1)).x[0])


class _Moment(NamedTuple):
    """What is said of a figure at a pose, or on the way between two, as its body is told it."""

    t: float
    told: Told
    said: np.ndarray  #: what poses have of `balance.WAYS`
    put: np.ndarray  #: by how much each foot is put somewhere
    much: float
    work: float  #: how hard it works, 0 to 1 and more
    walks: float  #: by how much a walk has its legs
    force: np.ndarray  #: 2 x 3, what each hand works with
    gives: float  #: by how much what it works against gives way here
    works: np.ndarray  #: 3, with what force its body itself works where it lies on something
    away: np.ndarray  #: how far over the ground each foot that is put somewhere is from where it would stand

    @property
    def whole(self) -> np.ndarray:
        """All of its force."""
        return self.force.sum(0) + self.works


class _Stand(NamedTuple):
    """How the body stands at a moment: what it does by itself, by `balance.WAYS`, and that by the figure's controls."""

    m: _Moment
    own: np.ndarray
    row: dict
    feet: np.ndarray  #: how far each foot would be from home over the ground with all of its answer
    there: np.ndarray  #: and how far it is


class _Stretch(NamedTuple):
    """The body through a stretch of an act: what is said at each of its moments, and how it stands there."""

    times: np.ndarray
    moments: list
    told: Told
    x: np.ndarray  #: by `balance.WAYS`
    b: balance.Bearing

    def until(self, t: float) -> "_Stretch":
        """As much of it as is before that."""
        k = int(np.searchsorted(self.times, t - 1e-6))
        return _Stretch(self.times[:k], self.moments[:k], self.told.rows(np.arange(k)), self.x[:k], self.b.rows(np.arange(k)))


class _Asked:
    """What the body of a figure `rig` does through the poses of an act: `start`, where it stands before, `how` the act goes and how much of it there is, `answers`, where an act says it."""

    def __init__(self, rig, frame: _Frame, start: Mapping, how: Mapping, answers: float | None = None, beside: "_Beside | None" = None):
        self.reads = (lambda t: {}) if beside is None else beside.reads
        self.it, self.s, self.frame, self.start, self.how, self.answers = rig._itself, rig.skeleton, frame, start, how, answers
        self.others: Mapping = {}
        self.touching: list | None = None
        self.anew = False  # whether he is at once as the first pose has him
        self.gave: list = []

    def _moments(self, keys: Mapping[float, Mapping], ways: Mapping) -> list[_Moment]:
        """What is said at each pose: of what a pose doesn't name what was before."""
        it, state, out = self.it, {**{c: self.it._at_rest(c) for c in ways}, **self.start}, []
        for c in ways:
            if c[0] in self.s.rest or c[0] == ANSWERS or is_rest(c[1]):
                it._value(c)
        it._settle()
        times = sorted(keys)
        if not times or times[0] > 0:
            out.append(self._moment(0.0, dict(state), {}))
        for t in times:
            for c, w in ways.items():
                if c[0] == ANSWERS or c[1] in _OF_JOINT or c[1] in ("swing", "stretch"):
                    if c in keys[t]:
                        state[c] = float(keys[t][c])
                else:
                    state[c] = float(w(np.array([t]))[0])
            out.append(self._moment(t, dict(state), keys[t]))
            for c, v in keys[t].items():  # what has given way isn't worked against until somebody says so again
                if c[0] == ANSWERS and c[1][1] == GIVES and v:
                    state.update({k: state[k] * (1.0 - v) for k in (*((ANSWERS, (c[1][0], w)) for w in WORKS), (c[1][0], "pushes")) if k in state})
        return out

    def _moment(self, t: float, state: Mapping, named: Mapping) -> _Moment:
        """What the body is told at the second `t`, where the controls are as `state` has them."""
        it, s, b = self.it, self.s, self.frame.body
        posed = {c: v for c, v in state.items() if c[0] in s.rest and (c[1] in _OF_JOINT or c[1] in ("swing", "stretch"))}
        instead = {**self.reads(t), **{it._said[c].node.read("value", 0).owner: v for c, v in state.items() if c in it._said}}
        number = lambda values: now(values, "what a body answers", later=t, instead=instead)  # noqa: E731
        steps = dict(zip(it._steps, number([v.node.read("value", 0) for v in it._steps.values()]).tolist())) if it._steps else {}
        gone = steps.get("x", 0.0), steps.get("y", 0.0)
        placed = s.placed(Moves.said(posed), m=np)
        told, much = Told.of(b, 1), state.get(MUCH, it.answers) if self.answers is None or MUCH in named else float(self.answers)
        self._tell_body(told, posed, placed, named)
        self._tell_arms(told, state, posed, placed, number, gone)
        self._tell_rests(told, t, number, gone)
        work = float(np.linalg.norm(told.force[0].sum(0) + told.works[0])) / HARDEST
        said = told.wants[0].copy()
        put, away = self._tell_legs(told, posed, steps, number, gone)
        told.force *= max(much, 1.0)
        told.works *= max(much, 1.0)
        told.dear[:] = 1.0 / max(much, 1.0) ** 2
        gives = max((float(v) for c, v in named.items() if c[0] == ANSWERS and c[1][1] == GIVES), default=0.0)
        return _Moment(t, told, said, put, much, min(work, 1.5), steps.get("held", 0.0), told.force[0] * told.on[0][:, None], gives if work > .05 else 0.0, told.works[0].copy(), away)

    def _tell_body(self, told: Told, posed: Mapping, placed: Mapping, named: Mapping) -> None:
        """What is said of the body itself: how far it is out of the place and the turn that it was drawn in. That stays."""
        s, frame = self.s, self.frame
        L, P = frame.body.L, frame.profile
        whole = all((j, "turn") in named and (j, "x") in named for j in s.rest)  # as `figure.rest` says it: that says nothing of any one part

        def say(way: str, v: float, *controls) -> None:
            told.wants[0, _W[way]] = v
            told.held[0, _W[way]] = abs(v) > 1e-9 or not whole and any(c in named and (ANSWERS, (c[0], LEFT)) not in named for c in controls)

        root = placed[s.root]
        say("hips f" if P else "hips l", frame.sign * (root.x - s.rest[s.root][0]) / L)
        say("hips z", (root.y - s.rest[s.root][1]) / L)
        low = root.turn + self._bent(placed, 0)
        high = (placed[frame.spine[-1]].turn if frame.spine else root.turn) + self._bent(placed, len(frame.spine))
        say("hips nod" if P else "hips tilt", -frame.sign * low, (s.root, "turn"), *((j, "swing") for j in frame.spine[:1]))
        say("chest nod" if P else "chest tilt", -frame.sign * (high - low), *((j, "turn") for j in frame.spine), *((j, "swing") for j in frame.spine[1:]))
        hips = posed.get((s.root, "twist"), 0.0)
        chest = posed.get((frame.spine[-1], "twist"), hips) if frame.spine else hips
        say("hips yaw", -hips, (s.root, "twist"))
        say("chest yaw", hips - chest, *((j, "twist") for j in frame.spine[-1:]))
        for side, (top, _, _) in zip(SIDES, frame.arms if frame.own else ()):
            for k, axis, sign in (("x", "f", P), ("y", "z", 1)):
                if v := sign * posed.get((top, k), 0.0):
                    say(f"{side} shoulder {axis}", v / frame.body.A)
        for i in (0, 1):  # which way over the ground isn't seen isn't gone
            told.held[0, 13 + 2 * i + (1 - frame.axis)] = True

    def _bent(self, placed: Mapping, k: int) -> float:
        """How far the back's bone from its `k`th joint on is turned besides what turns that joint: by the swing of a chain that is bent."""
        s, js = self.s, (*self.frame.spine, *self.frame.above)
        if k >= len(js):
            return 0.0
        j, p = js[k], s.parent[js[k]]
        (a, b), (x, y) = s.bone(j), (placed[j].x - placed[p].x, placed[j].y - placed[p].y)
        c, d = math.cos(placed[p].turn), math.sin(placed[p].turn)
        a, b = c * a - d * b, d * a + c * b
        return math.atan2(a * y - b * x, a * x + b * y) if math.hypot(x, y) > 1e-9 and math.hypot(a, b) > 1e-9 else 0.0

    def _tell_arms(self, told: Told, state: Mapping, posed: Mapping, placed: Mapping, number: Callable, gone: tuple) -> None:
        """Where the hands are put and how hard they work there, and how the others are held."""
        s, frame, b = self.s, self.frame, self.frame.body
        turned = placed[frame.spine[-1] if frame.spine else s.root].turn
        c, sn = math.cos(turned), math.sin(turned)
        for i, (top, elbow, hand) in enumerate(frame.arms):
            long = [math.hypot(*s.bone(j)) for j in (elbow, hand)]
            told.arm[0, i] = sum(v * posed.get((j, "stretch"), 1.0) for v, j in zip(long, (elbow, hand))) / sum(long)
            dx, dy = placed[hand].x - placed[top].x, placed[hand].y - placed[top].y
            told.hang[0, i] = np.array(frame.along(c * dx + sn * dy, c * dy - sn * dx)) + (0.0, b.hands[i, 1] - b.shoulders[i, 1] if frame.profile else 0.0, 0.0)
            to, on = self._goes_to(hand, number, gone)
            if to is None:
                continue
            told.on[0, i] = min(max(on, 0.0), 1.0)
            at = np.array(frame.inwards(*to))
            at[1 - frame.axis] = b.shoulders[i, 1] * .7 if frame.profile else .55 * b.A
            told.hands[0, i] = at
            told.force[0, i] = self._force(hand, state, at, b.shoulders[i])
        # Two hands that work at one time share it: how hard is how hard he works, and not each of them.
        hard = np.linalg.norm(told.force[0], axis=1)
        if hard.all():
            told.force[0] *= (hard / hard.sum())[:, None]

    def _tell_rests(self, told: Told, t: float, number: Callable, gone: tuple) -> None:
        """What of the body itself lies on something (`against`), where that is, and with what force it works there."""
        it, frame = self.it, self.frame
        if self.touching is None:
            still, self.touching = self.s.placed(Moves.said({}), m=np), []
            for c in it._contacts() if any(c[1] == "rests" for c in it._said) else ():
                low = c.joint not in frame.spine and c.joint not in {top for top, *_ in frame.arms if frame.own}
                if c.lies and (not low or c.joint == self.s.root):
                    self.touching.append((c.of[0], low, [c.much, c.press, c.pushes, *c.face.at, *c.face.out, *it._touch(c, still)[1]]))
        rows = []
        for name, low, them in self.touching:
            on, press, pushes, x, y, nx, ny, px, py = number(them).tolist()
            if any(n == name and since + 1e-6 < t < until - 1e-6 for n, since, until in self.gave):
                press = pushes = 0.0
            if on > 1e-3:
                x, y = (x, y) if it._views is not None else (x - gone[0], y - gone[1])
                rows.append((on, low, frame.inwards(px, py), frame.inwards(x, y), frame.along(nx, ny), on * (HARDEST * pushes + LEANS_ON * press)))
        rows = sorted(rows, key=lambda r: -r[0])[:2]
        for k, (on, low, at, face, out, _) in enumerate(rows):
            told.rests[0, k], told.low[0, k], told.spots[0, k], told.faces[0, k], told.outs[0, k] = on, low, at, face, out
        if rows:
            hard = max(r[5] for r in rows)
            told.works[0] = -hard * np.mean([r[4] for r in rows], 0)

    def _tell_legs(self, told: Told, posed: Mapping, steps: Mapping, number: Callable, gone: tuple) -> tuple:
        """Where the feet are, by all that is said; by how much each is put there, and how far that is from where it stands else. He stands between them, wherever that is, as he stood where he was drawn."""
        s, frame, b, put, away = self.s, self.frame, self.frame.body, np.zeros(2), np.zeros(2)
        for i, (hip, knee, foot) in enumerate(frame.legs):
            to, on = self._goes_to(foot, number, gone)
            x, y = s.rest[foot][0] + steps.get(f"{SIDES[i]} foot x", 0.0) - gone[0], s.rest[foot][1] + steps.get(f"{SIDES[i]} foot y", 0.0) - gone[1]
            if own := {c: v for c, v in posed.items() if c[0] in (hip, knee, foot) and c[0] != s.root}:  # as its leg's own angles have it
                at = s.placed(Moves.said(own), m=np)[foot]
                x, y = x + at.x - s.rest[foot][0], y + at.y - s.rest[foot][1]
            if to is not None:
                away[i] = frame.inwards(*to)[frame.axis] - frame.inwards(x, y)[frame.axis]
                x, y = x + on * (to[0] - x), y + on * (to[1] - y)
            at = frame.inwards(x, y)
            told.feet[0, i, frame.axis], told.feet[0, i, 2] = at[frame.axis], at[2]
            told.bears[0, i] = 1.0 - _smooth((at[2] - b.sole[0]) / (.10 * b.L))
            told.steps[0, i], put[i] = float((to is None or on < 1e-6) and told.bears[0, i] > .99), on
        off = (told.feet[0] - b.ankles) * [frame.axis == 0, frame.axis == 1, 1.0]
        off[:, 2] *= told.bears[0]
        told.wants[0, :3] += off.mean(0) / b.L * ~told.held[0, :3]
        return put, away

    def _goes_to(self, end: str, number: Callable, gone: tuple) -> tuple:
        """Where a hand or a foot is put, in the figure's drawing where that stands before it has gone anywhere, and how much; None where it is put nowhere."""
        it, to, on = self.it, None, 0.0
        if (put := it._placing(end)) is not None:
            (x, y, *_), much = put
            x, y, on = number([x, y, much]).tolist()
            to = (x, y) if on > 1e-6 else None
        if end in it._hands:
            much, (x, y) = it._hands[end][0].node.read("value", 0), it.skeleton.rest[end]
            for (a, c), share in it._goals(end):
                x, y = x + (a - x) * share, y + (c - y) * share
            x, y, more = number([x, y, much]).tolist()
            if more > 1e-6:
                to = (x, y) if to is None else tuple(a + (b - a) * more for a, b in zip(to, (x, y)))
                on = 1.0 - (1.0 - on) * (1.0 - more)
        return (None, 0.0) if to is None else ((to[0] - gone[0], to[1] - gone[1]), on)

    def _force(self, hand: str, state: Mapping, at: np.ndarray, shoulder: np.ndarray) -> np.ndarray:
        """With what force a hand works at the place it is at, by the body's weight."""
        frame, (own, x, y) = self.frame, (state.get((ANSWERS, (hand, w)), 0.0) for w in WORKS)
        out = np.array(frame.along(x, y))
        own += state.get((hand, "pushes"), 0.0) * state.get((hand, "rests"), 0.0)  # where it is against something, that is said there
        if own:
            # Away from the body, or towards it: level all the way from his hips to his shoulders, for a rope that is pulled in to the belly comes from where it came from; what is over his head or at his feet goes up and down.
            d = at - shoulder
            d[1 - frame.axis] = 0.0
            d[2] = max(d[2], 0.0) + min(at[2] - frame.body.hips[2], 0.0)
            level = math.copysign(1.0, d[frame.axis] or 1.0)
            steep = _smooth((math.atan2(abs(d[2]), abs(d[frame.axis])) - .75) / .45)
            way = np.zeros(3)
            way[frame.axis], way[2] = (1.0 - steep) * level, steep * math.copysign(1.0, d[2])
            out = out + own * way / np.linalg.norm(way)
        return HARDEST * out

    # -- what comes of it -------------------------------------------------------------------
    def _stand(self, m: _Moment, was: "_Stand | None", fixed: bool = False, along: float = 0.0) -> "_Stand":
        """How the body stands at a moment, by the one before. The feet stay where they are as long as one stands well there; else they go home, or to where it is better. `fixed`: they are put where they are; `along`: he goes
        that way with what he has hold of, and a step costs nothing, but for small ones."""
        frame, b, a, way = self.frame, self.frame.body, self.frame.axis, np.sign(along)
        there = np.array([frame.sign * self.start.get((ANSWERS, (leg[2], "goes x")), 0.0) for leg in frame.legs]) if was is None else was.there
        feet = there / min(max(self.start.get(MUCH, self.it.answers), .05), 1.0) if was is None else was.feet
        own = self._began() if was is None else was.own
        c = 7 if along else 5  # where they stand, at home, with both free to go elsewhere, and with one; and with the one going past the other
        told = m.told.rows([0] * c)
        may = told.steps[0] * (m.walks < .5) * (not fixed)
        free = told.steps[0] * (m.walks < .5) > 0
        goes = np.array([[0, 0], [0, 0], [1, 1], [1, 0], [0, 1], [1, 0], [0, 1]])[:c] * may
        told.steps[:] = goes
        stands = feet * free * (np.array([1, fixed, 1, 1, 1, 1, 1])[:c, None])
        told.feet[..., a] += stands
        told.wants[:, a] += stands.mean(1) / b.L * ~told.held[:, a]
        force = m.whole
        hard = min(abs(force[a]) / HARDEST, 1.2)
        if hard:  # from where it looks for a better place: one foot behind the hips where he pushes, before them where he pulls
            told.wants[2:, 13 + a + 2 * (force[a] > 0)] = -.35 * np.sign(force[a]) * hard
            told.wants[3:, [13 + a, 15 + a]] *= goes[3:] > 0
        for i in (0, 1) if along else ():
            far = told.feet[5 + i, 1 - i, a] - told.feet[5 + i, i, a] + PASSES * b.L * way
            told.wants[5 + i, 13 + a + 2 * i] = far / b.L if far * way > 0 else 0.0
        looks = [m.told.wants, m.said + own * ~m.told.held]  # there may be more than one good way, and one looks from where one stands
        if force[2] > 0:
            looks.append(m.told.wants + _SQUATS * ~m.told.held)
        n, feet_ = len(looks), np.arange(len(_W)) >= 13
        tried = solve(b, told.rows(np.tile(np.arange(c), n)), np.concatenate([told.wants, *(np.where(feet_ * (np.arange(c) > 4)[:, None], told.wants, x) for x in looks[1:])]))
        got = tried.rows(np.argmin(tried.cost.reshape(n, c), 0) * c + np.arange(c))
        apart = np.abs(told.feet[:, 0, 0] - told.feet[:, 1, 0]) / b.L
        astride = ASTRIDE[1] * np.maximum(apart - ASTRIDE[0], 0.0) ** 2 * (goes.max(1) == 0) * (1.0 - min(hard, 1.0))
        gone = (stands[1] != stands[0]).sum()
        stays = STAYS * (1.0 + BRACED * (not along) * min(1.0, m.work, 0.0 if was is None else was.m.work))
        home = .5 * stays * gone + BACK * max(abs(stands[0].mean()) / b.L - .3, 0.0) + float(((balance.DEAR[13] * stands[0] / b.L) ** 2).sum())  # as far as a foot goes anywhere else
        price = np.array([0.0, home if gone else 9.0, *(stays * goes[2:].sum(1) + 9.0 * (goes[2:].max(1) == 0))])
        if along:
            price = price + SHORT * (np.maximum(.5 - np.abs(got.x[:, [13 + a, 15 + a]]), 0.0) * goes).sum(1)
        k = int(np.argmin(got.cost + astride + price))
        if k:
            feet = np.where(free, stands[k] + b.L * got.x[k, [13 + a, 15 + a]] * goes[k], feet)
        own = (got.x[k] - m.said - self.frame.still) * ~m.told.held[0]
        own[13:] = 0.0
        if np.abs(own).max() < 3e-3:  # nothing that anyone sees
            own[:] = 0.0
        if not fixed:
            there = feet * min(max(m.much, 0.0), 1.0)
        put = (m.put > .99) & (m.told.bears[0] > .5)  # that is where it stands from then on
        feet, there = np.where(put, m.away, feet), np.where(put, m.away, there)
        return _Stand(m, own, self._in_drawing(m, own, got, k), feet, there)

    def _began(self) -> np.ndarray:
        """What the body does by itself where the act begins, by `balance.WAYS`."""
        s, frame = self.s, self.frame
        b, P, sign, much = frame.body, frame.profile, frame.sign, self.start.get(MUCH, self.it.answers) if self.answers is None else float(self.answers)
        at = lambda j, k: self.start.get((ANSWERS, (j, k)), 0.0) / min(max(much, .05), 1.0)  # noqa: E731
        out = np.zeros(len(_W))
        out[_W["hips f" if P else "hips l"]], out[_W["hips z"]], out[_W["hips nod" if P else "hips tilt"]] = sign * at(s.root, "x") / b.L, at(s.root, "y") / b.L, -sign * at(s.root, "turn")
        out[_W["chest nod" if P else "chest tilt"]] = -sign * sum(at(j, "turn") for j in frame.spine)
        out[_W["hips yaw"]] = -at(s.root, "twist") if s.root in s.carriers else 0.0
        out[_W["chest yaw"]] = (-at(frame.spine[-1], "twist") if frame.spine and frame.spine[-1] in s.carriers else 0.0) - out[_W["hips yaw"]]
        for side, (top, _, _) in zip(SIDES, frame.arms if frame.own else ()):
            out[_W[f"{side} shoulder f"]], out[_W[f"{side} shoulder z"]] = P * at(top, "x") / b.A, at(top, "y") / b.A
        return out

    def _through(self, stands: Sequence["_Stand"], spans: Sequence, ways: Mapping, since: float, until: float, begins: np.ndarray, speed: np.ndarray, holds: float = math.inf, still: tuple | None = None) -> "_Stretch":
        """The body from the second `since` on, where it is as `begins` says and has a `speed`, until it has come to rest after `until`: all of its moments worked out together (`moving`). `holds`: from then on
        all stays as it is then, for nobody knows better. `still`: until when it still presses the ground where it did, and where that is."""
        b, frame, a = self.frame.body, self.frame, self.frame.axis
        n = max(int(round((until - since) * EACH)), int(until - since > 1e-6))
        step = (until - since) / n if n else 1 / EACH
        n += int(math.ceil((RESTS if holds > until else HOLDS) / step))
        times = since + step * np.arange(n + 1)
        ways = {**ways, **self._feet(stands, spans, ways)}
        at = {c: np.asarray(w(np.minimum(times, holds))) for c, w in ways.items()}
        still_there = np.zeros(n + 1)
        goes_ = [[at.get((ANSWERS, (leg[2], k)), still_there + self.start.get((ANSWERS, (leg[2], k)), 0.0)) for k in ("goes x", "goes y")] for leg in frame.legs]
        rows, moments = [], []
        for r, t in enumerate(np.minimum(times, holds)):
            m = self._moment(float(t), {**self.start, **{c: float(v[r]) for c, v in at.items()}}, {})
            m.told.steps[:] = 0.0
            for i, (along, up) in enumerate(goes_):
                gone = frame.sign * float(along[r]) * (1.0 - m.put[i])
                m.told.feet[0, i, a] += gone
                m.told.wants[0, a] += gone / b.L / 2 * (not m.told.held[0, a])
                m.told.feet[0, i, 2] += float(up[r])
                m.told.bears[0, i] = 1.0 - _smooth((m.told.feet[0, i, 2] - b.sole[0]) / (.05 * b.L))
            moments.append(m)
            rows.append(m.told)
        told = Told.together(rows)
        self._said_by_and_by(told, stands, times)
        ramps = self._course(stands, spans, times, told)
        told.force = np.stack([_strong(r, np.minimum(times, holds)) for r in ramps], 1)
        told.force[..., :2] *= (STEPPING + (1.0 - STEPPING) * np.clip(told.bears.min(1), 0.0, 1.0))[:, None, None]
        told.works *= (STEPPING + (1.0 - STEPPING) * np.clip(told.bears.min(1), 0.0, 1.0))[:, None]
        hard = np.minimum(np.linalg.norm((told.force.sum(1) + told.works)[:, :2], axis=1) / HARDEST, 1.0)
        heaves = 1.0 + HEAVES[0] * hard ** 2 * np.sin(2 * math.pi * times / HEAVES[1])
        told.force[..., :2] *= heaves[:, None, None]
        told.works *= heaves[:, None]
        # What is lifted is heavier while it gathers speed upwards, and lighter as it is let down; and to have it go off to a side, or stop, takes a push.
        there = told.hands * (told.on > .5)[..., None]
        faster = np.zeros((n + 1, 2, 3))
        faster[1:-1] = (there[2:] - 2 * there[1:-1] + there[:-2]) / step ** 2 / (FALLS_AT * b.head[2])
        faster[1:-1][(np.minimum(np.minimum(told.on[2:], told.on[:-2]), told.on[1:-1]) < .9)] = 0.0
        told.force += np.maximum(told.force[..., 2:], 0.0) * np.clip(faster, -.6, .8)
        if still is not None:
            told.still[times < still[0] - 1e-9], told.presses[:] = 1.0, still[1]
            until_, leans = still[2:]
            keeps = np.array([STIFF[1] if w == "hips z" else float(w[:4] in ("ches", "left", "righ") or w == "hips nod") for w in balance.WAYS])
            told.pins += STIFF[0] * (1.0 - np.array([_smooth((t - until_) / .3) for t in times]))[:, None] * keeps
            told.keeps[:] = np.where(told.pins > 0, begins, told.keeps)
            told.keeps[:, _W["hips nod"]] += TIPPED * leans * np.array([_smooth((t - since) / .3) for t in times])
        else:
            first = told.rows([0])
            off = balance.beyond(b, first, balance.stands(b, first, begins[None]))
            told.caught[:] = off[0] * (1.0 - np.array([_smooth((t - since) / BACK_IN) for t in times]))
        at = np.maximum.accumulate([s.m.t - lead for s in stands for lead in (TAKES, 0.0)])
        own = np.stack([v for was, s in zip([stands[0], *stands], stands) for v in (was.own, s.own)])
        guess = np.stack([np.interp(times, at, v) for v in own.T], 1) + np.stack([m.said for m in moments]) + frame.still
        return _Stretch(times, moments, told, *self._windows(b, told, step, begins, speed, guess))

    def _windows(self, b: Body, told: Told, step: float, begins: np.ndarray, speed: np.ndarray, guess: np.ndarray) -> tuple:
        """All of its ways, and how it stands: worked out where anything changes, and at rest between."""
        n = told.n
        moves = np.zeros(n, bool)
        for k, far in (("hands", .004 * b.A), ("force", .004), ("feet", .004 * b.L), ("wants", .003), ("hang", .02 * b.A), ("bears", .01), ("pins", .01), ("on", .004), ("rests", .01), ("faces", .004 * b.L), ("works", .004)):
            v = getattr(told, k).reshape(n, -1)
            if k == "hands":
                v = v * np.repeat(told.on > .01, 3, 1)
            moves[1:] |= np.abs(np.diff(v, axis=0)).max(1) > far * step * 4
        moves[0] = np.abs(speed).max() > 1e-6 or np.abs(guess[0] - begins).max() > 3e-3
        near = int(math.ceil(NEAR / step))
        busy = np.convolve(moves, np.ones(2 * near + 1), "same") > 0 if n > 2 * near + 1 else np.full(n, moves.any())
        x = np.tile(begins, (n, 1))
        edges = np.flatnonzero(np.diff(np.concatenate([[0], busy.astype(int), [0]])))
        for i, e in zip(edges[::2], edges[1::2]):
            i = max(i - 1, 0)
            got = goes(b, told.rows(np.arange(i, e)), step, x[i], speed if i == 0 else 0 * speed, guess[i:e])
            x[i:e] = got.x
            x[e:] = np.where(told.held[e:], told.wants[e:], got.x[-1])
        return x, balance.stands(b, told, x)

    def _said_by_and_by(self, told: Told, stands: Sequence["_Stand"], times: np.ndarray) -> None:
        """What poses say of the body itself stays as they say it: from the one pose on, and at the one before by and by."""
        at = np.array([s.m.t for s in stands])
        held = np.stack([s.m.told.held[0] for s in stands])
        for r, t in enumerate(times):
            k = int(np.searchsorted(at, t + 1e-9))
            if k == 0 or k == len(at):
                told.held[r] = held[min(k, len(at) - 1)]
                continue
            u = _smooth((t - at[k - 1]) / (at[k] - at[k - 1]))
            told.held[r] = held[k - 1] & held[k]
            for j in (k - 1, k):  # at the pose itself, and at the moments next to it
                if abs(t - at[j]) < times[1] - times[0]:
                    told.held[r] |= held[j]
            told.keeps[r] = told.wants[r]
            told.pins[r] = 3.0 * np.where(held[k], u, 1.0 - u) * (held[k - 1] ^ held[k])

    def _course(self, stands: Sequence["_Stand"], spans: Sequence, times: np.ndarray, told: Told) -> list:
        """How the force of each hand comes and goes: `[(from when, until when, from then on what)]`. It isn't there with the pose: it comes on when the hand is where it works and the feet have landed, and it is over
        before the hand leaves. Where the thing gives way it is gone at once."""
        out = []
        for i in (0, 1):
            its = [(-1.0, 0.0, stands[0].m.force[i])]
            for k in range(1, len(stands)):
                (was, m), force = (stands[k - 1].m, stands[k].m), its[-1][2]
                if was.gives:
                    its.append((was.t, was.t + AT_ONCE, force * (1.0 - was.gives)))
                    force = its[-1][2]
                if np.abs(m.force[i] - force).max() < 1e-6:
                    continue
                strong, was_strong = np.linalg.norm(m.force[i]), np.linalg.norm(force)
                more = COMES_ON[0] + COMES_ON[1] * abs(strong - was_strong) / HARDEST
                stays = min(was.told.on[0, i], m.told.on[0, i]) > .9 and np.abs(was.told.hands[0, i] - m.told.hands[0, i]).max() < .03 * self.frame.body.A
                if strong >= was_strong:
                    lands = max((e for foot in spans for _, e, *_ in foot[k]), default=0.0)
                    begins = max(was.t if stays or was_strong > .02 else m.t, lands)
                    ends = max(m.t, begins + more)
                    if k + 1 < len(stands):
                        ends = max(min(ends, stands[k + 1].m.t), begins + .06)
                else:
                    ends = m.t
                    if not stays:  # until the hand leaves
                        its_time = (times >= was.t) & (times <= m.t)
                        off = its_time & ((told.on[:, i] < was.told.on[0, i] - .03) | (np.abs(told.hands[:, i] - was.told.hands[0, i]).max(1) > .04 * self.frame.body.A) & (strong < .02))
                        ends = float(times[np.argmax(off)]) if off.any() else m.t
                    begins, ends = max(was.t, ends - 1.6 * more), max(ends, was.t + .10)
                its.append((begins, ends, m.force[i]))
            out.append(its)
        return out

    def _falls(self, was: "_Stretch", m: _Moment) -> tuple:
        """What he worked against gives way: he goes on as he leans and as fast as he then goes, for it takes a moment before he does anything, and a foot catches him, where his weight then comes to. How the feet go: 
        `[(which, from when, until when, from where, where to)]`, over the ground; and until when he still presses the ground where he did, and where that is."""
        b, a = self.frame.body, self.frame.axis
        k = int(np.argmin(np.abs(was.times - m.t)))
        t, g, step = was.times[k], FALLS_AT * b.head[2], was.times[1] - was.times[0]
        x, v, z = was.b.middle[k, a], (was.b.middle[k + 1, a] - was.b.middle[k - 1, a]) / (2 * step) if k else 0.0, was.b.middle[k, 2]
        w, still = math.sqrt(g / z), [t + STARTLED, was.b.middle[k, :2] + YIELDS * (was.b.comes_down[k] - was.b.middle[k, :2]), t + STARTLED, float(np.clip(m.whole[0] / HARDEST, -1.0, 1.0)) * m.gives]
        feet = was.told.feet[k, :, a].copy()
        ball, heel = (b.sole[2], b.sole[1]) if a == 0 else (balance.WIDE * b.L, balance.WIDE * b.L)
        on = lambda t, x, v, p: (p + (x - p) * math.cosh(w * t) + v / w * math.sinh(w * t), (x - p) * w * math.sinh(w * t) + v * math.cosh(w * t))  # noqa: E731
        x, v = on(STARTLED, x, v, float(still[1][a]))
        to = x + v / w  # where he would come to rest
        side = 1 if to > feet.mean() else -1
        t, steps = t + STARTLED, []
        while len(steps) < 4 and not feet.min() - heel + .05 * b.L < to < feet.max() + ball - .05 * b.L:
            swings = int(np.argmin(side * feet)) if a == 0 else int(np.argmax(side * feet))
            stays = 1 - swings
            x, v = on(CATCHES, x, v, feet[stays] + (ball if side > 0 else -heel))
            to = x + v / w
            lands = float(np.clip(to + side * .06 * b.L - (ball - heel) / 2, x - .9 * b.L, x + .9 * b.L))
            lands = float(np.clip(lands, feet[swings] - SWINGS * b.L, feet[swings] + SWINGS * b.L))
            if side * (lands - feet[swings]) < .08 * b.L:
                break
            steps.append((swings, t - .04, t + CATCHES, feet[swings], lands))
            feet[swings], t = lands, t + CATCHES
        still[2] = t
        return steps, still, t

    def _in_drawing(self, m: _Moment, own: np.ndarray, got, k: int) -> dict:
        """What a way to stand in space is in the figure's own controls, over what is said."""
        frame, much = self.frame, min(max(m.much, 0.0), 1.0)
        out = frame.by_joints(self.s, dict(zip(balance.WAYS, own * much)))
        for i, (_, _, foot) in enumerate(frame.legs):
            out[foot, "tips"] = self._tips_up(got.feet[k, i], got.sockets[k, i]) * much * float(m.told.bears[0, i])
        return {(ANSWERS, c): float(v) for c, v in out.items()}

    def _tips_up(self, foot: np.ndarray, socket: np.ndarray) -> float:
        """How far the heel of a foot is up on whose leg it would be too short flat on the ground: it turns about the ball."""
        b = self.frame.body
        long = max(.968, .996 * float(np.linalg.norm(b.ankles - b.sockets, axis=1).min()) / b.L) * b.L  # many are drawn with their legs quite straight
        if not self.frame.profile or socket[0] <= foot[0] or np.linalg.norm(foot - socket) < 1.004 * long:
            return 0.0
        a = np.linspace(0.0, .9, 46)
        x, z = _tipped(b.sole, a)
        far = np.sqrt((foot[0] + x - socket[0]) ** 2 + (foot[1] - socket[1]) ** 2 + (foot[2] + z - socket[2]) ** 2)
        good = np.flatnonzero(far < long)
        return float(a[good[0]] if len(good) else a[np.argmin(far)])

    def ways(self, keys: Mapping[float, Mapping], ways: Mapping) -> dict:
        """The ways of the body's own through the poses `keys`, whose other controls go by `ways`."""
        self.others = ways
        self.gave = [(name, t, next((u for u in sorted(keys) if u > t and ((name, "rests") in keys[u] or (name, "pushes") in keys[u])), math.inf))
                     for t, p in keys.items() for c, v in p.items() if c[0] == ANSWERS and c[1][1] == GIVES and v for name in (c[1][0],)]
        stands, spans, through = [], [[], []], []
        since, begins, speed, still, caught, recovers, set_for = 0.0, None, np.zeros(len(_W)), None, None, math.inf, None
        moments = self._moments(keys, ways)
        for m, after in zip([*moments, None], [*moments[1:], None, None]):
            fixed, goes_on = False, 0.0
            if caught is not None:
                steps, feet, lands = caught
                if m is None or m.t > lands + .25:
                    t = lands + .15
                    stands.append(self._stand(self._moment(t, {**self._state(ways, t), **given}, {}), stands[-1]._replace(feet=_full(feet, stands[-1].m), there=feet), fixed=True))
                    self._step(stands, spans, steps)
                    caught = None
                else:
                    fixed = True
                recovers = lands + .15 + RECOVERS
            if not fixed and recovers < (math.inf if m is None else m.t - .2):
                stands.append(self._stand(self._moment(recovers, {**self._state(ways, recovers), **given}, {}), stands[-1]))
                self._step(stands, spans)
                recovers = math.inf
            if m is None:
                break
            if stands and not fixed:
                times, goes_on = self._goes_along(stands[-1].m, m, ways)
                for t in times:
                    stands.append(self._stand(self._moment(t, self._state(ways, t), {}), stands[-1], along=goes_on))
                    self._step(stands, spans, along=True)
            was = stands[-1]._replace(feet=_full(caught[1], stands[-1].m), there=caught[1]) if fixed else stands[-1] if stands else None
            if was is not None and not fixed and after is not None and after.force[:, 2].sum() > .05 > m.force[:, 2].sum() and self._stays(m, after):
                sets = self._stand(after, was)
                was, fixed, set_for = was._replace(feet=sets.feet, there=sets.there), True, after  # who is about to lift something sets his feet before he goes down to it
            if was is None:  # where an act begins he stands as he stands, but for what a pose has him do from the first
                ends = [limb[2] for limb in (*self.frame.legs, *self.frame.arms)]
                self.anew = bool(self.how.get("set")) or any(v and v != self.start.get(c, 0.0) and (c[0] == ANSWERS and c[1][1] in WORKS or c[0] in ends and c[1] == "reach") for c, v in keys.get(0, {}).items())
                fixed = not self.anew
            fixed |= m is set_for
            stands.append(self._stand(m, was, fixed, goes_on))
            self._step(stands, spans, caught[0] if caught is not None else None)
            caught = None
            if begins is None:
                begins = m.said + self.frame.still + (stands[0].own if self.anew else self._began() * ~m.told.held[0])
            if m.gives:
                went = self._through(stands, spans, ways, since, m.t, begins, speed, m.t, still)
                k = int(np.argmin(np.abs(went.times - m.t)))
                through.append(went.until(m.t))
                steps, still, lands = self._falls(went, m)
                since, begins, speed = m.t, went.x[k], (went.x[k + 1] - went.x[k - 1]) / (went.times[k + 1] - went.times[k - 1]) if k else np.zeros(len(_W))
                if steps:
                    feet = stands[-1].there.copy()
                    for i, _, _, _, to in steps:
                        feet[i] = to - m.told.feet[0, i, self.frame.axis]
                    caught, recovers = (steps, feet, lands), math.inf
                    given = {(ANSWERS, (leg, w)): 0.0 for _, _, leg in self.frame.arms for w in WORKS}
        if stands[-1].m.t > 0:
            through.append(self._through(stands, spans, ways, since, stands[-1].m.t, begins, speed, still=still))
        out = self._feet(stands, spans, ways, through)
        out |= self._body_goes(stands, through)
        out |= self._upright(out, stands, through)
        out |= self._rests(stands, through)
        return out | self._turns(keys, through, out)

    def ways_of_head(self, ways: Mapping) -> dict:
        """What chest and hips do for a head that alone does something."""
        self.others = ways
        return self._turns({}, [], {}) if self._head()[0] is not None or any(is_share(c) for c in ways) else {}

    def _rests(self, stands: Sequence["_Stand"], through: Sequence["_Stretch"]) -> dict:
        """How much he stands meanwhile as one stands who is told nothing, by hips and by chest: not while he works, nor where poses say how these are. And for how long he does not, for his feet don't stir then."""
        if through:
            times = np.concatenate([it.times for it in through])
            rows = [(m, it.told.held[k], np.linalg.norm(it.told.force[k].sum(0) + it.told.works[k]) / HARDEST + it.told.rests[k].max(), it.x[k] - it.told.wants[k] - self.frame.still) for it in through for k, m in enumerate(it.moments)]
        else:
            times, rows = np.zeros(1), [(stands[0].m, stands[0].m.told.held[0], stands[0].m.work, stands[0].own - np.eye(len(_W))[self.frame.axis] * stands[0].there.mean() / self.frame.body.L)]
        out, h = {}, np.array([w[:4] == "hips" for w in balance.WAYS])
        for c, of in ((HIPS_REST, h), (CHEST_REST, np.array([w[:5] == "chest" for w in balance.WAYS]))):
            v = np.array([1.0 - min(1.0, 4.0 * work + 5.0 * max(np.abs(own[of | h]).max() - .03, 0.0) + (held[of] & ~_UNSEEN[self.frame.axis][of]).any() + m.walks) for m, held, work, own in rows])
            if len(v) > 3:  # by and by
                near = max(int(round(.3 / float(np.median(np.diff(times))))), 1)
                v = np.array([v[max(k - near, 0):k + near + 1].min() for k in range(len(v))])
                v = np.convolve(np.pad(v, near, "edge"), np.hanning(2 * near + 3)[1:-1] / np.hanning(2 * near + 3).sum(), "valid")
            if np.abs(v - 1.0).max() > 1e-6 or self.start.get(c, 1.0) != 1.0:
                out[c] = _line(times, v)
                if c == HIPS_REST and len(v) > 1:
                    gone = self.start.get(STOOD, 0.0) + np.concatenate([[0.0], np.cumsum(np.diff(times) * (1.0 - (v[1:] + v[:-1]) / 2))])
                    out[STOOD] = _line(times, gone)
        return out

    def _stays(self, a: _Moment, b: _Moment) -> bool:
        """Whether the hands that work at the second of two poses are there at the first already."""
        works = np.abs(b.force).max(1) > 1e-6
        return bool((np.minimum(a.told.on[0], b.told.on[0])[works] > .9).all() and np.abs(a.told.hands[0] - b.told.hands[0])[works].max(initial=0.0) < .03 * self.frame.body.A)

    def _goes_along(self, was: _Moment, m: _Moment, ways: Mapping) -> tuple:
        """The seconds between two poses at which he looks where he stands: when what his hands are on has gone so far with them that he goes along. And which way."""
        both, a, far = (was.told.on[0] > .9) & (m.told.on[0] > .9), self.frame.axis, ALONG * self.frame.body.L
        gone_ = float(np.abs(m.told.hands[0, both, a] - was.told.hands[0, both, a]).max(initial=0.0))
        if gone_ < 1.5 * far or not both.any():
            return [], 0.0
        times = np.linspace(was.t, m.t, max(int((m.t - was.t) * 8), 2) + 1)
        there = np.array([self._moment(float(t), self._state(ways, float(t)), {}).told.hands[0, both, a].mean() for t in times])
        gone = np.concatenate([[0.0], np.cumsum(np.abs(np.diff(there)))])
        n = int(round(gone[-1] / far))
        return [t for k in range(n) if was.t + .2 < (t := float(np.interp(gone[-1] * (k + .5) / n, gone, times))) < m.t - .2], float(np.sign(there[-1] - there[0]))

    def _state(self, ways: Mapping, t: float) -> dict:
        """What the controls are at a second."""
        return {**self.start, **{c: float(w(np.array([t]))[0]) for c, w in ways.items()}}

    def _body_goes(self, stands: Sequence["_Stand"], through: Sequence["_Stretch"]) -> dict:
        """The ways of hips, chest and shoulders."""
        feet, times, rows = {leg[2] for leg in self.frame.legs}, [], []
        if stands[0].m.t <= 0 and not through:
            rows, times = [stands[0].row], [0.0]
        for it in through:
            for k, t in enumerate(it.times):
                m = it.moments[k]
                own = (it.x[k] - m.said - self.frame.still) * ~it.told.held[k]
                own[13:] = 0.0
                rows.append(self._in_drawing(m, own, it.b, k))
                times.append(float(t))
        out = {}
        for c in dict.fromkeys([*(c for row in rows for c in row), *filter(is_answer, self.start)]):
            if c[1][0] in feet or c[1][0] in self.frame.above:
                continue
            v = np.array([row.get(c, 0.0) for row in rows])
            if np.abs(v - self.start.get(c, 0.0)).max() > 1e-5:
                out[c] = _line(times, v)
        return out

    def _step(self, stands: Sequence["_Stand"], spans: Sequence, plan: Sequence | None = None, along: bool = False) -> None:
        """How the feet get to where they stand at the last of `stands` from the one before: a foot that stands elsewhere there, by itself or because the pose puts it there, goes there in a step while he stands on
        the other one, and both one after the other; farther than one step they go by turns. What he goes there for finds them on the ground. `plan`: how they go, where that is known; `along`: he keeps up with something. To each foot's `spans` comes
        `[(from when, until when, from which share of its way between two poses to which, how high)]`."""
        frame, b, a, m = self.frame, self.frame.body, self.frame.axis, stands[-1]
        for i in (0, 1):
            spans[i].append([])
        if len(stands) < 2 or m.m.t <= 0:
            return
        was, last = stands[-2], max([0.0, stands[-2].m.t, *(x[1] for foot in spans for them in foot for x in them)])
        if plan is not None:
            its = {i: (next(u for j, _, _, u, _ in plan if j == i), [v for j, _, _, _, v in plan if j == i][-1]) for i in (0, 1) if any(j == i for j, *_ in plan)}
            for i in {0, 1} - set(its):
                if was.m.put[i] < .99:
                    m.there[i] = was.there[i]
            for i, begins, ends, u, v in plan:
                far = its[i][1] - its[i][0]
                spans[i][-1].append((begins, ends, (u - its[i][0]) / far, (v - its[i][0]) / far, min(LIFTS[0] * abs(v - u), LIFTS[1] * b.L)))
            return
        places = [np.array([w.there[i] * (1.0 - w.m.put[i]) + w.m.told.feet[0, i, a] for i in (0, 1)]) for w in (was, m)]
        far = places[1] - places[0]
        stood = [was.m.told.bears[0, i] > .5 and m.m.told.bears[0, i] > .5 and m.m.walks < .5 for i in (0, 1)]
        them = [i for i in (0, 1) if stood[i] and abs(far[i]) > .02 * b.L]
        for i in (0, 1):  # and one that doesn't step stays, unless it is held elsewhere meanwhile
            if i not in them and was.m.put[i] < .99:
                m.there[i] = was.there[i]
        if not them:
            return
        hard, said = min(m.m.work, 1.0), any(m.m.put[i] or was.m.put[i] for i in them)
        ends = m.m.t if said else max(m.m.t - .30 * hard + .10 * (1.0 - hard), last + .1)
        if not said and (low := (was.own[_W["hips z"]] - m.own[_W["hips z"]]) * (1.0 - min(abs(m.m.whole[a]) / HARDEST * 2.0, 1.0))) > .1:  # nobody steps from a deep squat, but into a push: before he is down there
            ends = max(ends - FIRST * min(low / .3, 1.0) * (m.m.t - was.m.t), last + .1)
        way = float(np.sign(far[them].sum()))
        if len(them) == 2 and far[0] * far[1] > 0 and np.abs(far).min() > ONE_STEP * b.L:  # they go somewhere: by turns, the one that is behind first
            n = math.ceil(float(np.abs(far).mean()) / (ONE_STEP * b.L)) + 1
            first = int(np.argmin(way * places[0]))
            turns = [(first + k) % 2 for k in range(n)]
            at, plan = [0.0, 0.0], []
            for k, i in enumerate(turns):
                to = 1.0 if k >= n - 2 else min((k + 1.0) / (n - 1), 1.0)
                plan.append((i, at[i], to))
                at[i] = to
        else:  # the one that goes farther goes first
            plan = [(i, 0.0, 1.0) for i in sorted(them, key=lambda i: -abs(far[i]))]
        long = [STEP[0] + STEP[1] * abs((v - u) * far[i]) / b.L for i, u, v in plan]
        k = min(1.0, max(ends - last, SQUEEZED * len(plan) if said or m.m.gives else STEP[2] * len(plan) if along else HURRIES * sum(long)) / sum(long))
        begins = self.how.get("begins") or {}
        k = (ends - max(begins[m.m.t], last)) / sum(long) if m.m.t in begins and said else k
        ends = max(ends, last + k * (.92 * sum(long) + .08 * long[0]))  # no foot is there before it has set out: where there is no time it lands later
        for (i, u, v), takes in zip(plan[::-1], long[::-1]):
            takes *= k
            spans[i][-1].insert(0, (ends - takes, ends, u, v, min(LIFTS[0] * abs((v - u) * far[i]), LIFTS[1] * b.L)))
            ends -= .92 * takes

    def _feet(self, stands: Sequence["_Stand"], spans: Sequence, ways: Mapping, through: Sequence["_Stretch"] = ()) -> dict:
        """The ways of the feet, through their steps; and how far their heels are up `through` all of it, as far as the legs need that."""
        out, sign, times = {}, self.frame.sign, [s.m.t for s in stands]
        for i, (_, _, foot) in enumerate(self.frame.legs):
            its = [x for them in spans[i] for x in them]
            begins = self.start.get((ANSWERS, (foot, "goes x")), 0.0)
            values = [sign * s.there[i] for s in stands]
            if any(v != begins for v in values):
                out[ANSWERS, (foot, "goes x")] = _Planted(times, values, spans[i])
            if its:
                out[ANSWERS, (foot, "goes y")] = _Lifts(its)
                for c in [c for c in ways if c[0] == foot and (is_place(c[1]) or c[1] == "turn") and not isinstance(ways[c], _Planted)]:
                    if any(s.m.put[i] for s in stands):
                        out[c] = _Planted(times, [float(ways[c](np.array([t]))[0]) for t in times], spans[i], ways[c], [bool(x) for x in spans[i]])
            if through:
                when = np.concatenate([it.times for it in through])
                tips = np.concatenate([[self._tips_up(it.b.feet[k, i], it.b.sockets[k, i]) * min(max(m.much, 0.0), 1.0) * float(it.told.bears[k, i]) for k, m in enumerate(it.moments)] for it in through])
                if its or np.ptp(tips) > 1e-6 or tips[0] != self.start.get((ANSWERS, (foot, "tips")), 0.0):
                    way = _Tips(_line(when, tips), its)
                    out[ANSWERS, (foot, "tips")] = self._from_where_it_is(foot, way, "tips")
        return out

    def _turns(self, keys: Mapping[float, Mapping], through: Sequence["_Stretch"], ways: Mapping) -> dict:
        """The figure turns: the head goes first, the chest and the hips after it, and the feet step round, each at its time while the other stands. And who looks far aside turns
        his chest there too, and his hips a little (`people.LOOKS`)."""
        it, frame, c, b, out = self.it, self.frame, (TURN, "view"), self.frame.body, {}
        views, was = getattr(it, "_views", None), self.start.get((TURN, "view"), it._controls.view)
        head, looks = self._head()
        whole = _still(was) if views is not None else _still(frame.profile * math.pi / 2)
        chest = _still(0.0)
        if views is not None and any(c in p for p in keys.values()):
            begins, turns, steps, last = was, [], {leg[2]: [] for leg in frame.legs}, 0.0
            for t in sorted(keys):
                if (to := keys[t].get(c)) is None or abs(to - was) < 1e-9:
                    continue
                if t <= 0:
                    begins = was = to
                    continue
                by, was = to - was, to
                told = (self.how.get("begins") or {}).get(t)
                a = max(t - TURNS[0] - TURNS[1] * abs(by), last) if told is None else told
                turns.append((a, t, by))
                takes, last = t - a, t
                (left, right), lead = [leg[2] for leg in frame.legs], by > 0
                first, second = (left, right) if lead else (right, left)  # the foot on the side that it turns to
                if abs(by) < ROUND[0]:
                    plan = [(first, 0.0, 1.0, by, 0.0), (second, 0.0, 1.0, by, 0.0)]
                elif abs(by) < ROUND[1]:
                    plan = [(first, .10, .52, by, .05), (second, .56, 1.02, by, .06)]
                else:
                    plan = [(first, .08, .36, .55 * by, .05), (second, .36, .72, by, .07), (first, .72, 1.04, .45 * by, .05)]
                for foot, u, v, far, high in plan:
                    steps[foot].append((a + u * takes, a + v * takes, far, high))
            out[c] = whole = _Turned(begins, turns)
            sways = _Sways([(a, e, side * float(np.abs(b.ankles[:, 1]).mean())) for side, (_, _, foot) in zip((-1, 1), frame.legs) for a, e, *_ in steps[foot]])
            if sways.values.any():
                out[ANSWERS, (self.s.root, "aside")] = sways
            chest = _Less(_Turned(begins, turns, .11), whole)
            for foot, them in steps.items():
                out[ANSWERS, (foot, "view")] = _Less(_Turned(begins, [s[:3] for s in them]), whole)
                if lifts := [(a, e, 0.0, 0.0, high * b.L) for a, e, _, high in them if high]:
                    ups = _Lifts(lifts)
                    out[ANSWERS, (foot, "goes y")] = ups if (ANSWERS, (foot, "goes y")) not in ways else _Sum([ways[ANSWERS, (foot, "goes y")], ups], 1.0)
            if head is None and looks is not None:  # nobody says where the head goes meanwhile: with him, before the rest, and as far towards us as it was
                h = self.start.get(looks, it._at_rest(looks))
                aside, them = h - begins, []
                at = h if not (0 in keys and c in keys[0]) else begins + aside
                for a, t, by in turns:
                    then = min((begins + sum(x[2] for x in turns if x[1] <= t) + k * aside for k in (1, -1)), key=abs)
                    them.append((max(a - AHEAD, 0.0), max(t - AHEAD, .1), then - at))
                    at = then
                head = out[looks] = _Turned(h, them)
        sees = self._sees({**self.others, **out}, head)
        hands = self._holds_back(through, sees is None and c not in out)
        if sees is not None:
            aside = _Aside(sees, whole)
            chest = _Sum([chest, _Shared(aside, 1, .10), _Shared(aside, 2, .20)], 1.0)
            self._twists(_Shared(aside, 2, .20), views, self.s.root, ways, out, hands)
        elif c not in out and views is not None:  # nothing of the play is about that: they stay as they are, but for hands that are put somewhere now
            for j in (self.s.root, *frame.spine[-1:]):
                if was := self.start.get((ANSWERS, (j, "view")), 0.0):
                    self._twists(_still(was), views, j, ways, out, hands)
            return out
        if frame.spine:
            self._twists(chest, views, frame.spine[-1], ways, out, hands)
        return out

    def _holds_back(self, through: Sequence["_Stretch"], stays: bool) -> Way:
        """How much of a turn of chest and hips by themselves there is: none while a hand is put somewhere, for it would go with them. `stays`: of one that is there already."""
        if through:
            times, most = np.concatenate([it.times for it in through]), np.concatenate([it.told.on.max(1) for it in through])
        else:
            times, most = np.zeros(1), self._moment(0.0, dict(self.start), {}).told.on.max(1)
        free = 1.0 - most
        return _line(times, np.minimum(free / free[0], 1.0) if stays and free[0] > 1e-3 else free)

    def _twists(self, by, views, joint: str, ways: Mapping, out: dict, much: Way) -> None:
        """A part goes round by so much more than the whole, `much` of it, from where it is: of a figure of several sides it is seen from there, and of another its shoulders or its hips go to and fro."""
        if joint not in self.s.carriers:
            return
        seen = views is not None and joint in views.parts
        if seen and much.values.min() < 1.0:
            by = _Sum([by], much)
        c = ANSWERS, (joint, "view" if seen else "twist")
        way = _From(by if seen else _Sum([by], -1.0, ways.get(c)), self.start.get(c, 0.0))
        if way.values.any():
            out[c] = way

    def _head(self) -> tuple:
        """The way of how far its head is turned in the picture where a pose of the play says it, or None; and the control that says it, None for a figure without one."""
        if self.it._looks() is None:
            return None, None
        c = self.it._controls.sees, ("number", "turn")
        return self.others.get(c), c

    def _sees(self, ways: Mapping, head):
        """How far round its head is in the picture, by what poses say of it and what it looks at; None where nothing of the play has to do with that."""
        if (face := self.it._looks()) is None or not any(is_share(c) for c in (*ways, *self.it._all_said())):
            return head
        those = {c: w for c, w in ways.items() if c[0] == GAZE or c == (self.it._controls.sees, ("number", "turn"))}
        reads = {self.it._value(c).node.read("value", 0).owner: w for c, w in those.items()}
        until = max([0.0, *(float(w.times[-1]) for w in those.values())])
        times = np.linspace(0.0, until, int(math.ceil(until * EACH)) + 1)
        try:
            turned = [fold(face._itself._decide().turn.yaw)]
            return _line(times, [float(now(turned, "where it looks", later=float(t), instead={**self.reads(float(t)), **{k: float(w(np.array([t]))[0]) for k, w in reads.items()}})[0]) for t in times])
        except (DiagnosticError, NotImplementedError):  # it looks at what no line of a script knows the place of
            return head

    def _upright(self, ways: Mapping, stands: Sequence["_Stand"], through: Sequence["_Stretch"]) -> dict:
        """What takes the body's lean back again, in step with it: arms that hang or point somewhere; and the head, that looks where it looked but for what the work does to it: who pushes with all he has
        has it down between his arms, on the back's line, who hangs in a rope brings it forward, and under a load the chin comes in. Not so where a pose says what he looks at."""
        s, frame, out = self.s, self.frame, {}
        lean = [(ANSWERS, (j, "turn")) for j in (s.root, *frame.spine)]
        if not any(c in ways for c in lean):
            return out
        them = [ways.get(c) or _still(self.start.get(c, 0.0)) for c in lean]
        for top, elbow, _ in frame.arms:
            j = top if frame.own else elbow
            out[ANSWERS, (j, "turn")] = self._from_where_it_is(j, _Sum(them, -HANGS * s.side[j]))
        n, times, shares, chins = len(frame.above), [], [], []
        them_ = [(float(when), m, ((it.told.force[k] * it.told.on[k][:, None]).sum(0) + it.told.works[k]) / HARDEST) for it in through for k, (when, m) in enumerate(zip(it.times, it.moments))]
        looks = self.others.get(AT) or _still(float(now([t.node.read("value", 0)], "what it looks at")[0]) if (t := self.it._all_said().get(AT)) is not None else 0.0)
        for when, m, force in them_ or [(0.0, stands[0].m, stands[0].m.whole / HARDEST)]:
            free = 1.0 - min(max(float(looks(np.array([when]))[0]), 0.0), 1.0)  # who looks at something keeps his eyes on it
            push, load = float(np.clip(force[0], -1, 1)) * free, float(np.clip(force[2], 0, 1)) * free
            shares.append(-(UPRIGHT + (PUSHES - UPRIGHT) * push if push > 0 else UPRIGHT - (PULLS - UPRIGHT) * push) / n if n else 0.0)
            chins.append(-frame.profile * LOADED * load * min(m.much, 1.0) / n if n else 0.0)
            times.append(when)
        for j in frame.above:
            out[ANSWERS, (j, "turn")] = self._from_where_it_is(j, _Sum(them, _line(times, shares), _line(times, chins)))
        return out

    def _from_where_it_is(self, joint: str, way, what: str = "turn"):
        """A way of a joint that begins where that is, but where a pose has it elsewhere from the first."""
        return way if self.anew else _From(way, self.start.get((ANSWERS, (joint, what)), 0.0))


class _Turned:
    """How far round the figure is, or a part of it, through turns `(from when, until when, by how much)`; `ahead`: so many seconds sooner."""

    def __init__(self, begins: float, turns: Sequence[tuple], ahead: float = 0.0):
        self.begins, self.turns, self.ahead, self.first = begins, turns, ahead, None
        self.times = np.unique([0.0, *(max(t - ahead, 0.0) for a, b, _ in turns for t in (a, (2 * a + b) / 3, (a + 2 * b) / 3, b))])
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        t = np.asarray(t, float) + self.ahead
        out = np.full(np.shape(t), float(self.begins))
        for a, b, by in self.turns:
            u = np.clip((t - a) / (b - a), 0.0, 1.0)
            out = out + by * u * u * (3 - 2 * u)
        return out


class _Sways:
    """Who turns round on the spot has his hips over the one foot while the other goes: `[(from when, until when, how far to his left the one that stands is)]`."""

    def __init__(self, steps: Sequence[tuple]):
        self.steps, self.first = steps, None
        self.times = np.unique([0.0, *(max(t, 0.0) for a, e, _ in steps for t in np.linspace(a - SETTLES, e + SETTLES, 9))])
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        t = np.asarray(t, float)
        out = np.zeros(np.shape(t))
        for a, e, far in self.steps:
            smooth = [np.clip(u, 0.0, 1.0) for u in ((t - a + SETTLES) / (2 * SETTLES), (e + SETTLES - t) / (2 * SETTLES))]
            out = out + OVER * far * np.prod([u * u * (3 - 2 * u) for u in smooth], 0)
        return out


class _Aside:
    """How far the head is turned from where the figure is."""

    def __init__(self, head, whole):
        self.head, self.whole, self.first = head, whole, None
        self.times = np.union1d(head.times, whole.times)
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        return self.head(t) - self.whole(t)


class _Shared:
    """What of that a part has, the `which`th of `TWISTS`, so many seconds `late`."""

    def __init__(self, aside, which: int, late: float):
        self.aside, self.which, self.late, self.first = aside, which, late, None
        self.times = np.unique(np.concatenate([[0.0], aside.times + late]))
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        d = self.aside(np.maximum(np.asarray(t, float) - self.late, 0.0))
        far, goes = np.array([x[0] for x in TWISTS]), np.array([x[self.which] for x in TWISTS])
        return np.sign(d) * np.interp(np.abs(d), far, goes)


class _From:
    """A way that begins where the part is, and is with it by and by."""

    def __init__(self, way, begins: float):
        self.way, self.off, self.first = way, begins - float(np.asarray(way(np.zeros(1)))[0]), None
        self.times = np.union1d(way.times, [0.0, .2, .5]) if self.off else np.asarray(way.times)
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        u = np.clip(np.asarray(t, float) / .5, 0.0, 1.0)
        return self.way(t) + self.off * (1.0 - u * u * (3 - 2 * u))


class _Later:
    """A way of an act that begins so many seconds later."""

    def __init__(self, way, at: float):
        self.way, self.at = way, at
        self.times, self.values = np.asarray(way.times) + at, way.values
        self.first = None if getattr(way, "first", None) is None else tuple(t + at for t in way.first)
        self.lifts = getattr(way, "lifts", False)

    def __call__(self, t):
        return self.way(np.asarray(t, float) - self.at)


class _Beside:
    """What else of the play the act goes by that works a figure's body out, `[(another act of it or of its head, how many seconds after it that begins)]`; and what comes of that for controls that those move."""

    def __init__(self, acts: Sequence[tuple], numbers: Sequence[tuple] = (), goes: tuple | None = None):
        self.acts, self.gives, self.numbers, self.goes = acts, {}, numbers, goes

    def reads(self, t: float) -> dict:
        """What is read of the things its hands are on, `t` seconds after the act begins: of values that acts beside it move, and of what else of the play goes on then."""
        out = {x._rig.value.node.read("value", 0).owner: float(next(iter(w.values()))(np.array([t - at]))[0]) for x, at in self.numbers if (w := {**x._stay, **x._ways})}
        if self.goes is not None:
            times, those, values = self.goes
            out |= {k: float(np.interp(t, times, v)) for k, v in zip(those, values.T)}
        return out

    def of(self, rig) -> list[tuple]:
        return [(x, at) for x, at in self.acts if x._rig._itself is rig]

    def times(self, compiler) -> None:
        for x, _ in (*self.acts, *self.numbers):
            if x._cued:
                x._time_words(compiler)


class _Behind:
    """What the body of a figure does behind its head, of an act that the head has by itself."""

    def __init__(self, rig):
        self.rig = rig

    def ways(self, its: Mapping) -> dict:
        rig = self.rig
        return _Asked(rig, rig._in_space, rig._pose_of(rig._all_answers()), {}).ways_of_head(_as_its_heads(rig, its))

    def times(self, compiler) -> None:
        pass


def _as_its_heads(rig, its: Mapping) -> dict:
    """The ways of a face's own controls that have to do with where it looks, as the figure's that has it."""
    return {(rig._controls.sees, c[1]) if c[0] != GAZE else c: w for c, w in its.items() if c[0] == GAZE or c[1] == ("number", "turn")}


class _Led:
    """Of an act whose figure's body another act of the play works out: what that has for its controls, `at` seconds before."""

    def __init__(self, beside: _Beside, at: float):
        self.beside, self.at = beside, at

    def times(self, compiler) -> None:
        pass


class _Less:
    """How far one way is ahead of another."""

    def __init__(self, a, b):
        self.a, self.b, self.first = a, b, None
        self.times = np.union1d(a.times, b.times)
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        return self.a(t) - self.b(t)


class Answers:
    """The part of a figure whose body answers its limbs."""

    answers: float = 0.0
    _idles: tuple | None = None  # the seconds that it stands by itself, how much of that there is, and where in its minute the film finds it

    @property
    def _in_space(self) -> _Frame | None:
        """The figure as a body, by all that it has been drawn from so far."""
        it = self._itself
        known = (views := getattr(it, "_views", None)) and tuple(views.across.values()), it._sole
        if it.__dict__.get("_as_body", (0, None))[0] != known:
            it.__dict__["_as_body"] = known, _frame(it)
        return it.__dict__["_as_body"][1]

    def _answers_now(self) -> bool:
        """Whether anything of it may be to be worked out at all."""
        it = self._itself
        return bool(it.answers) or MUCH in it._said

    @property
    def _ACTS(self) -> dict:
        return {**super()._ACTS, ANSWERS: None}

    # -- in the pose ------------------------------------------------------------------------
    def _all_answers(self) -> dict:
        """The controls that the body goes by, which something has been said of: where each act of it begins."""
        joints = self.skeleton.rest
        return dict.fromkeys(c for c in self._itself._said if c[0] in joints or c[0] == ANSWERS or is_rest(c[1]))

    def _starts(self, poses: Sequence[Pose]) -> Pose:
        start = super()._starts(poses)
        if self._answers_now() or any(MUCH in p for p in poses):
            start._says.update(self._pose_of([c for c in self._all_answers() if c not in start._says])._says)
        return start

    def get_pose(self) -> Pose:
        """The pose at this line, as it is said: what the body does for it by itself is no part of it, and is worked out anew wherever it is taken."""
        pose = super().get_pose()
        if words := [c for c in self._all_answers() if is_said(c)]:
            pose._says.update(self._pose_of(words)._says)
        return pose

    def _placed_whole(self, pose: Pose) -> Mapping:
        out = dict(super()._placed_whole(pose))
        if not (self._answers_now() or MUCH in pose) or not any(map(_asks, out)) or any(isinstance(v, X.Expr) for v in out.values()) or (frame := self._in_space) is None:
            return out
        start = self._pose_of(self._all_answers())
        keys = self._with_works({0.0: Pose(out, pose.of, pose.figure)}, start)
        ways = {c: Way(np.zeros(1), np.array([v]), np.zeros(1)) for c, v in keys[0.0].items()}
        return {**keys[0.0], **{c: float(w.values[-1]) for c, w in _Asked(self, frame, start, {"set": True}).ways(keys, ways).items()}}

    def _with_works(self, keys: Mapping[float, Pose], start: Mapping) -> dict:
        """How hard a hand works is said with where it is: at a pose that puts it elsewhere and doesn't say it, it does no work."""
        known = {c for says in (start, *keys.values()) for c in says if c[0] == ANSWERS and c[1][1] in WORKS and c[1] != "much"}
        out = {}
        for t, p in keys.items():
            more = {c: 0.0 for c in known if c not in p and (c[1][0], "reach") in p and (ANSWERS, (c[1][0], GIVES)) not in p}
            out[t] = Pose({**p._says, **more}, p.of, p.figure) if more else p
        return out

    # -- in an act --------------------------------------------------------------------------
    def _ways_through(self, keys: Mapping[float, Pose], start: Pose, *, answers: float | None = None, beside=None, **how) -> dict:
        out, answers = super()._ways_through, None if answers is None else amount(answers)
        if isinstance(beside, _Led):
            out = out(keys, start, **how)
            return {**out, **{c: _Later(w, -beside.at) for c, w in beside.beside.gives.items() if c in out}}
        acts = beside.of(self._itself) if beside is not None else []
        if not (self._answers_now() or answers or any(MUCH in p for p in (*keys.values(), *(p for x, _ in acts for p in x._poses.values())))) or (frame := self._in_space) is None:
            return out(keys, start, **how)
        keys = self._with_works(keys, start)
        works = {(t, c[1][0]) for t, p in keys.items() for c, v in p.items() if c[0] == ANSWERS and c[1][1] in WORKS and v}
        out = out(keys, start, **how, **({"loaded": works} if works else {}))
        ways, every, begins = dict(out), dict(keys), dict(how.get("begins") or {})
        for x, at in beside.acts if beside is not None else ():
            its = {c: _Later(w, at) for c, w in {**x._stay, **x._ways}.items() if not is_answer(c)}
            if x._rig._itself is not self._itself:
                its = _as_its_heads(self, its)
            else:
                for t, p in x._poses.items():
                    t = round(max(t + at, 0.0), 6)
                    every[t] = every[t] | p if t in every else p
                begins |= {t + at: b + at for t, b in x._begins.items() if isinstance(t, (int, float))}
            ways = {**its, **ways}
        if not any(map(_asks, ways)):
            return {**out, **_Asked(self, frame, start, how, answers, beside).ways_of_head(ways)}
        got = _Asked(self, frame, start, {**how, "begins": begins}, answers, beside).ways(every, ways)
        if beside is not None:
            beside.gives = {c: w for c, w in got.items() if c[0] != ANSWERS and c not in out}
        return {**out, **{c: w for c, w in got.items() if c[0] == ANSWERS or c in out or not (beside is not None and c in ways)}}

    def _over_by(self, ways: Mapping, last: float) -> float:
        """An act isn't over while a foot is still on its way that catches him: when that is, or 0. `last`: its last pose."""
        ends = max((w.over for c, w in ways.items() if c[0] == ANSWERS and isinstance(w, _Lifts)), default=0.0)
        return ends if ends > last + .2 else super()._over_by(ways, last)

    def _acts_with(self, act, state):
        """Of the acts that a play has of a figure the first that begins works out what the body does for all of them, and for what its head does."""
        from .acting import Act, _Number

        if not (self._answers_now() or act._how.get(ANSWERS) or any(MUCH in p for p in act._poses.values())) and not any(
                MUCH in p for x, *_ in state.acts_with(act) if isinstance(x, Act) for p in x._poses.values()):
            return None
        it, face, them = self._itself, self._looks(), []
        for x, over, at, _ in state.acts_with(act):
            if not over and isinstance(x, Act) and (whose := getattr(x._rig, "_itself", None)) is not None and (whose is it or face is not None and whose is face._itself):
                them.append((x, at))
        numbers = [(x, at) for x, over, at, _ in state.acts_with(act) if not over and isinstance(x, Act) and isinstance(x._rig, _Number)]
        goes = self._goes_beside(act, state, numbers)
        if not them and goes is None and not (numbers and self._where_its_ends_are(act)):
            return None
        for x, at in them:
            if isinstance(led := x._how.get("beside"), _Beside) and any(y is act for y, _ in led.acts):
                return _Led(led, -at)
        return _Beside(them, numbers, goes)

    def _with_its_head(self, act, state):
        """Its head has an act by itself: what its chest and its hips do for that goes with it (`_Behind`), or None where an act of the figure is in the play, which sees to that, and where nothing does."""
        if not self._answers_now() or self._in_space is None:
            return None
        them = [x for x, over, *_ in state.acts_with(act) if not over and isinstance(x, type(act))]
        return None if any(getattr(x._rig, "_itself", None) is self._itself for x in them) else _Behind(self._itself)

    def _where_its_ends_are(self, act) -> list:
        """What moves of the places that its hands and feet are put at in an act, or are at as that begins."""
        said = (*(c for p in act._poses.values() for c in p), *self._itself._said)
        return list(dict.fromkeys(v for c in said if isinstance(c[1], tuple) and c[1][0] == "on" and isinstance(c[1][1], Follow) for v in c[1][1].point if isinstance(v, X.Expr)))

    def _goes_beside(self, act, state, numbers: Sequence[tuple]) -> tuple | None:
        """How the things that its hands are on go meanwhile by what else the play does with them, `(the seconds, what is read of them, its values)`; None where nothing does."""
        if not (points := self._where_its_ends_are(act)):
            return None
        reads = [e for e in leaves_of(points) if e.op == X.Op.Read]
        begins, nodes, by = state.times(act)[0], goes_with(points), _Beside((), numbers)
        times, values, goes = np.arange(0.0, act._whole + RESTS, 1 / EACH), [], False
        for t in times.tolist():
            with state.meanwhile(begins + t, nodes) as moves:
                values.append(now(reads, "what a hand is on", later=t, instead=by.reads(t)))
                goes = goes or "moved" in moves
        return (times, [e.owner for e in reads], np.array(values)) if goes and reads else None

    # -- in a frame -------------------------------------------------------------------------
    def _with_answers(self, posed: dict) -> dict:
        """What poses say of the joints, with what the body does for them, and how it stands by itself."""
        out = dict(posed)
        more = [(c[1], t.node.read("value", 0)) for c, t in self._said.items() if is_answer(c) and c[1][1] in _OF_JOINT]
        self.__dict__["_waits"] = waits = self._waiting()
        for c, v in (*more, *(waits[0].items() if waits else ())):
            out[c] = out[c] + v if c in out else v
        return out

    def _waiting(self) -> tuple | None:
        """How it stands by itself, by its joints, and where its feet are for that, the left one first (`waiting`)."""
        it = self._itself
        if not it._answers_now() or (frame := it._in_space) is None:
            return None
        if it._idles is None:
            it._idles = tuple(it._own(by_itself(v, 0.0)) for v in (X.time(), 1.0, 0.0))
        read = lambda c, rest: it._said[c].node.read("value", 0) if c in it._said else rest  # noqa: E731
        clock, there, first = (t.node.read("value", 0) for t in it._idles)
        much = there * (X.clip(read(MUCH, 0.0), 0.0, 1.0) if MUCH in it._said else min(it.answers, 1.0))
        s, b, P, sign = it.skeleton, frame.body, frame.profile, frame.sign
        how = {c[1][1]: v.node.read("value", 0) for c, v in it._said.items() if c[0] == ANSWERS and c[1][0] == STANDS}
        ways, head, feet = stands(clock + first - read(STOOD, 0.0), crc32(repr(sorted(s.rest.items())).encode()) % 9973, how, float(np.abs(b.ankles[:, 1]).mean()) / b.L)
        walks = 1.0 - it._steps["held"].node.read("value", 0) if "held" in it._steps else 1.0
        rests = {"hips": walks * much * read(HIPS_REST, 1.0), "chest": walks * much * read(CHEST_REST, 1.0)}
        W = {w: v * rests[w.split()[0]] for w, v in ways.items()}
        out = frame.by_joints(s, W)
        lean = W["hips nod"] + W["chest nod"] if P else W["hips tilt"] + W["chest tilt"]
        for top, elbow, _ in frame.arms:
            j = top if frame.own else elbow
            out[j, "turn"] = HANGS * sign * lean * s.side[j]
        for j in frame.above:
            out[j, "turn"] = sign * (UPRIGHT * lean - rests["chest"] * head[0 if P else 1]) / len(frame.above)
        if P:  # the hip on the free side hangs, and its knee is loose
            for i, (hip, _, _) in enumerate(frame.legs):
                if hip != s.root:
                    out[hip, "y"] = -W["hips tilt"] * (b.sockets[i, 1] - b.hips[1])
        sides = None
        if it._views is not None:
            sides = b.L * W["hips l"], W["hips tilt"], W["chest tilt"], rests["chest"] * head[1], [aside * b.L * much * (t.node.read("value", 0) if (t := it._steps.get(f"{leg[2]} idle")) is not None else 1.0) for leg, (_, aside, _) in zip(frame.legs, feet)]
        return out, [((P * f if P else sign * aside) * b.L * much, up * b.L * much) for f, aside, up in feet], sides

    def _to_its_left(self, shows: Callable) -> dict | None:
        """Of a figure drawn from several sides, how far aside in the picture each of its joints is of where it is posed, by how far to its left it stands and steps, how far up for that, and how it is turned there.
        `shows`: how much is seen of what goes to its left with a joint."""
        said, waits = self._said.get((ANSWERS, (self.skeleton.root, "aside"))), self.__dict__.get("_waits")
        if waits is None or waits[2] is None:
            return None
        s, frame, (l, low, chest, head, feet), out = self.skeleton, self._in_space, waits[2], {}
        across = self._views.across
        if said is not None:
            l = l + said.node.read("value", 0)
        stays: dict = {}
        high, over = low + chest, {j: k + 1 for k, j in enumerate(frame.above)}
        top = high * (1.0 - UPRIGHT) + head  # how the head is in the end
        leans = {s.root: low, **{j: low + chest * (k + 1) / len(frame.spine) for k, j in enumerate(frame.spine)}, **{j: high + (top - high) * k / len(over) for j, k in over.items()}}
        hands = {hand: (elbow, self._said.get((hand, "reach"))) for _, elbow, hand in frame.arms}
        for j in s.order:
            p = s.parent[j]
            if p is None:
                out[j] = l, 0.0, low
                continue
            (a, up, _), lean = out[p], leans.get(p)
            if lean is not None:  # it is on the back, that leans
                (x0, y0), (x1, y1) = s.rest[p], s.rest[j]
                a, up = a + (y1 - y0) * X.sin(lean), up - (across[j] - across[p]) * X.sin(lean)
            out[j] = a, up, leans.get(j, 0.0)
        for (hip, knee, foot), aside in zip(frame.legs, feet):  # the legs stand on the ground, and a hip that hangs does so in the plane already (`_waiting`)
            stays[foot] = aside * shows(foot)
            stays |= {j: stays[foot] for j in s.order if s.parent[j] == foot} | {knee: (out[hip][0] * shows(s.root) + stays[foot]) / 2}
            if hip != s.root:
                out[hip] = out[hip][0], 0.0, 0.0
        for hand, (elbow, puts) in hands.items():
            if puts is not None:  # one that is put somewhere is there
                free = 1.0 - puts.node.read("value", 0)
                for j, much in ((elbow, .5 + .5 * free), (hand, free), *((j, free) for j in s.order if s.parent[j] == hand)):
                    out[j] = out[j][0] * much, out[j][1] * much, 0.0
        seen = shows(s.root)
        return {j: (stays[j], 0.0, 0.0) if j in stays else (a * seen, up, -leans * seen) for j, (a, up, leans) in out.items()}

    def _hand_over(self) -> None:
        super()._hand_over()
        it = self._itself
        if it._idles is not None and it.__dict__.get("_found") != id(it.node):  # nobody else's minute begins there: by where it stands
            it.__dict__["_found"] = id(it.node)
            at = now([it.node.read_world(12), it.node.read_world(13)], "where it stands").tolist()
            write(it._idles[2].node, "value", (crc32("{:.2f} {:.2f}".format(*at).encode()) % 6007 / 100, 0.0))

    def _foot_goes(self, foot: str) -> tuple | None:
        """How far a foot has gone by itself; and how far its ankle is from where it would stand there flat, along the picture and up, and how far it is turned. None where it never does any of that."""
        got = [self._said.get((ANSWERS, (foot, w))) for w in _FEET]
        aside, up = 0.0, 0.0
        if waits := self.__dict__.get("_waits"):
            aside, up = next((w for leg, w in zip(self._in_space.legs, waits[1]) if leg[2] == foot), (0.0, 0.0))
        elif not any(t is not None for t in got):
            return None
        x, y, tips = (0.0 if t is None else t.node.read("value", 0) for t in got)
        # A walk begins and goes on where he has come to; the foot itself goes there with the first step that it takes, and how it stands by itself comes with its last (`Walk`).
        read = lambda k: t.node.read("value", 0) if (t := self._steps.get(f"{foot} {k}")) is not None else 1.0  # noqa: E731
        here = self._has_gone(lambda t: t.node.read("value", 0))
        x, aside, up = here + read("own") * (x - here), read("idle") * aside, read("idle") * up
        if got[2] is None or self._in_space is None:
            return x + aside, 0.0, y + up, 0.0
        P = self.skeleton.profile
        dx, dz = _tipped(self._in_space.body.sole, tips, X)
        return x + aside, P * dx, y + up + dz, -P * tips


    def _has_gone(self, read: Callable):
        """How far over the ground it has come by itself from where it stands else: the middle between its feet."""
        legs = self._in_space.legs if self._answers_now() and self._in_space is not None else ()
        return sum(read(t) for leg in legs if (t := self._itself._said.get((ANSWERS, (leg[2], "goes x")))) is not None) / 2


def _tipped(sole: tuple, a, m=np) -> tuple:
    """How far forward and up an ankle is whose heel is up by an angle, the foot turned about its ball."""
    ankle, _, ball = sole
    c, s = m.cos(a), m.sin(a)
    return ball - ball * c + ankle * s, ankle * c + ball * s - ankle


def _full(there: np.ndarray, m: _Moment) -> np.ndarray:
    """How far feet would be with all of their answer that are so far."""
    return there / min(max(m.much, .05), 1.0)


_W = {w: i for i, w in enumerate(balance.WAYS)}
#: Of a figure seen from the side, and of one that faces us, what is said of it all the time because its drawing doesn't show it.
_UNSEEN = [np.array([w in n for w in balance.WAYS]) for n in (("hips l", "hips tilt", "chest tilt"), ("hips f", "hips nod", "chest nod"))]
#: From where it looks for the way to have hold of something heavy: low, and his hips behind it.
_SQUATS = np.array([{"hips z": -.35, "hips f": -.12, "hips nod": .35}.get(w, 0.0) for w in balance.WAYS])


def _asks(c) -> bool:
    """Whether what goes on with a control may be something for the body to answer."""
    return c[0] not in ("gaze", "breath", "holds") and not (c[0] == ANSWERS and c[1][0] == STANDS) and not (isinstance(c[1], tuple) and c[1][0] in ("drawing", "along", "number", "curl", "round"))


def _smooth(u: float) -> float:
    u = min(max(u, 0.0), 1.0)
    return u * u * (3 - 2 * u)


def _still(v: float) -> Way:
    return Way(np.zeros(1), np.array([float(v)]), np.zeros(1))


def _strong(ramps: Sequence[tuple], t: np.ndarray) -> np.ndarray:
    """A force at some seconds, that comes to others through `ramps`, `(from when, until when, from then on what)`."""
    out, was = np.tile(ramps[0][2], (len(t), 1)), ramps[0][2]
    for a, b, to in ramps[1:]:
        u = np.clip((t - a) / max(b - a, 1e-6), 0.0, 1.0)
        out, was = out + (u * u * (3 - 2 * u))[:, None] * (to - was), to
    return out


def _line(times: Sequence[float], values: Sequence[float]) -> Way:
    """The way through some values at their times."""
    x, y = np.array(times, float), np.array(values, float)
    return Way(x, y, _slopes(x, y))


class _Sum:
    """A way that goes as others together do, so `much` of them, a number or a way, and `more` besides."""

    def __init__(self, them: Sequence, much, more=None):
        self.them, self.much, self.more, self.first = them, much, more, None
        self.times = np.unique(np.concatenate([w.times for w in (*them, *(w for w in (much, more) if hasattr(w, "times")))]))
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        out = (self.much(t) if isinstance(self.much, Way) else self.much) * sum(w(t) for w in self.them)
        return out if self.more is None else out + self.more(t)


class _Planted:
    """The way of a foot over the ground, or of one of the numbers that say where that is: at some `times` it has some `values`, and between two it goes in steps, `spans` of each time `(from when,
    until when, from which share of the way to which, how high)`. `own`: the way it has where it doesn't step, `mine` says of each time whether it does."""

    def __init__(self, times: Sequence[float], values: Sequence[float], spans: Sequence[Sequence[tuple]], own=None, mine: Sequence[bool] | None = None):
        self.at, self.to, self.spans, self.own, self.mine, self.first = np.array(times, float), np.array(values, float), spans, own, mine, None
        self.times = np.unique(np.concatenate([[0.0], self.at, [t for them in spans for x in them for t in (x[0], (x[0] + x[1]) / 2, x[1])], [] if own is None else own.times]))
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        t = np.asarray(t, float)
        out = np.full(np.shape(t), self.to[0]) if self.own is None else np.asarray(self.own(t), float) + 0.0
        for k in range(1, len(self.at)):
            if self.own is not None and not self.mine[k]:
                continue
            until = max(self.at[k + 1], *(x[1] for x in self.spans[k] or [(0.0, 0.0)])) if k + 1 < len(self.at) else np.inf  # a step may land after its pose
            begins, share = max(self.at[k - 1], 0.0, *(x[1] for them in self.spans[1:k] for x in them)), np.zeros(np.shape(t)) if self.spans[k] else np.ones(np.shape(t))
            for a, b, u, v, _ in self.spans[k]:
                w = np.clip(((t - a) / (b - a) - .06) / .86, 0.0, 1.0)
                share = np.maximum(share, np.where(t >= a, u + (v - u) * w * w * (3 - 2 * w), 0.0))
            begins = min([begins, *(x[0] for x in self.spans[k])])
            out = np.where((t >= begins) & (t < until), self.to[k - 1] + (self.to[k] - self.to[k - 1]) * share, out)
        return out


class _Lifts:
    """How high a foot is over the ground through `steps`, `(from when, until when, ..., how high)`: up quickly and down softly."""

    lifts = True

    def __init__(self, steps: Sequence[tuple]):
        self.steps, self.first, self.over = sorted(steps), None, max(b for _, b, *_ in steps)
        self.times = np.unique([0.0, *(t for a, b, *_ in self.steps for t in (a, (a + b) / 2, b))])
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        t = np.asarray(t, float)
        return sum((x[-1] * np.sin(np.pi * np.clip((t - x[0]) / (x[1] - x[0]), 0.0, 1.0) ** .8) ** 1.5 for x in self.steps), np.zeros(np.shape(t)))


class _Tips:
    """How far a heel is up: as the poses have it, and on the way of a step, which pushes off from the ball."""

    def __init__(self, way: Way, steps: Sequence[tuple]):
        self.way, self.steps, self.first = way, steps, None
        self.times = np.unique(np.concatenate([way.times, *[np.linspace(a - .08, b, 6) for a, b, *_ in steps]]).clip(0.0))
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        t = np.asarray(t, float)
        out = self.way(t)
        for a, b, *_ in self.steps:
            begins = max(a - .10, min(a, 0.0))  # nor does it before the act begins
            u = np.clip((t - begins) / (b - begins), 0.0, 1.0)
            up = .55 * np.sin(np.pi * np.minimum(1.35 * u, 1.0)) ** 2 * (1 - u)
            out = np.where((u > 0) & (u < 1), out * (1 - np.sin(np.pi * u)) + up, out)
        return out


__all__ = ["Answers"]
