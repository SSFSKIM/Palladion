"""To which side an elbow goes while its hand is at places.

Two bones reach a place in two ways, and of somebody who faces us the elbow hangs outwards under a low hand and down under one held out (`skeleton.hanging`). In between it comes toward us and
changes its side. Where a hand passes near the shoulder the arm is folded meanwhile, and the elbow shoots from the one side to the other within a frame or two.

**So an act looks at each move of a hand whole** (`_Moves._move`): the poses are as they are, and what is looked for is the best way between them. Where the elbow goes well by itself nothing is
said. Else it keeps the side it had, or changes it where the two places it can be at are nearest to each other, or evenly all the way, the hand going as it is told; or the two bones turn evenly
from the one pose into the other, the lower one seen shorter as it comes through toward us, and the hand goes a little beside its way: not one that has hold of cloth, which may be no longer
than to where the hand is told to be. The best is the one whose elbow never goes fast.

`{"right elbow": "down"}` says the side in words, for as long as the hand is at that place: the elbow lies as far that way as the two bones let it."""

from __future__ import annotations

import math
from typing import Mapping, NamedTuple

import numpy as np

from palladion import expr as X

from .points import Joint
from .pose import Pose, Way
from .places import STEP
from .reads import now
from .skeleton import Reach

#: How far to its side an elbow stays that has one: of 1, as far as the bones have it, to 0 toward us.
HOLDS = .9
#: How far over the place has to be to which a hand goes for the elbow to change its side on the way.
OVER = .6
#: How long it takes to come to have a side, or to have none again.
TURNS = .2
#: At how many moments of each stretch of a move it is looked at.
LOOKS = 7
#: How fast an elbow may go for its move to be left as it is, in lengths of the arm a frame of the 24 a second (`_Arm.cost`), and how much better, of what it is, another way has to be.
WELL, GAINS = .12, .2
#: What else counts: how much shorter a bone is seen than it is, past so much, and how far beside its way a hand goes, in lengths of the arm.
PRESSED, FREE, BESIDE = .2, .1, .2
#: How short, of its length, the lower bone is seen at most as it turns through toward us.
SHORT = .35
#: How far its two bones are turned from their rest where a move goes by them, and by how much it does, beside its other controls.
BENT = "bent up", "bent on", "bent long", "bent"
#: How far to the side a way has to be seen for a word to say it, of 1.
SEEN = .25
#: How long a move takes to go so, and to be again as it is by itself, as a share of it and in seconds at most.
EDGE = .3, .25
#: What a hand does in less time, in seconds, it does at once, and its elbow too: nothing is seen between the two.
AT_ONCE = .06
#: The controls of it, beside those of the hand's place: which side, 1 left of the way from the shoulder to the hand and -1 right; and how much.
SIDE, SIDED = "side", "sided"
#: What an act finds out and no pose says.
SAYS = SIDE, SIDED, *BENT
#: What a pose may call the side: of any figure, of one who faces us and of one seen from the side. A pose holds the word's number here.
WORDS = "up", "down", "out", "in", "forward", "back"


def number_of(name: str, word: str) -> float:
    """What a pose holds for a word."""
    if word not in WORDS:
        raise ValueError(f"{name!r}: an elbow goes {', '.join(map(repr, WORDS[:-1]))} or {WORDS[-1]!r}, not {word!r}")
    return float(WORDS.index(word))


def toward(word: float, x: float, y: float, out: float, ahead: float) -> float:
    """On which side of the way (x, y) an elbow lies that goes where a word says; `out`, `ahead`: how far to the right these two are seen."""
    name = WORDS[int(word)]
    u, v = {"up": (0.0, 1.0), "down": (0.0, -1.0), "out": (out, 0.0), "in": (-out, 0.0), "forward": (ahead, 0.0), "back": (-ahead, 0.0)}[name]
    if abs(u) + abs(v) < SEEN:
        raise ValueError(f"an elbow is told to go {name!r}, which nobody sees of a figure that {'faces us' if name in ('forward', 'back') else 'is seen from the side'} just then: say {' or '.join(map(repr, WORDS[2:4] if name in WORDS[4:] else WORDS[4:]))}, 'up' or 'down'")
    return 1.0 if x * v - y * u >= 0 else -1.0


def keeping(own, side, sided):
    """`Reach.bend` of an elbow that has a side: `own`, where it goes by itself, a function too."""
    def bend(x, y, m):
        n = own(x, y, m) if callable(own) else own
        return n + sided * (.5 * (1 + side) * m.maximum(n, HOLDS) + .5 * (1 - side) * m.minimum(n, -HOLDS) - n)

    return bend


class Elbows:
    """What a figure does about the sides of its elbows; a part of `figure.Rig`."""

    def _kept_side(self, end: str, own, in_picture=False):
        """The side that an elbow goes to by itself, with the one that it is told or that an act has found for a move, which is as it is seen: in the figure's own plane, or the picture's."""
        said = self._said
        if (end, SIDED) not in said:
            return own
        side, sided = (said[end, k].node.read("value", 0) for k in (SIDE, SIDED))
        if self._views is not None and not in_picture:
            side = side * X.where(self._aspect(end) < 0, -1.0, 1.0)
        return keeping(self.skeleton.drawn_side(end) if own is None else own, side, sided)

    def _goes_from(self, hand: str) -> list:
        """The way from its shoulder to where a hand is told to be, as it is seen, and how far to the right are the outside of that shoulder and what lies before the figure."""
        s, (to, _), v = self.skeleton, self._placing(hand), self._views
        shoulder = s.parent[s.parent[hand]]
        x, y = (self._places[shoulder].node.read("translation", i) for i in (0, 1))
        sine, cosine = self._faces(self._frame_of(hand)) if v is not None else (float(s.profile), 0.0 if s.profile else 1.0)
        return [to[-2] - x, to[-1] - y, (s.side[hand] if v is None else math.copysign(1.0, v.across[shoulder])) * cosine, sine]

    def _placed_whole(self, pose: Pose) -> Mapping:
        """An elbow that is told a side in words has the side that this is now."""
        words, whole = {c[0]: v for c, v in pose.items() if c[1] == "elbow"}, super()._placed_whole(pose)
        if words:
            whole = {c: v for c, v in whole.items() if c[1] != "elbow"}
        for hand, word in words.items():
            for c in whole:
                if c[0] == hand:
                    self._value(c)
            _is_at_a_place(self, hand)
            self._settle()
            instead = {self._said[c].node.read("value", 0).owner: float(v) for c, v in whole.items() if c in self._said}
            whole |= {(hand, SIDE): toward(word, *now(self._goes_from(hand), "where an elbow goes", instead=instead).tolist()), (hand, SIDED): 1.0}
        return whole


def _is_at_a_place(figure, hand: str) -> None:
    if (hand, "reach") not in figure._said:
        raise ValueError(f"{figure.skeleton.parent[hand]!r}: a word says where it is while its hand is at a place, `{{{hand!r}: {{\"at\": ...}}}}`; it bends by angles alone here")


def sides(act) -> dict:
    """The ways of the sides of a figure's elbows through an act, and of its arms' two bones where a move goes by these, `{control: Way}`: for the moves that aren't well as they are, and for
    elbows that are told a side."""
    figure, out = getattr(act._rig, "_itself", None), {}
    if not isinstance(figure, Elbows):
        return out
    s, moments = figure.skeleton, sorted(act._poses)
    for hand in dict.fromkeys(c[0] for p in act._poses.values() for c, v in p.items() if (c[1] == "reach" and v or c[1] == "elbow") and c[0] in s.rest):
        own, words = figure._side(hand), {t: act._poses[t][hand, "elbow"] for t in moments if (hand, "elbow") in act._poses[t]}
        if words:
            _is_at_a_place(figure, hand)
        if s.parent[hand] is None or not callable(own) and not words and (hand, SIDED) not in figure._said:
            continue
        its = [t for t in moments if (hand, "reach") in act._poses[t] or t in words]
        out |= _Moves(act, figure, hand, own if callable(own) else lambda x, y, m, n=s.drawn_side(hand): 0 * x + n, words, callable(own)).through(its)
    return out


class _Arm(NamedTuple):
    """Where an elbow and a hand are at some moments of a move, from their shoulder, the bones being `long`."""

    elbow: np.ndarray
    hand: np.ndarray
    long: tuple

    @classmethod
    def at(cls, v: np.ndarray, bend, long: tuple) -> "_Arm":
        """Of a hand that is told to be at `v`: what `Skeleton._two` makes of it."""
        a, b = long
        d, full = np.maximum(np.hypot(*v.T), 1e-9), a + b
        soft = Reach.soft * full
        near = np.maximum(np.where(d <= full - soft, d, full - soft * np.exp((full - soft - np.maximum(d, full - soft)) / soft)), abs(a - b) + 1e-6 * full)
        along, u = (a * a - b * b + near * near) / (2 * near), v / d[:, None]
        across = bend * np.sqrt(np.maximum(a * a - along * along, 0.0))
        return cls(u * along[:, None] + np.stack([-u[:, 1], u[:, 0]], 1) * across[:, None], u * near[:, None], long)

    @classmethod
    def turned(cls, up, on, share, long: tuple) -> "_Arm":
        """By the angle of its upper bone, by how much the lower one goes on from that, and how long this is seen, of its length."""
        elbow = long[0] * np.stack([np.cos(up), np.sin(up)], 1)
        return cls(elbow, elbow + long[1] * np.stack([share * np.cos(up + on), share * np.sin(up + on)], 1), long)

    def angles(self) -> tuple[np.ndarray, np.ndarray]:
        up, (x, y) = np.arctan2(self.elbow[:, 1], self.elbow[:, 0]), (self.hand - self.elbow).T
        return up, np.remainder(np.arctan2(y, x) - up + math.pi, 2 * math.pi) - math.pi

    def cost(self, t: np.ndarray, told: np.ndarray) -> float:
        """How badly it moves: the fastest that its elbow goes, half as much its hand, how short a bone is seen, and how far the hand is from where it is told to be."""
        full, frame = sum(self.long), 24 * np.maximum(np.diff(t), 1e-4)
        fast = lambda p: float((np.hypot(*np.diff(p, axis=0).T) / frame).max()) / full  # noqa: E731
        short = 1 - min((np.hypot(*self.elbow.T) / self.long[0]).min(), (np.hypot(*(self.hand - self.elbow).T) / self.long[1]).min())
        return fast(self.elbow) + .5 * fast(self.hand) + PRESSED * max(short - FREE, 0.0) + BESIDE * float(np.hypot(*(self.hand - told).T).max()) / full


class _Moves:
    """The moves of one hand through an act."""

    def __init__(self, act, figure, hand: str, own, words: Mapping, free: bool):
        self.act, self.figure, self.hand, self.own, self.words, self.free = act, figure, hand, own, words, free and figure._views is None
        for whose in (figure, *(c[1][1].of.rig._itself for c in figure._said if c[0] == hand and c[1][0] == "round" and isinstance(getattr(c[1][1], "of", None), Joint))):
            whose._settle()  # and of one whose hand or wrist it has hold of, what a play before this one did
        from .hands import _Ahead

        s, self.ways, self.ahead = figure.skeleton, {**act._stay, **act._ways}, _Ahead.of(act, SAYS)
        middle, part = s.parent[hand], figure._reaching(hand).get("part", (0.0, 0.0))
        stretch = [figure._said[j, "stretch"].node.read("value", 0) if (j, "stretch") in figure._said else 1.0 for j in (middle, hand)]
        self.goes = [*figure._goes_from(hand), *part, *stretch]  # as it is seen, which is how it is of one who is posed as he is seen: only his moves are looked at (`free`)
        self.bones = s.bone(middle), s.bone(hand)
        self.rest = [0.0, 0.0]  # the angles at which the two were drawn, the lower one's to what of the hand is at places
        self.reach = self.ways.get((hand, "reach"))
        self.began = float(now([figure._said[hand, "reach"].node.read("value", 0)], "whether a hand is at a place")[0]) > .5

    def _there(self, t: float) -> bool:
        return float(self.reach(np.array([t]))[0]) > .5 if self.reach is not None else self.began

    def _now(self, t: float) -> list:
        return self.ahead.now(self.goes, "where a hand goes", t).tolist()

    def _grips(self, a: float, b: float) -> bool:
        """Whether it has hold of cloth or of a strip at some time between two moments."""
        if (way := self.ways.get((self.hand, "grips"))) is None:
            return (self.hand, "grips") in (said := self.figure._said) and float(now([said[self.hand, "grips"].node.read("value", 0)], "whether a hand has hold of cloth")[0]) > .5
        return any(float(v) > .5 for v in way(np.unique([a, b, *(t for t in way.times if a < t < b)])))

    def _side(self, word: float, t: float) -> float:
        return toward(word, *self._now(t)[:4])

    def _look(self, t: float) -> np.ndarray:
        """Where the hand is told to be from its shoulder, and how long the two bones are."""
        x, y, *_, px, py, a, b = self._now(t)
        (ax, ay), (bx, by) = self.bones
        self.rest = [math.atan2(ay, ax), math.atan2(by * b + py, bx * b + px)]
        return np.array([x, y, math.hypot(ax, ay) * a, math.hypot(bx * b + px, by * b + py)])

    def _moments(self, a: float, b: float) -> np.ndarray:
        """When to look at the hand on its way from the one moment to the other: while it goes."""
        its = [w for (n, what), w in self.ways.items() if n == self.hand or what in ("turn", "swing", "x", "y")]
        knots = sorted({a, b, *(float(t) for w in its for t in w.times if a < t < b)})
        out = [a]
        for u, v in zip(knots, knots[1:]):
            if any(abs(float(w(np.array([u + f * (v - u)]))[0]) - float(w(np.array([u]))[0])) > 1e-6 for w in its for f in (.5, 1.0)):
                out += np.linspace(u, v, LOOKS)[1:].tolist()
            else:
                out.append(v)
        return np.unique(out)

    def through(self, its: list) -> dict:
        said, hand = self.figure._said, self.hand
        had = tuple(now([said[hand, k].node.read("value", 0) for k in (SIDE, SIDED)], "the side of an elbow").tolist()) if (hand, SIDED) in said else (0.0, 0.0)
        side = had[0] if had[1] > .5 else None  # None: it goes where it goes by itself
        there, last = self.began, 0.0
        rows, bent = [], []  # (when, what its side is from then on, None as it goes by itself, and how long it takes to); and (when, how the two bones are turned, how much it goes by that)
        for t in its:
            is_there, word = self._there(t), self.words.get(t)
            if is_there and there and t - last > .02 and self.free:
                side = self._move(last, t, side, word, rows, bent)
            elif is_there and word is not None:
                side = self._side(word, t)
                rows.append((max(t - TURNS, last), side, TURNS) if there else (last, side, STEP))  # coming to a place, it is on that side as far as it is there yet
            elif side is not None and (not is_there or (hand, "reach") in self.act._poses[t]):  # as it hangs its angles say it
                side = rows.append((last, None, TURNS))
            there, last = is_there, t
        if had[1] <= .5 and all(v is None for _, v, _ in rows):
            return {}
        return self._ways_of(rows, had) | ({(hand, k): _way(*np.array([(t, p[i]) for t, *p in bent]).T) for i, k in enumerate(BENT)} if bent else {})

    def _move(self, a: float, b: float, side, word, rows: list, bent: list):
        """How the elbow goes from the one pose to the next, where it is as it is by itself, or as a word has it: by itself, where that is well; else the best of keeping to its side or changing
        it where that is seen least, on the hand's way as it is, or as the two bones turn from the one pose into the other. The side that it has then."""
        t = self._moments(a, b)
        looks = np.array([self._look(float(u)) for u in t])
        first, last = _goes(looks[:, :2], 1e-3 * float(looks[0, 2:].sum()))  # it stands before that, or after, as its poses say how long
        t, looks = t[first:last + 1], looks[first:last + 1]
        a, b = float(t[0]), float(t[-1])
        if side is None and word is None and b - a < AT_ONCE:
            return None
        fine = np.unique(np.concatenate([np.linspace(u, v, max(int((v - u) * 96), 1) + 1) for u, v in zip(t, t[1:])]))
        v = np.stack([Way(t, looks[:, i], np.gradient(looks[:, i], t))(fine) for i in (0, 1)], 1)
        long, edge = tuple(looks[:, 2:].mean(0).tolist()), min(EDGE[0] * (b - a), EDGE[1])
        n = self.own(*(v / np.maximum(np.hypot(*v.T), 1e-9)[:, None]).T, np)
        begins, ends = (1.0 if side is None else 0.0), (1.0 if word is None else 0.0)  # by itself
        as_is = _Arm.at(v, n, long)
        well = as_is.cost(fine, as_is.hand)
        if begins and ends and well < WELL:
            return None
        has = (1 - begins * (1 - _even(fine, a, a + edge))) * (1 - ends * _even(fine, b - edge, b))
        first = math.copysign(1.0, n[0] if side is None else side)
        lasts = [self._side(word, b)] if word is not None else [s for s in (1.0, -1.0) if s * n[-1] > -OVER]
        best = (well if begins and ends else math.inf), None
        for last in lasts:
            for how in self._ways_to(fine, v, lambda s: n + has * (s - n), long, first, last):
                if (cost := how[0].cost(fine, as_is.hand)) < best[0] - (0 if best[1] else GAINS * well):
                    best = cost, (last, *how)
        if best[1] is None:
            return None
        last, _, changes, by_bones = best[1]
        rows.append((a, first, edge if begins else STEP))
        if changes is not None:
            rows.append((changes[0], last, changes[1]))
        if ends:
            rows.append((b - edge, None, edge))
        if by_bones is not None:
            step = max(len(fine) // 48, 1)
            keep = np.unique(np.r_[np.arange(0, len(fine), step), len(fine) - 1])
            up, on, share = by_bones
            much = _even(np.minimum(fine - a, b - fine), 0.0, edge)
            whole = 2 * math.pi * round((bent[-1][1] + self.rest[0] - up[0]) / (2 * math.pi)) if bent else 0.0  # on from the last move's, the same way round
            other = 2 * math.pi * round((bent[-1][2] + self.rest[1] - up[0] - on[0]) / (2 * math.pi)) if bent else 0.0
            bent += [(float(fine[k]), float(up[k]) - self.rest[0] + whole, float(up[k] + on[k]) - self.rest[1] + other, float(share[k]), float(much[k])) for k in keep if not bent or fine[k] > bent[-1][0]]
        return None if ends else last

    def _ways_to(self, t: np.ndarray, v: np.ndarray, from_there, long: tuple, first: float, last: float):
        """The ways in which an elbow that is on one side comes to be on another, or stays there: `(the arm, when it changes and how long it takes to, how its two bones are turned where it goes
        by them)`. `from_there`: a side, come to from where the elbow was."""
        sides = {s: _Arm.at(v, from_there(np.full(len(t), s)), long) for s in (first, last)}
        if first == last:
            yield sides[first], None, None
        else:  # where the two are nearest to each other; and toward us all the way
            k = int(np.argmin(np.hypot(*(sides[first].elbow[:-1] - sides[last].elbow[1:]).T)))
            pick = np.arange(len(t)) <= k
            yield _Arm(np.where(pick[:, None], sides[first].elbow, sides[last].elbow), sides[first].hand, long), (.5 * (t[k] + t[k + 1]), STEP), None
            yield _Arm.at(v, from_there(first + (last - first) * _even(t, t[0], t[-1])), long), (float(t[0]), float(t[-1] - t[0])), None
        chord = v[-1] - v[0]
        if self._grips(float(t[0]), float(t[-1])):
            return
        if (size := float(chord @ chord)) < 1e-6 * sum(long) ** 2:
            return
        goes = ((v - v[0]) @ chord) / size
        ups, ons = np.array([[x[k] for x in sides[s].angles()] for s, k in ((first, 0), (last, -1))]).T
        up = ups[0] + goes * math.remainder(ups[1] - ups[0], 2 * math.pi)
        if first == last:
            through = [(ons[1], None)] if ons[0] * ons[1] > 0 else []
        else:  # by a straight arm, or by a folded one
            through = [(ons[1], 0.0), (ons[1] + math.copysign(2 * math.pi, ons[0]), math.copysign(math.pi, ons[0]))]
        for to, by in through:
            on = ons[0] + goes * (to - ons[0])
            when = None
            if by is not None:
                over = np.nonzero(np.diff(np.sign(on - by)))[0]
                if not len(over):
                    continue
                k = int(over[0])
                when = float(t[k] + (t[k + 1] - t[k]) * (by - on[k]) / (on[k + 1] - on[k])), STEP
            # turned toward us as far as the hand is then nearest to where it is told to be
            up_to, bone = v - long[0] * np.stack([np.cos(up), np.sin(up)], 1), np.stack([np.cos(up + on), np.sin(up + on)], 1)
            share = (up_to * bone).sum(1) / long[1]
            share = np.minimum(.5 * (share + SHORT + np.sqrt((share - SHORT) ** 2 + .04)), 1.0)
            yield _Arm.turned(up, on, share, long), when, (up, on, share)

    def _ways_of(self, rows: list, had: tuple) -> dict:
        """The two controls: which side, and whether it has one."""
        side, sided = {0.0: had[0]}, {0.0: float(had[1] > .5)}
        for t, to, takes in rows:
            t, s, has = max(t, max(side)), side[max(side)], sided[max(sided)]
            if has and to is not None:
                side |= {t: s, t + takes: to}
                continue
            u = max(t, max(sided))
            if has:
                side[u + takes], sided[u], sided[u + takes] = s, 1.0, 0.0
            elif to is not None:
                side[t + STEP if t in side else t], sided[u], sided[u + takes] = to, 0.0, 1.0
        return {(self.hand, k): _way(sorted(at), [at[t] for t in sorted(at)], flat=True) for k, at in ((SIDE, side), (SIDED, sided))}


def timed(ways: Mapping, was: list, now: list) -> dict:
    """Of an act's ways those of `sides`, its poses being at other moments than when they were found."""
    shift = np.subtract(now, was) if len(was) == len(now) else np.zeros(1)
    return {c: Way(t := w.times + np.interp(w.times, was, shift), w.values, np.gradient(w.values, t) if c[1] in BENT else w.slopes) for c, w in ways.items() if c[1] in SAYS} if shift.size == len(was) else {}


def _goes(p: np.ndarray, still: float) -> tuple[int, int]:
    """Between which two of its places something goes: all before the one and after the other are the same."""
    from_there, to_there = (np.nonzero(np.hypot(*(p - q).T) > still)[0] for q in (p[0], p[-1]))
    return (max(int(from_there[0]) - 1, 0), min(int(to_there[-1]) + 1, len(p) - 1)) if len(from_there) and len(to_there) else (0, len(p) - 1)


def _even(t, a: float, b: float):
    """From 0 to 1 between two moments."""
    u = np.clip((t - a) / max(b - a, 1e-6), 0.0, 1.0)
    return u * u * (3 - 2 * u)


def _way(times, values, flat=False) -> Way:
    times, values = np.asarray(times, float), np.asarray(values, float)
    return Way(times, values, np.zeros(len(times)) if flat or len(times) < 2 else np.gradient(values, times))


__all__ = ["Elbows", "SAYS", "keeping", "number_of", "sides", "timed", "toward"]
