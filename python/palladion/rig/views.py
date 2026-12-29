"""A figure drawn from several sides, that turns.

**It is posed and walks in the plane in which it was drawn from the side**, whichever side it is seen from: what a pose, a walk and the ground under its
feet say, they say there. Each joint has besides a place aside of that plane, to its left or its right, and that is what its drawings from
other sides tell (`Views.across`). So at any turn a joint is seen where it is: `forward * sin(turn) + across * cos(turn)`, and a leg that swings forward
comes toward us and is shorter.

**In the pose in which it was drawn it is seen as it was drawn**: where a drawing from another side has a joint a little elsewhere than that
says, which every drawn one has, the joint goes there as far as the figure is turned that way (`Stance.out`).

**Its other half is a mirror picture** (`Views.across_from`), where nobody has drawn it: the picture of the side across, whose left limb is the right one there. Of two limbs the nearer one is
drawn a little before or behind the other, and is so from the other side too; only hands and feet stay where they are, for they are on things (`Views.mirrored`).

**A part of it may be turned farther than the whole** (`Views.frame`): the hips, the chest, each foot, each by a number of its own, that is added to the
figure's. What a part carries goes with it, and what lies between the hips and the chest goes between.

A turn is told as a head's: 0 at us, 1.57 to positive x, -1.57 the other way."""

from __future__ import annotations

import math
from dataclasses import replace
from typing import Mapping, Sequence

from .skeleton import SIDES, Skeleton
from .stances import Stance

#: The floor is seen a little from above: how far down on the paper that is what is so much nearer to us, as a share of it.
DOWN = .12
#: Up to which sine of its turn a figure faces us, so that both of its arms are before it as the nearer one is from the side.
FACES = .35
#: How near a side has to be to being across from another to be its other half, in radians.
ACROSS = .45
#: What a side is called that is the mirror picture of another, after that; alone of the first drawing.
MIRRORED = "mirrored"
#: What a pose calls the turn of a part, after the joint: "chest turn".
OF = " turn"

#: By which parts' own turns something is turned besides the figure's, and by how much of each.
Frame = tuple[tuple[str, float], ...]


class Views:
    """Where the joints of a figure are in depth. `own`: from where it was drawn first; `across`: how far each joint is to its left."""

    def __init__(self, s: Skeleton, legs: Sequence[tuple[str, str, str]] = ()):
        if not s.profile:
            raise ValueError("turn=: a figure that turns is made of its drawing from the side, `profile=\"right\"` or \"left\", since what it does it does in that plane; "
                             "give the drawings from the other sides with `drawn(..., turn=...)`")
        self.s, self.own = s, s.profile * math.pi / 2
        self.across = dict.fromkeys(s.rest, 0.0)
        self.said: dict[str, tuple[float, dict]] = {}
        self.good: dict[str, float | None] = {}
        self.mirrors: dict[str, str | None] = {}  # the sides that nobody drew, and of which each is the mirror picture, None of the first drawing
        self.halved = False  # whether these have been made
        self.legs, self.feet = tuple(legs), tuple(leg[-1] for leg in legs)
        #: The joints whose part has a turn of its own: what carries the legs, what carries the arms, and each foot.
        self.parts: tuple[str, ...] = tuple(dict.fromkeys((s.root, *s.carriers, *self.feet)))
        self._frames: dict[str, Frame] = {}

    def frame(self, j: str) -> Frame:
        """By which parts what hangs from a joint is turned."""
        if j not in self._frames:
            s = self.s
            if j in self.parts:
                out = (j, 1.0),
            elif leg := next((leg for leg in self.legs if j == leg[1]), None):  # a knee, between its hip and its foot
                out = _mixed(self.frame(leg[0]), self.frame(leg[2]), .5)
            elif over := next((c for c in s.carriers if j in _up(s, c)), None):  # the back, on the way to what it carries
                out = self.between(self.part_of(j), over, s.rest[j])
            else:
                out = self.frame(s.parent[j])
            self._frames[j] = out
        return self._frames[j]

    def part_of(self, j: str) -> str:
        """The first joint with a turn of its own on the way from this one to what carries the figure."""
        return next(a for a in _up(self.s, j) if a in self.parts)

    def between(self, low: str, over: str, at: Sequence[float]) -> Frame:
        """By which parts what is at a place is turned that goes with these two joints, by how far along from the one to the other it is."""
        (x, y), (a, b) = self.s.rest[low], self.s.rest[over]
        long = (a - x) ** 2 + (b - y) ** 2
        return _mixed(self.frame(low), self.frame(over), min(max(((at[0] - x) * (a - x) + (at[1] - y) * (b - y)) / long, 0.0), 1.0) if long else 1.0)

    def forward(self, j: str) -> float:
        """How far before what carries the figure a joint is as it was drawn."""
        return self.s.profile * (self.s.rest[j][0] - self.s.rest[self.s.root][0])

    def tell(self, name: str, turn: float, places: Mapping[str, tuple], good: float | None = None) -> None:
        """Takes the places of another drawing, and finds anew how far aside each joint is, as all of them have it."""
        s = self.s
        if s.root not in places:
            raise ValueError(f"drawn({name!r}, turn=...): say where {s.root!r} is, what carries the figure, about which it turns")
        self.said[name], self.good[name] = (float(turn), dict(places)), good
        told: dict[str, float] = {}
        limbs = s.limbs()
        for j in s.rest:
            if j in limbs:
                seen = [(math.cos(a), at[j][0] - at[s.root][0] - self.forward(j) * math.sin(a)) for a, at in self.said.values() if j in at]
                if (whole := sum(c * c for c, _ in seen)) > .04:
                    told[j] = sum(c * x for c, x in seen) / whole
        for j in s.order:  # what is told of one side holds for both, and what isn't told is where the joint is that carries it
            other = next((b + j[len(a):] for a, b in (SIDES, SIDES[::-1]) if j.startswith(a + " ")), None)
            both = [v for v in (told.get(j), -told[other] if other in told else None) if v is not None]
            self.across[j] = sum(both) / len(both) if both else self.across[s.parent[j]] if s.parent[j] else 0.0

    def seen(self, j: str, turn: float) -> tuple[float, float]:
        """Where a joint of the figure as it was drawn is seen at a turn."""
        x, y = self.s.rest[j]
        return self.s.rest[self.s.root][0] + self.forward(j) * math.sin(turn) + self.across[j] * math.cos(turn), y

    def across_from(self, turn: float, among: Mapping[str | None, float]) -> str | None:
        """Which of the sides of `among`, by the turns at which they are seen, is across from one, `...` where none is."""
        far = {n: abs((a + turn + math.pi) % (2 * math.pi) - math.pi) for n, a in among.items()}
        near = min(far, key=far.get, default=...)
        return near if near is not ... and far[near] < ACROSS and abs(math.sin(turn)) > math.sin(ACROSS) else ...

    def sides(self) -> dict[str | None, float]:
        """All that the figure is drawn from, by the turn at which each is seen."""
        return {None: self.own} | {n: a for n, (a, _) in self.said.items()} | {n: -(self.own if of is None else self.said[of][0]) for n, of in self.mirrors.items()}

    def mirrored(self, name: str, marks: Mapping[str, tuple], own: Stance) -> tuple[Stance, Stance]:
        """The other half of one of the sides, which nobody drew: as its body is drawn, whose near shoulder is that of the other arm now, and as each limb is, whose drawing is its own turned over.
        `own`: how it stands in its first drawing."""
        s, of = self.s, self.mirrors[name]
        its, turn = own if of is None else self.stance(of, marks), self.sides()[name]
        middle, root = its.rest[s.root][0], s.rest[s.root][0]
        there = {**dict.fromkeys(s.rest), **dict.fromkeys(marks)}
        swap = {n: next((o for a, b in (SIDES, SIDES[::-1]) if n.startswith(a + " ") and (o := b + n[len(a):]) in there), n) for n in there}
        over = lambda p: (2 * middle - p[0], p[1])  # noqa: E731
        limbs = {j: 1 - min(k / 2, 1) for c, js in s.own.items() if c.startswith(SIDES) for k, j in enumerate(j for j in js if s.parent[j])}
        out, off_root = {}, 2 * its.out.get(s.root, (0.0, 0.0))[0]
        for j in s.order:
            x, y = its.out.get(swap[j], (0.0, 0.0))
            # How much farther forward the one of the two was drawn: so far the other is now, but for a hand and a foot.
            out[j] = off_root - x - (self.forward(swap[j]) - self.forward(j)) * math.sin(-turn) * limbs.get(j, 1), y
        off = {m: (-x, y) for m in marks for x, y in (its.off.get(swap[m], (0.0, 0.0)),)}
        body, limb = ({n: over(its.rest[of]) for n, of in names} for names in (swap.items(), zip(there, there)))
        flat = {n: s.rest.get(n) or marks[n][0] for n in there}
        first = Stance(name, body, dict.fromkeys(there, 0.0), frozenset(swap[n] for n in its.told) if of is not None else frozenset(there), None, its.good, off, turn, flat, out)
        return first, replace(first, rest=limb)

    def stance(self, name: str, marks: Mapping[str, tuple]) -> Stance:
        """One of the drawings from other sides."""
        s, (turn, at) = self.s, self.said[name]
        rest, out, off = {}, {}, {}
        for j in s.order:
            x, y = self.seen(j, turn)
            out[j] = (at[j][0] - x, at[j][1] - y) if j in at else out[s.parent[j]]
            rest[j] = x + out[j][0], y + out[j][1]
        home = lambda n: s.rest.get(n) or marks[n][0]  # a mark may be on another  # noqa: E731
        for m, ((mx, my), on) in marks.items():
            x = sum(share * (rest[n][0] + (mx - home(n)[0]) * s.profile * math.sin(turn)) for n, share in on.items())
            y = sum(share * (rest[n][1] + my - home(n)[1]) for n, share in on.items())
            off[m] = (at[m][0] - x, at[m][1] - y) if m in at else (0.0, 0.0)
            rest[m] = x + off[m][0], y + off[m][1]
        return Stance(name, rest, dict.fromkeys(rest, 0.0), frozenset(at), None, self.good[name], off, turn, {n: home(n) for n in rest}, out)

    def halfway(self, a: Stance, b: Stance, stands: Mapping[str, tuple], marks: Mapping[str, tuple]) -> dict[str, tuple[float, float]]:
        """Where the joints and marks are seen on the way from one stance to another, where they are at `stands` in the figure's own plane."""
        s, turn = self.s, (self.of(a) + self.of(b)) / 2
        both = lambda d, n: [sum(getattr(st, d).get(n, (0.0, 0.0))[i] for st in (a, b)) / 2 for i in (0, 1)]  # noqa: E731
        root, out = s.rest[s.root][0], {}
        for j in s.order:
            forward, (x, y) = s.profile * (stands[j][0] - root), both("out", j)
            out[j] = root + forward * math.sin(turn) + self.across[j] * math.cos(turn) + x, stands[j][1] - DOWN * (forward - self.forward(j)) * math.cos(turn) + y
        home = lambda n: s.rest.get(n) or marks[n][0]  # noqa: E731
        for m, ((mx, my), on) in marks.items():
            x, y = both("off", m)
            out[m] = (x + sum(share * (out[n][0] + (mx - home(n)[0]) * s.profile * math.sin(turn)) for n, share in on.items()),
                      y + sum(share * (out[n][1] + my - home(n)[1]) for n, share in on.items()))
        return out

    def of(self, st: Stance) -> float:
        return self.own if st.view is None else st.view

    def nearer(self, turn: float) -> Sequence[str]:
        """Which of a pair of limbs is before the body at a turn: the right one of a figure that goes to positive x, both of one that faces us."""
        left, right = SIDES
        aside = math.sin(turn)
        return (left, right) if abs(aside) <= FACES else (right,) if aside > 0 else (left,)


def _up(s: Skeleton, j: str | None):
    while j is not None:
        yield j
        j = s.parent[j]


def _mixed(a: Frame, b: Frame, share: float) -> Frame:
    out: dict[str, float] = {}
    for of, much in ((a, 1.0 - share), (b, share)):
        for part, v in of:
            out[part] = out.get(part, 0.0) + much * v
    return tuple(sorted((part, round(v, 6)) for part, v in out.items() if v > 1e-6))


__all__ = ["ACROSS", "DOWN", "MIRRORED", "Frame", "OF", "Views"]
