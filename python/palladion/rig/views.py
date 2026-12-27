"""A figure drawn from several sides, that turns.

**It is posed and walks in the plane in which it was drawn from the side**, whichever side it is seen from: what a pose, a walk and the ground under its
feet say, they say there. Each joint has besides a place aside of that plane, to its left or its right, and that is what its drawings from
other sides tell (`Views.across`). So at any turn a joint is seen where it is: `forward * sin(turn) + across * cos(turn)`, and a leg that swings forward
comes toward us and is shorter.

**In the pose in which it was drawn it is seen as it was drawn**: where a drawing from another side has a joint a little elsewhere than that
says, which every drawn one has, the joint goes there as far as the figure is turned that way (`Stance.out`).

A turn is told as a head's: 0 at us, 1.57 to positive x, -1.57 the other way."""

from __future__ import annotations

import math
from typing import Mapping, Sequence

from .skeleton import SIDES, Skeleton
from .stances import Stance

#: The floor is seen a little from above: how far down on the paper that is what is so much nearer to us, as a share of it.
DOWN = .12
#: Up to which sine of its turn a figure faces us, so that both of its arms are before it as the nearer one is from the side.
FACES = .35


class Views:
    """Where the joints of a figure are in depth. `own`: from where it was drawn first; `across`: how far each joint is to its left."""

    def __init__(self, s: Skeleton):
        if not s.profile:
            raise ValueError("turn=: a figure that turns is made of its drawing from the side, `profile=\"right\"` or \"left\", since what it does it does in that plane; "
                             "give the drawings from the other sides with `drawn(..., turn=...)`")
        self.s, self.own = s, s.profile * math.pi / 2
        self.across = dict.fromkeys(s.rest, 0.0)
        self.said: dict[str, tuple[float, dict]] = {}
        self.good: dict[str, float | None] = {}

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


__all__ = ["DOWN", "Views"]
