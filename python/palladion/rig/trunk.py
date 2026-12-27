"""The drawing of a body that carries limbs goes with them.

A body turned about its back takes its shoulders and its hips round: seen from the side the near shoulder goes forward and the far one
back, and of the chest between them the near side is what one sees. So where a joint that carries a limb goes out of its place on the
body, by such a turn, a shrug or an arm raised high, **the body's own drawing goes there with it**: an armhole stays round its arm, and a hip
in its skirt. `Trunk` is that as a way of bending (`bend.Marks`, `chain.Chain`), added to the one the drawing has: its values are how far
those joints are out of their places, and its weights how much of that each point of the drawing takes.

**It is made of the joints alone**, so all that is drawn on a body goes in one way, whatever is put on it first.

**Across the body** it is the most at the joint. Seen from the side, that is the middle of a round thing, and it falls to nothing about the
edges, where the round goes out of sight; one side of the joint comes to be narrower and the other wider, as foreshortening has it, and never
so narrow that it folds. A body turned so is a little wider than from the side: some of its front shows. Of a body that faces us the
joints are at its edges, and each has its own half; its middle goes round to the side that goes back.

**It bows** (`"bow"`): the middle of the body, between hips and shoulders, goes out of the line through them, as weight or a press has it
(`figure.Rig._bows`); at both ends it stays where the joints are.

**Along it** the waist takes up what is between the chest's turn and the hips'. Above the shoulders the collar goes less far, being narrower,
and what is under the head not at all; what hangs below the hips goes with them."""

from __future__ import annotations

import copy
import math
from typing import Mapping

import numpy as np

from palladion import expr as X

from .skeleton import SIDES, Skeleton, _cos, _sin, _up_from

#: How much wider from the side a body is that is turned by a quarter, as a share of its width.
FRONT = .25
#: How far the middle of a body that faces us goes round, of how wide it is to one side.
DEEP = .3
#: How far from it a joint's share reaches, in shares of how far the joint is from the back's line: nearer, and a quarter turn would fold the drawing.
ROOM = 1.5
#: The shares of the way there in which it begins to fall and comes to rest at nothing, from the side and from the front.
SIDE, FACE = (.34, .26), (.17, .17)
#: How much of the shoulders' way the collar goes.
COLLAR = .45
#: How far its middle bows out at the most, as a share of the way from the hips to the shoulders.
BOWS = .2
#: How much a body keeps of itself when it is pressed or drawn out (`chain.Chain.volume`): at the hips and the belly, at the shoulders, at the neck and over it.
VOLUME = (1.0, .55, .2)


def _smooth(u):
    u = np.clip(u, 0, 1)
    return u * u * (3 - 2 * u)


def _falls(u: np.ndarray, top: float, foot: float) -> np.ndarray:
    """From 1 at 0 to 0 at 1 as evenly as a smooth way can."""
    u = np.clip(u, 0, 1)
    begins = np.minimum(u, top) ** 2 / (2 * top) + np.maximum(u - top, 0)
    return 1 - (begins - np.maximum(u - 1 + foot, 0) ** 2 / (2 * foot)) / (1 - (top + foot) / 2)


class Trunk:
    """What a body's drawing has of the pairs of limbs it carries (`Skeleton.carries`). Its values, two numbers each, are named by the pair and
    `"left"` or `"right"`, how far that limb's first joint is out of its place on the body, `"wider"`, how much wider the body is there, as a
    vector along its width, and `"middle"`, how far the middle of one that faces us goes."""

    def __init__(self, of: Skeleton):
        s = of
        self.of, self.near = s, {1: 1, -1: 0, 0: None}[s.profile]  # a figure that looks to the right shows us its right side
        place = {n: np.array(s.rest[c.tops[self.near or 0]] if s.profile else np.mean([s.rest[t] for t in c.tops], axis=0), float) for n, c in s.carries.items()}
        limbs = s.limbs()
        low, high = (f(place, key=lambda n: place[n][1]) for f in (min, max))
        up = place[high] - place[low]
        if np.hypot(*up) < .5 * s.carries[low].wide:  # one pair, or two in one place: the way of the back there
            on = s.carries[high].on
            up = np.array(next((s.bone(n) for n in s.order if s.parent[n] == on and n not in limbs), s.bone(on) if s.parent[on] else (0.0, 1.0)), float)
        self.up = up / np.hypot(*up)
        self.across = np.array([self.up[1], -self.up[0]])
        self._first = place[low]
        at = {n: (p - self._first) @ self.up for n, p in place.items()}
        self.pairs = {}  # from the hips up, of two at one height the one
        for n in sorted(at, key=at.get):
            if not self.pairs or at[n] - at[[*self.pairs][-1]] > .1 * s.carries[n].wide:
                self.pairs[n] = s.carries[n]
        self._high = np.array([at[n] for n in self.pairs])
        self._at = np.array([(place[n] - self._first) @ self.across for n in self.pairs])
        above, h = [], self._high[-1]  # the next two joints of the back over the shoulders, a neck and what is on it
        on = self.pairs[[*self.pairs][-1]].on
        while len(above) < 2 and (on := next((n for n in s.order if s.parent[n] == on and n not in limbs), None)) is not None:
            to = float((np.array(s.rest[on]) - self._first) @ self.up)
            if to > h + .1 * self.pairs[[*self.pairs][-1]].wide:
                above.append(to)
                h = to
        self._above = above
        sides = [SIDES[self.near]] if s.profile else [*SIDES]
        first = next(iter(self.pairs))
        self.names = tuple((n, what) for n in self.pairs for what in (*sides, *(["middle"] if not s.profile else ["wider"] if n != first else [])))
        #: The two joints of the back between which it bows, and how high they are: the ones that carry its limbs, or where one pair is alone the back's own next to it.
        self.bows = self._bent_between([c.on for c in self.pairs.values()], limbs)
        #: The joints at the ends of the bones between those two, and how long each bone is.
        self.spine: dict[str, float] = {}
        if self.bows:
            self._ends = self._high[[0, -1]] if len(self.pairs) > 1 else np.array([(np.array(s.rest[j]) - self._first) @ self.up for j in self.bows])
            self.spine = {n: math.hypot(*s.bone(n)) for n in set(_up_from(s, self.bows[0])) ^ set(_up_from(s, self.bows[1]))}
        #: What else hangs from the body, and is no joint of its back: how much of each pair's way it goes.
        self._riders = {}
        if s.profile:
            back = {*s.chains.get(s.back, ())}.union(*(_up_from(s, n) for n in s.carriers))
            rides = [i for i, (_, what) in enumerate(self.names) if what in SIDES]
            self._riders = {n: self.weights([s.rest[n]])[0, rides].tolist() for n in s.order if s.parent[n] in s.carriers and n not in limbs and n not in back}

    @classmethod
    def of_figure(cls, of: Skeleton) -> "Trunk | None":
        """A figure's, if its body carries limbs so; None for one that lies along the ground, on four legs, whose shoulders go under its coat."""
        if not of.carries:
            return None
        out = cls(of)
        return None if abs(out.up[0]) > .7 else out

    def bowing(self) -> "Trunk":
        """The same with a value more, `("", "bow")`, how far its middle goes out."""
        out = copy.copy(self)
        out.names = (*self.names, ("", "bow"))
        return out

    @property
    def bowed(self) -> bool:
        return ("", "bow") in self.names

    def pressed(self, stretch: Mapping, m=X):
        """How much shorter its middle is than it was drawn, 0 where that is longer. What nobody has stretched counts as long as it is."""
        if not any(n in stretch for n in self.spine):
            return 0.0
        return m.maximum(1 - sum(long * stretch.get(n, 1.0) for n, long in self.spine.items()) / sum(self.spine.values()), 0.0)

    def _bent_between(self, on: list[str], limbs) -> tuple[str, str] | None:
        if len(on) > 1:
            return on[0], on[-1]
        s = self.of
        above = next((n for n in s.order if s.parent[n] == on[0] and n not in limbs), None)
        for low, high in ((s.parent[on[0]], on[0]), (on[0], above)):
            if low and high and (np.array(s.rest[high]) - s.rest[low]) @ self.up > .5 * next(iter(self.pairs.values())).wide:
                return low, high
        return None

    def _told(self, points) -> tuple[np.ndarray, np.ndarray]:
        """Of points: how high along the body, and how far across it from the line of its limbs' joints."""
        p = np.asarray(points, float).reshape(-1, 2) - self._first
        h = p @ self.up
        return h, p @ self.across - np.interp(h, self._high, self._at)

    def __len__(self) -> int:
        return len(self.names)

    def _along(self, h: np.ndarray) -> np.ndarray:
        """Each pair's share at heights along the body, a column each."""
        high, n = self._high, len(self._high)
        out = np.ones((len(h), n))
        for k in range(n - 1):
            u = _smooth((h - high[k]) / (high[k + 1] - high[k]))
            out[:, k] *= 1 - u
            out[:, k + 1] *= u
        if self._above:
            neck, *head = self._above
            left = COLLAR if head else 0.0
            out[:, -1] *= 1 - (1 - left) * _smooth((h - high[-1]) / (neck - high[-1])) - (left * _smooth((h - neck) / (head[0] - neck)) if head else 0.0)
        return out

    def weights(self, points) -> np.ndarray:
        """One row a point of the resting drawing, one column a value."""
        h, x = self._told(points)
        high, columns = self._along(h), []
        for k, (n, c) in enumerate(self.pairs.items()):
            if self.of.profile:
                columns.append(high[:, k] * _falls(np.abs(x) / (ROOM * c.wide), *SIDE))
                if (n, "wider") in self.names:
                    columns.append(high[:, k] * x)
                continue
            left, right = (1 - _falls(side * x / c.wide, *FACE) for side in (c.side, -c.side))
            columns += [high[:, k] * left, high[:, k] * right, high[:, k] * (1 - left - right)]
        if self.bowed:
            u = np.clip((h - self._ends[0]) / (self._ends[1] - self._ends[0]), 0, 1)
            columns.append((4 * u * (1 - u)) ** 2)
        return np.stack(columns, axis=1)

    def slopes(self, points) -> np.ndarray:
        p, e = np.asarray(points, float).reshape(-1, 2), 1e-6 * max(c.wide for c in self.pairs.values())
        return np.stack([(self.weights(p + d) - self.weights(p - d)) / (2 * e) for d in (np.array([e, 0.0]), np.array([0.0, e]))], axis=1)

    def taken(self, moves, out_by: Mapping[str, tuple], placed: Mapping, m=X, bow: tuple = (0.0, 0.0)) -> list[tuple]:
        """Its values in a pose, in the order of `names`: `out_by` how far each joint is out of its place, `bow` how far its middle is."""
        out = []
        for n, what in self.names:
            if what == "bow":
                out.append(bow)
                continue
            c, turned = self.pairs[n], placed[self.pairs[n].on].turn
            if what in SIDES:
                out.append(out_by.get(c.tops[SIDES.index(what)], (0.0, 0.0)))
                continue
            sine = _sin(self.of.twisted(moves, n), m)
            far = FRONT * sine * sine if what == "wider" else -DEEP * c.wide * sine
            x, y = (float(v) for v in self.across)
            cos, sin = _cos(turned, m), _sin(turned, m)
            out.append((far * (cos * x - sin * y), far * (sin * x + cos * y)))
        return out

    def riding(self, shifts: Mapping[str, tuple]) -> dict[str, tuple]:
        """How far what else hangs from the body, a knot or a tail, goes with its near side, of a body seen from the side; by how far the first
        joints of its limbs are shifted."""
        near = [shifts.get(c.tops[self.near or 0]) for c in self.pairs.values()]
        out = {}
        for n, share in self._riders.items():
            if of := [(w, v) for w, v in zip(share, near) if w and v is not None]:
                out[n] = tuple(sum(w * v[i] for w, v in of) for i in (0, 1))
        return out

    def poses(self) -> list[np.ndarray]:
        """Moves to measure a drawing's bend by: the body turned far either way, and a shoulder drawn up."""
        out = []
        for n, c in self.pairs.items():
            for way in ((.8, 0.0), (-.8, 0.0), (0.0, .5)):
                m = np.zeros((len(self), 2))
                for i, (of, what) in enumerate(self.names):
                    if of == n:
                        m[i] = np.array(way) * c.wide if what in SIDES else (FRONT * .6, 0.0) if what == "wider" else (DEEP * way[0] * c.wide, 0.0)
                out.append(m)
        if self.bowed:
            out += [np.eye(len(self))[-1][:, None] * (way * BOWS * (self._ends[1] - self._ends[0]) * self.across) for way in (1, -1)]
        return out


__all__ = ["Trunk"]
