"""The body of a drawn figure answers its hands, feet and eyes: `P.Rig(..., answers=1)`.

A pose says what the ends of a figure do and what for: `{"right hand": {"at": crate, "pushes": .8}}`. What hips, back, shoulders and feet do for that is worked out here at each pose of
an act, by a body in space that has to be in balance (`balance`), and comes to the figure as **values of its own, added to what the pose says**, as a walk's are. So a pose is what
the author said: he names it, saves it and mixes it, and what he says of a part stays as he said it. In a frame nothing is solved: it reads those values.

**Each part at its time.** What works goes from the ground up: a foot is set, the hips go, then the chest, the shoulders and the hand. What only reaches, points or looks begins with eyes
and hand, and the body comes after. The harder it works the more it is the first (`FIRST`).

The controls are all of one name, `ANSWERS`. An author says "much" of it and how hard a hand works, `(hand, one of WORKS)`; the rest are what comes of it, `(joint, "x" | "y" | "turn" | "twist")`
and of a foot how far it has gone and how far its heel is up, `(foot, "goes x" | "goes y" | "tips")`."""

from __future__ import annotations

import math
from typing import Callable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X

from . import balance
from .balance import HARDEST, Body, Told, solve
from .forces import ANSWERS, MUCH, WORKS, is_answer, is_said
from .paces import Legs
from .pose import TURN, Pose, Way, _slopes, act
from .reads import now
from .skeleton import HIPS, SHOULDERS, SIDES, Moves, Skeleton
from .walk import sole_of

#: How much later than the pose's moment each part is there, in seconds: of what is light, and of what is as hard as can be. Feet are set before the hips have come.
FIRST = {"hips": (.05, -.17), "chest": (.03, -.09), "shoulder": (.0, -.04)}
#: How long hips, chest and shoulders take to there, in seconds.
TAKES = {"hips": .62, "chest": .56, "shoulder": .46}
#: What of the body's lean the head doesn't take along when it does nothing but look ahead, what of it when he pushes with all he has, and when he pulls so; and how far his chin comes in under a load, in radians.
UPRIGHT, PUSHES, PULLS, LOADED = .74, .22, 1.05, .20
#: What of a lean arms that hang or are held up in the air don't take along.
HANGS = .90
#: How long one step takes, in seconds, how much longer for each leg that it goes, and the least where there is no time; how high the foot comes, by how far it goes and at most, in legs.
STEP, LIFTS = (.30, .16, .20), (.20, .11)
#: How much easier it has to be elsewhere for the feet to go there.
STAYS = .030
#: How dear it is to stay with the feet apart where nothing asks for it, from how far on, in legs.
ASTRIDE = .30, 1.1

#: How long a turn takes that isn't told, in seconds, and how much longer for each radian; from how far on he steps round, and from where in three steps.
TURNS, ROUND = (.40, .28), (.45, 1.9)

_OF_JOINT = ("x", "y", "turn", "twist")
_FEET = ("goes x", "goes y", "tips")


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
    """What is said of a figure at a pose, as its body is told it."""

    t: float
    told: Told
    much: float
    work: float  #: how hard it works, 0 to 1 and more
    walks: float  #: by how much a walk has its legs


class _Stand(NamedTuple):
    """How the body stands at a moment: what it does by itself, by `balance.WAYS`, and that by the figure's controls."""

    m: _Moment
    own: np.ndarray
    row: dict


class _Asked:
    """What the body of a figure `rig` does through the poses of an act: `start`, where it stands before, `how` the act goes and how much of it there is, `answers`, where an act says it."""

    def __init__(self, rig, frame: _Frame, start: Mapping, how: Mapping, answers: float | None = None):
        self.it, self.s, self.frame, self.start, self.how, self.answers = rig._itself, rig.skeleton, frame, start, how, answers

    def _moments(self, keys: Mapping[float, Mapping], ways: Mapping) -> list[_Moment]:
        """What is said at each pose: of what a pose doesn't name what was before."""
        it, state, out = self.it, {**{c: self.it._at_rest(c) for c in ways}, **self.start}, []
        for c in ways:
            if c[0] in self.s.rest or c[0] == ANSWERS:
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
        return out

    def _moment(self, t: float, state: Mapping, named: Mapping) -> _Moment:
        """What the body is told at the second `t`, where the controls are as `state` has them."""
        it, s, b = self.it, self.s, self.frame.body
        posed = {c: v for c, v in state.items() if c[0] in s.rest and (c[1] in _OF_JOINT or c[1] in ("swing", "stretch"))}
        instead = {it._said[c].node.read("value", 0).owner: v for c, v in state.items() if c in it._said}
        number = lambda values: now(values, "what a body answers", later=t, instead=instead)  # noqa: E731
        steps = dict(zip(it._steps, number([v.node.read("value", 0) for v in it._steps.values()]).tolist())) if it._steps else {}
        gone = steps.get("x", 0.0), steps.get("y", 0.0)
        placed = s.placed(Moves.said(posed), m=np)
        told, much = Told.of(b, 1), state.get(MUCH, it.answers) if self.answers is None or MUCH in named else float(self.answers)
        self._tell_body(told, posed, placed, named)
        work = self._tell_arms(told, state, posed, placed, number, gone)
        self._tell_legs(told, posed, steps, number, gone)
        told.force *= max(much, 1.0)
        told.dear[:] = 1.0 / max(much, 1.0) ** 2
        return _Moment(t, told, much, min(work, 1.5), steps.get("held", 0.0))

    def _tell_body(self, told: Told, posed: Mapping, placed: Mapping, named: Mapping) -> None:
        """What is said of the body itself: how far it is out of the place and the turn that it was drawn in. That stays."""
        s, frame = self.s, self.frame
        L, P = frame.body.L, frame.profile
        whole = all((j, "turn") in named and (j, "x") in named for j in s.rest)  # as `figure.rest` says it: that says nothing of any one part

        def say(way: str, v: float, *controls) -> None:
            told.wants[0, _W[way]] = v
            told.held[0, _W[way]] = abs(v) > 1e-9 or not whole and any(c in named for c in controls)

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

    def _tell_arms(self, told: Told, state: Mapping, posed: Mapping, placed: Mapping, number: Callable, gone: tuple) -> float:
        """Where the hands are put and how hard they work there, and how the others are held. How hard the whole body has to work for it."""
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
        return float(np.linalg.norm(told.force[0].sum(0))) / HARDEST

    def _tell_legs(self, told: Told, posed: Mapping, steps: Mapping, number: Callable, gone: tuple) -> None:
        s, frame, b = self.s, self.frame, self.frame.body
        for i, (hip, knee, foot) in enumerate(frame.legs):
            to, on = self._goes_to(foot, number, gone)
            x, y = s.rest[foot][0] + steps.get(f"{SIDES[i]} foot x", 0.0) - gone[0], s.rest[foot][1] + steps.get(f"{SIDES[i]} foot y", 0.0) - gone[1]
            if own := {c: v for c, v in posed.items() if c[0] in (hip, knee, foot) and c[0] != s.root}:  # as its leg's own angles have it
                at = s.placed(Moves.said(own), m=np)[foot]
                x, y = x + at.x - s.rest[foot][0], y + at.y - s.rest[foot][1]
            if to is not None:
                x, y = x + on * (to[0] - x), y + on * (to[1] - y)
            at = frame.inwards(x, y)
            told.feet[0, i, frame.axis], told.feet[0, i, 2] = at[frame.axis], at[2]
            told.bears[0, i] = 1.0 - _smooth((at[2] - b.sole[0]) / (.10 * b.L))
            told.steps[0, i] = float((to is None or on < 1e-6) and told.bears[0, i] > .99)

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
        if own:
            # Away from the body, or towards it: level, but for what is over his head or at his feet, which goes up and down.
            d = at - shoulder
            d[1 - frame.axis] = 0.0
            level = math.copysign(1.0, d[frame.axis] or 1.0)
            steep = _smooth((math.atan2(abs(d[2]), abs(d[frame.axis])) - .75) / .45)
            way = np.zeros(3)
            way[frame.axis], way[2] = (1.0 - steep) * level, steep * math.copysign(1.0, d[2])
            out = out + own * way / np.linalg.norm(way)
        return HARDEST * out

    # -- what comes of it -------------------------------------------------------------------
    def _stands(self, moments: Sequence[_Moment]) -> list["_Stand"]:
        """The answers at each moment, by their controls. The feet stay where they are as long as one stands well there; else they go home, or to where it is better."""
        frame, b, out, a = self.frame, self.frame.body, [], self.frame.axis
        feet = np.array([frame.sign * self.start.get((ANSWERS, (leg[2], "goes x")), 0.0) for leg in frame.legs])
        own, still = np.zeros(len(_W)), self.frame.still
        for m in moments:
            told = m.told.rows([0] * 5)  # where they stand, at home, with both free to go elsewhere, and with one
            may = told.steps[0] * (m.walks < .5)
            free = may > 0
            goes = np.array([[0, 0], [0, 0], [1, 1], [1, 0], [0, 1]]) * may
            told.steps[:] = goes
            stands = feet * free * (np.array([1, 0, 1, 1, 1])[:, None])
            told.feet[..., a] += stands
            force = (told.force[0] * told.on[0][:, None]).sum(0)
            hard = min(abs(force[a]) / HARDEST, 1.2)
            if hard:  # from where it looks for a better place: one foot behind the hips where he pushes, before them where he pulls
                told.wants[2:, 13 + a + 2 * (force[a] > 0)] = -.35 * np.sign(force[a]) * hard
                told.wants[3:, [13 + a, 15 + a]] *= goes[3:] > 0
            looks = [None, np.broadcast_to(m.told.wants + own * ~m.told.held, (5, len(_W)))]
            if force[2] > 0:
                looks.append(np.broadcast_to(m.told.wants + _SQUATS * ~m.told.held, (5, len(_W))))
            tries = [solve(b, told, x) for x in looks]  # there may be more than one good way, and one looks from where one stands
            apart = np.abs(told.feet[:, 0, 0] - told.feet[:, 1, 0]) / b.L
            astride = ASTRIDE[1] * np.maximum(apart - ASTRIDE[0], 0.0) ** 2 * (goes.max(1) == 0) * (1.0 - min(hard, 1.0))
            gone = (stands[1] != stands[0]).sum()
            price = np.array([0.0, 9.0 if not gone else .5 * STAYS * gone, *(STAYS * goes[2:].sum(1) + 9.0 * (goes[2:].max(1) == 0))])
            got = min(tries, key=lambda g: float((g.cost + astride + price).min()))
            k = int(np.argmin(got.cost + astride + price))
            if k:
                feet = np.where(free, stands[k] + b.L * got.x[k, [13 + a, 15 + a]] * goes[k], feet)
            own = (got.x[k] - m.told.wants[0] - still) * ~m.told.held[0]
            own[13:] = 0.0
            out.append(_Stand(m, own, self._in_drawing(m, own, got, k, feet * free)))
        return out

    def _between(self, stands: Sequence["_Stand"], ways: Mapping, steps: Mapping) -> list[list[tuple]]:
        """Between two poses the body goes evenly from the one to the other, and that alone doesn't keep it on its feet, nor by what its hands have hold of, which go ways of their own: a thing that is
        put down has him bow to where it is by then. So on the way it is looked at twice, and where it would have to be elsewhere it goes through that: for each pose `[(seconds, its answers there)]`."""
        b, out, begins = self.frame.body, [], self.how.get("begins") or {}
        for was, then in zip([None, *stands], stands):
            out.append([])
            if was is None or then.m.t - was.m.t < .3 or not (np.abs(then.own - was.own).max() > .02 or max(was.m.work, then.m.work) > .05):
                continue
            hard = min(max(was.m.work, then.m.work), 1.0)
            ends = then.m.t + FIRST["hips"][0] * (1.0 - hard) + FIRST["hips"][1] * hard
            leaves = max(was.m.t, begins.get(then.m.t, ends - TAKES["hips"]))
            for u in (1 / 3, 2 / 3):
                t = leaves + u * (ends - leaves)
                m = self._moment(t, {**self.start, **{c: float(w(np.array([t]))[0]) for c, w in ways.items()}}, {})
                # What he works against comes on when he stands for it, and is gone before he goes from there.
                lands = max((end for w in steps.values() if isinstance(w, _Steps) for _, end, *_ in w.steps if was.m.t < end < then.m.t + .2), default=leaves)
                share = _smooth((t - lands) / max(then.m.t - lands, .1)) if then.m.work > was.m.work else _smooth((t - leaves) / .2)
                evenly = was.own + (then.own - was.own) * _smooth(u)
                told = m.told
                told.force[:] = was.m.told.force * was.m.told.on[..., None] * (1.0 - share) + then.m.told.force * then.m.told.on[..., None] * share
                told.dear[:] = 2.0
                told.steps[:] = 0.0
                goes = np.zeros(2)
                for i, (_, _, foot) in enumerate(self.frame.legs):
                    x, y = (float(w(np.array([t]))[0]) if (w := steps.get((ANSWERS, (foot, k)))) is not None else self.start.get((ANSWERS, (foot, k)), 0.0) for k in ("goes x", "goes y"))
                    goes[i] = self.frame.sign * x
                    told.feet[0, i, self.frame.axis] += goes[i]
                    told.feet[0, i, 2] += y
                    told.bears[0, i] = 1.0 - _smooth((told.feet[0, i, 2] - b.sole[0]) / (.06 * b.L))
                if told.bears.min() < .5 < told.bears.max():
                    told.bears[:] = 0.0  # while it steps it falls a little, from the one foot to the other
                said = told.wants[0].copy()
                told.wants[0] += evenly * ~told.held[0]
                got = solve(b, told)
                own = (got.x[0] - said - self.frame.still) * ~told.held[0]
                if np.abs(own - evenly).max() > .035:
                    out[-1].append((t, self._in_drawing(m, own, got, 0, goes)))
        return out

    def _in_drawing(self, m: _Moment, own: np.ndarray, got, k: int, feet: np.ndarray) -> dict:
        """What a way to stand in space is in the figure's own controls, over what is said."""
        s, frame = self.s, self.frame
        b, P, sign = frame.body, frame.profile, frame.sign
        much = min(max(m.much, 0.0), 1.0)
        W = dict(zip(balance.WAYS, own * much))
        lean, bend = (W["hips nod"], W["chest nod"]) if P else (W["hips tilt"], W["chest tilt"])
        out = {(s.root, "x"): sign * b.L * W["hips f" if P else "hips l"], (s.root, "y"): b.L * W["hips z"], (s.root, "turn"): -sign * lean}
        for j in frame.spine:
            out[j, "turn"] = -sign * bend / len(frame.spine)
        if s.root in s.carriers:
            out[s.root, "twist"] = -W["hips yaw"]
        if frame.spine and frame.spine[-1] in s.carriers:
            out[frame.spine[-1], "twist"] = -(W["hips yaw"] + W["chest yaw"])
        if frame.own:
            for side, (top, _, _) in zip(SIDES, frame.arms):
                out[top, "x"], out[top, "y"] = P * b.A * W[f"{side} shoulder f"], b.A * W[f"{side} shoulder z"]
        for i, (_, _, foot) in enumerate(frame.legs):
            out[foot, "goes x"] = sign * feet[i] * much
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
        """The ways of the body's own through the poses `keys`, whose other controls go by `ways`: from pose to pose, each part at its time."""
        stands = self._stands(self._moments(keys, ways))
        out = self._steps(stands)
        out |= self._body_goes(stands, self._between(stands, ways, out))
        out |= self._upright(out, stands)
        return out | self._round(keys, stands, out)

    def _body_goes(self, stands: Sequence["_Stand"], between: Sequence[Sequence[tuple]]) -> dict:
        """The ways of hips, chest and shoulders, each as much before or after the poses as its part is, and through what is `between` these."""
        start, begins, keys, since = self.start, self.how.get("begins") or {}, {}, {}
        root, tops, feet = self.s.root, {a[0] for a in self.frame.arms}, {leg[2] for leg in self.frame.legs}
        controls = [c for c in dict.fromkeys([*(c for s in stands for c in s.row), *filter(is_answer, start)]) if c[1][0] not in feet and c[1][0] not in self.frame.above]
        was = {c: start.get(c, 0.0) for c in controls}
        first, last, before = dict(was), 0.0, 0.0
        for (m, _, row), on_way in zip(stands, between):
            hard = min(max(m.work, before), 1.0)
            for c in controls:
                v, through = row.get(c, 0.0), [(t, r.get(c, 0.0)) for t, r in on_way]
                if m.t <= 0:
                    first[c] = was[c] = v  # it stands so from the first frame
                if m.t <= 0 or abs(v - was[c]) < 1e-6 and all(abs(x - v) < 1e-6 for _, x in through):
                    continue
                part = "hips" if c[1][0] == root else "chest" if c[1][0] not in tops or not self.frame.own else "shoulder"
                at = max(m.t + FIRST[part][0] * (1.0 - hard) + FIRST[part][1] * hard, .35 * m.t, last + .04)
                leaves = max(at - (max(m.t - begins[m.t], .05) if m.t in begins else TAKES[part]), 0.0)
                them = [*((t, x) for t, x in through if leaves + .04 < t < at - .04), (at, v)]
                for t, x in them:
                    keys.setdefault(t, {})[c] = x
                since[them[0][0], c] = leaves
                was[c] = v
            last, before = max(m.t, 0.0), m.work
        of = self.it._controls
        ways = act({t: Pose(p, of) for t, p in keys.items()}, Pose(first, of), overlap=0.0, push=.6 * float(self.how.get("push") or 0.0), begins=since) if keys else {}
        return ways | {c: _still(v) for c, v in first.items() if c not in ways and v != start.get(c, 0.0)}

    def _steps(self, stands: Sequence["_Stand"]) -> dict:
        """The ways of the feet: from place to place in steps, one after the other, each on the ground before what it is set for."""
        start, b, out, last = self.start, self.frame.body, {}, 0.0
        goes = {leg[2]: [] for leg in self.frame.legs}  # (from when, until when, from, to, how high)
        at = {foot: start.get((ANSWERS, (foot, "goes x")), 0.0) for foot in goes}
        first = dict(at)
        tips = {foot: [(0.0, start.get((ANSWERS, (foot, "tips")), 0.0))] for foot in goes}
        for m, _, row in stands:
            them = [(foot, row[ANSWERS, (foot, "goes x")]) for foot in goes]
            them = sorted((abs(to - at[foot]), foot, to) for foot, to in them if abs(to - at[foot]) > .02 * b.L)
            if m.t <= 0:
                for _, foot, to in them:
                    at[foot] = first[foot] = to
                for foot in goes:
                    tips[foot] = [(0.0, row[ANSWERS, (foot, "tips")])]
                continue
            hard = min(m.work, 1.0)
            ends = max(m.t - .14 * hard + .10 * (1.0 - hard), last + .1)
            whole = sum(STEP[0] + STEP[1] * far / b.L for far, *_ in them)
            k = min(1.0, max(ends - last, STEP[2] * len(them)) / whole) if them else 1.0
            for far, foot, to in them:  # the one that goes farthest goes first
                takes = k * (STEP[0] + STEP[1] * far / b.L)
                goes[foot].append((max(ends - takes, 0.0), ends, at[foot], to, min(LIFTS[0] * far, LIFTS[1] * b.L)))
                at[foot], ends = to, ends - .92 * takes
            for foot in goes:
                tips[foot].append((max(m.t, goes[foot][-1][1] + .06 if goes[foot] else 0.0), row[ANSWERS, (foot, "tips")]))
            last = m.t
        for foot, steps in goes.items():
            steps.sort()
            if steps or first[foot] != start.get((ANSWERS, (foot, "goes x")), 0.0):
                out[ANSWERS, (foot, "goes x")] = _Steps(first[foot], steps, False)
            if steps:
                out[ANSWERS, (foot, "goes y")] = _Steps(0.0, steps, True)
            t, v = np.array(tips[foot]).T
            if steps or np.ptp(v) > 1e-6 or v[0] != start.get((ANSWERS, (foot, "tips")), 0.0):
                out[ANSWERS, (foot, "tips")] = _Tips(t, v, steps)
        return out

    def _round(self, keys: Mapping[float, Mapping], stands: Sequence["_Stand"], ways: Mapping) -> dict:
        """The figure turns: the chest goes first and the hips after it, and the feet step round, each at its time while the other stands."""
        it, c, b, out = self.it, (TURN, "view"), self.frame.body, {}
        views, was = getattr(it, "_views", None), self.start.get((TURN, "view"), it._controls.view)
        if views is None or not any(c in p for p in keys.values()):
            return out
        begins, turns, steps, last = was, [], {leg[2]: [] for leg in self.frame.legs}, 0.0
        for t in sorted(keys):
            if (to := keys[t].get(c)) is None or abs(to - was) < 1e-9:
                continue
            if t <= 0:
                begins = was = to
                continue
            by, was = to - was, to
            takes = min(TURNS[0] + TURNS[1] * abs(by), t - last)
            takes = t - self.how["begins"][t] if t in (self.how.get("begins") or {}) else takes
            a, last = t - takes, t
            turns.append((a, t, by))
            (left, right), lead = [leg[2] for leg in self.frame.legs], by > 0
            first, second = (left, right) if lead else (right, left)  # the foot on the side that it turns to
            if abs(by) < ROUND[0]:
                for foot in (first, second):
                    steps[foot].append((a, t, by, 0.0))
            elif abs(by) < ROUND[1]:
                steps[first].append((a + .10 * takes, a + .52 * takes, by, .05))
                steps[second].append((a + .56 * takes, a + 1.02 * takes, by, .06))
            else:
                steps[first].append((a + .08 * takes, a + .36 * takes, .55 * by, .05))
                steps[second].append((a + .36 * takes, a + .72 * takes, by, .07))
                steps[first].append((a + .72 * takes, a + 1.04 * takes, .45 * by, .05))
        whole = _Turned(begins, turns)
        out[c] = whole
        if self.frame.spine and self.frame.spine[-1] in views.parts:
            out[ANSWERS, (self.frame.spine[-1], "view")] = _Less(_Turned(begins, turns, .11), whole)
        for foot, them in steps.items():
            out[ANSWERS, (foot, "view")] = _Less(_Turned(begins, [s[:3] for s in them]), whole)
            if lifts := [(a, e, 0.0, 0.0, high * b.L) for a, e, _, high in them if high]:
                ups = _Steps(0.0, lifts, True)
                out[ANSWERS, (foot, "goes y")] = ups if (ANSWERS, (foot, "goes y")) not in ways else _Sum([ways[ANSWERS, (foot, "goes y")], ups], 1.0)
        return out

    def _upright(self, ways: Mapping, stands: Sequence["_Stand"]) -> dict:
        """What takes the body's lean back again, in step with it: arms that hang or point somewhere; and the head, that looks where it looked but for what the work does to it: who pushes with all he has
        has it down between his arms, on the back's line, who hangs in a rope brings it forward, and under a load the chin comes in."""
        s, frame, out = self.s, self.frame, {}
        lean = [(ANSWERS, (j, "turn")) for j in (s.root, *frame.spine)]
        if not any(c in ways for c in lean):
            return out
        them = [ways.get(c) or _still(self.start.get(c, 0.0)) for c in lean]
        for top, elbow, _ in frame.arms:
            j = top if frame.own else elbow
            out[ANSWERS, (j, "turn")] = _Sum(them, -HANGS * s.side[j])
        n, t, shares, chins = len(frame.above), [0.0], [], []
        for m, _, _ in stands:
            force = (m.told.force[0] * m.told.on[0][:, None]).sum(0) / HARDEST
            push, load = float(np.clip(force[0], -1, 1)), float(np.clip(force[2], 0, 1))
            shares.append(-(UPRIGHT + (PUSHES - UPRIGHT) * push if push > 0 else UPRIGHT - (PULLS - UPRIGHT) * push) / n if n else 0.0)
            chins.append(-frame.sign * LOADED * load * min(m.much, 1.0) / n if n else 0.0)
            t += [m.t] * (m.t > 0)
        if len(t) > len(shares):  # the first pose is later than the act begins, and was looked at where that begins
            t = t[1:]
        for j in frame.above:
            out[ANSWERS, (j, "turn")] = _Sum(them, _line(t, shares), _line(t, chins))
        return out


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
        return dict.fromkeys(c for c in self._itself._said if c[0] in joints or c[0] == ANSWERS)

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
        return {**keys[0.0], **{c: float(w.values[-1]) for c, w in _Asked(self, frame, start, {}).ways(keys, ways).items()}}

    def _with_works(self, keys: Mapping[float, Pose], start: Mapping) -> dict:
        """How hard a hand works is said with where it is: at a pose that puts it elsewhere and doesn't say it, it does no work."""
        known = {c for says in (start, *keys.values()) for c in says if c[0] == ANSWERS and c[1][1] in WORKS and c[1] != "much"}
        out = {}
        for t, p in keys.items():
            more = {c: 0.0 for c in known if c not in p and (c[1][0], "reach") in p}
            out[t] = Pose({**p._says, **more}, p.of, p.figure) if more else p
        return out

    # -- in an act --------------------------------------------------------------------------
    def _ways_through(self, keys: Mapping[float, Pose], start: Pose, *, answers: float | None = None, **how) -> dict:
        if not (self._answers_now() or answers or any(MUCH in p for p in keys.values())):
            return super()._ways_through(keys, start, **how)
        keys = self._with_works(keys, start)
        out = super()._ways_through(keys, start, **how)
        frame = self._in_space
        return {**out, **_Asked(self, frame, start, how, answers).ways(keys, out)} if frame is not None and any(map(_asks, out)) else out

    # -- in a frame -------------------------------------------------------------------------
    def _with_answers(self, posed: dict) -> dict:
        """What poses say of the joints, with what the body does for them."""
        out = dict(posed)
        for c, t in self._said.items():
            if is_answer(c) and c[1][1] in _OF_JOINT:
                v = t.node.read("value", 0)
                out[c[1]] = out[c[1]] + v if c[1] in out else v
        return out

    def _foot_goes(self, foot: str) -> tuple | None:
        """How far an ankle has gone by itself, along the picture and up, and how far the foot is turned; None where it never does."""
        got = [self._said.get((ANSWERS, (foot, w))) for w in _FEET]
        if not any(t is not None for t in got):
            return None
        x, y, tips = (0.0 if t is None else t.node.read("value", 0) for t in got)
        if got[2] is None or self._in_space is None:
            return x, y, 0.0
        P = self.skeleton.profile
        dx, dz = _tipped(self._in_space.body.sole, tips, X)
        return x + P * dx, y + dz, -P * tips


def _tipped(sole: tuple, a, m=np) -> tuple:
    """How far forward and up an ankle is whose heel is up by an angle, the foot turned about its ball."""
    ankle, _, ball = sole
    c, s = m.cos(a), m.sin(a)
    return ball - ball * c + ankle * s, ankle * c + ball * s - ankle


_W = {w: i for i, w in enumerate(balance.WAYS)}
#: From where it looks for the way to have hold of something heavy: low, and his hips behind it.
_SQUATS = np.array([{"hips z": -.35, "hips f": -.12, "hips nod": .35}.get(w, 0.0) for w in balance.WAYS])


def _asks(c) -> bool:
    """Whether what goes on with a control may be something for the body to answer."""
    return c[0] not in ("gaze", "breath", "holds") and not (isinstance(c[1], tuple) and c[1][0] in ("drawing", "along", "number", "curl", "round"))


def _smooth(u: float) -> float:
    u = min(max(u, 0.0), 1.0)
    return u * u * (3 - 2 * u)


def _still(v: float) -> Way:
    return Way(np.zeros(1), np.array([float(v)]), np.zeros(1))


def _line(times: Sequence[float], values: Sequence[float]) -> Way:
    """The way through some values at their times."""
    x, y = np.array(times, float), np.array(values, float)
    return Way(x, y, _slopes(x, y))


class _Sum:
    """A way that goes as others together do, so `much` of them, a number or a way, and `more` besides."""

    def __init__(self, them: Sequence, much, more=None):
        self.them, self.much, self.more, self.first = them, much, more, None
        self.times = np.unique(np.concatenate([w.times for w in (*them, *(w for w in (much, more) if isinstance(w, Way)))]))
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        out = (self.much(t) if isinstance(self.much, Way) else self.much) * sum(w(t) for w in self.them)
        return out if self.more is None else out + self.more(t)


class _Steps:
    """The way of a foot over the ground, or how high it is over it (`up`), through steps `(from when, until when, from, to, how high)`."""

    def __init__(self, begins: float, steps: Sequence[tuple], up: bool):
        self.begins, self.steps, self.up, self.first, self.lifts = begins, steps, up, None, up
        self.times = np.unique([0.0, *(t for a, b, *_ in steps for t in (a, (a + b) / 2, b))])
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        t = np.asarray(t, float)
        out = np.full(np.shape(t), 0.0 if self.up else self.begins)
        for a, b, x, y, high in self.steps:
            u = np.clip((t - a) / (b - a), 0.0, 1.0)
            if self.up:  # up quickly and down softly
                out = out + high * np.sin(np.pi * u ** .8) ** 1.5
            else:
                v = np.clip((u - .06) / .86, 0.0, 1.0)
                out = out + (y - x) * v * v * (3 - 2 * v)
        return out


class _Tips:
    """How far a heel is up: as the poses have it, and on the way of a step, which pushes off from the ball."""

    def __init__(self, times: np.ndarray, values: np.ndarray, steps: Sequence[tuple]):
        x, y = [0.0], [values[0]]
        for t, v in zip(times[1:], values[1:]):
            if v != y[-1]:
                begins = max(t - .30, x[-1] + 1e-3)
                x += [begins, max(t, begins + 1e-3)]
                y += [y[-1], v]
        x, y = np.array(x), np.array(y)
        self.way, self.steps, self.first = Way(x, y, _slopes(x, y)), steps, None
        self.times = np.unique(np.concatenate([x, *[np.linspace(a - .08, b, 6) for a, b, *_ in steps]]).clip(0.0))
        self.values = np.asarray(self(self.times))

    def __call__(self, t):
        t = np.asarray(t, float)
        out = self.way(t)
        for a, b, *_ in self.steps:
            u = np.clip((t - a + .10) / (b - a + .10), 0.0, 1.0)
            up = .55 * np.sin(np.pi * np.minimum(1.35 * u, 1.0)) ** 2 * (1 - u)
            out = np.where((u > 0) & (u < 1), out * (1 - np.sin(np.pi * u)) + up, out)
        return out


__all__ = ["Answers"]
