"""How a figure stands: its weight on one leg, its body in balance, never quite still.

A drawn figure that stands with both legs alike looks like a doll. Here the hip over the leg that carries is up and the other
one hangs, the shoulders tilt against the hips, the free knee is loose and its foot a little out: one gesture, `Stance`, which a
`walk.Walk` begins from and ends in with its last step, so that no foot slides into it.

`balance` is what the rest of the body does about its arms. An arm that is raised takes the weight to its side, so chest and
hips go to the other; put on a spring, a wave runs through the whole body, a little late."""

from __future__ import annotations

import math
from dataclasses import dataclass, replace
from typing import Mapping

from palladion import expr as X

from .skeleton import SIDES, Placed, Skeleton


@dataclass(frozen=True)
class Stance:
    """A way of standing. `weight`: the leg that carries, "left" or "right". Lengths are shares of the leg's, angles radians."""

    weight: str = "right"
    apart: float = .17  #: how far the free foot stands out, ahead of a figure seen from the side
    over: float = .55  #: how far the hips go over the foot that carries, of the way there from the middle
    tilt: float = .035  #: how much lower the free hip hangs, and the shoulder over the leg that carries
    sway: float = .05  #: the back's bend between the two tilts
    arms: float = .10  #: how far the arms hang from the body, one before it and one behind on a figure seen from the side
    elbow: float = .16  #: the bend in the elbows
    head: float = .04  #: the head's tilt to the free side

    def __post_init__(self):
        if self.weight not in SIDES:
            raise ValueError(f"weight: a figure stands on its left leg or its right one, not {self.weight!r}")

    def but(self, **changes) -> "Stance":
        return replace(self, **changes)

    @property
    def other(self) -> "Stance":
        """The same with the weight on the other leg."""
        return replace(self, weight=SIDES[self.weight == "left"])


EASY = Stance()


def balance(of: Skeleton, joints: Mapping[str, Placed], arms, *, much: float = 1.0, m=X):
    """How far the arms in this pose have taken the weight to the right, as an angle for the back to lean against: 0 as the
    figure was drawn, about .1 for one arm stretched out. `arms`: the two chains' names."""
    leaned = 0.0
    for c in arms:
        first, *_, elbow, hand = of.chains[c][-3:] if len(of.chains[c]) > 3 else (of.chains[c][-3], *of.chains[c][-2:])
        long = sum(math.hypot(*of.bone(j)) for j in (elbow, hand))
        out = .5 * (joints[elbow].x + joints[hand].x) - joints[first].x
        drawn = .5 * (of.rest[elbow][0] + of.rest[hand][0]) - of.rest[first][0]
        leaned = leaned + (out - drawn) / long
    return much * .13 * leaned
