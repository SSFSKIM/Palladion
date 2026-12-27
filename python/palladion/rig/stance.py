"""How a figure stands: its weight on one leg, its body in balance, never quite still.

A drawn figure that stands with both legs alike looks like a doll. Here the hip over the leg that carries is up and the other
one hangs, the shoulders tilt against the hips, the free knee is loose: one gesture, `Stance`, which a `walk.Walk` begins from and
ends in with its own steps, so that no foot slides into it.

`breathing` keeps a figure that does nothing alive. `answer` is what the rest of the body does about its arms: a raised arm
lifts its shoulder and takes the weight to its side, so the chest goes to the other; put on a spring, a wave runs through the
whole body, a little late."""

from __future__ import annotations

import math
from dataclasses import dataclass, replace
from typing import Callable, Mapping

from palladion import expr as X

from .skeleton import SIDES, Moves, Skeleton


@dataclass(frozen=True)
class Stance:
    """A way of standing. Lengths are shares of the leg's, angles radians. From the front the feet stand apart sidewards, from the
    side one ahead of the other."""

    weight: str | None = None  #: the leg that carries, "left" or "right"; None: the one a step has just brought it onto
    ahead: str | None = None  #: seen from the side, the foot that is ahead; None: the free one
    apart: float = .15  #: how much farther apart than drawn the feet stand
    over: float = .55  #: how far the hips go over the foot that carries, of the way there from the middle
    hip: float = .045  #: how much lower the free hip hangs
    tilt: float = .055  #: the shoulders' tilt against it
    sway: float = .05  #: the back's bend between the two
    arms: float = .09  #: how far the arms hang from the body; seen from the side, one before it and one behind
    elbow: float = .16  #: the bend in the elbows
    head: float = .04  #: the head's tilt to the free side

    def __post_init__(self):
        for n in ("weight", "ahead"):
            if getattr(self, n) not in (None, *SIDES):
                raise ValueError(f'{n}: a figure has a "left" leg and a "right" one, not {getattr(self, n)!r}')

    def but(self, **changes) -> "Stance":
        return replace(self, **changes)

    def on(self, leg: str) -> "Stance":
        """The same with the weight on this leg; the feet stay where they are if it was on the other one."""
        free = SIDES[self.weight == "left"] if self.weight else None
        return replace(self, weight=leg, ahead=self.ahead or free)


EASY = Stance()


def breathing(of: Skeleton, seconds, much=1.0, *, back: str, arms: tuple[str, ...] = (), every: float = 3.6, m=X) -> Moves:
    """A figure that stands breathes, once in `every` seconds, and its head is never quite still. `much`: how much of it there
    is, 0 to 1 or more."""
    spine = [j for j in of.find(back) if of.parent[j]]
    trunk = math.hypot(*of.bone(spine[0]))
    round_ = 2 * math.pi * seconds / every
    full = much * m.sin(round_ + .35 * m.sin(round_))  # in quicker than out
    out = Moves(stretch={spine[0]: 1.0 + .012 * full}, swing={spine[-1]: .006 * much * m.sin(.71 * round_ + 1.0)},
                turn={spine[-1]: .012 * much * m.sin(.43 * round_ + 2.0)}, shift={})
    for c in arms:
        top, mid, _ = of.limb(c)
        if top in of.own[c]:
            out.shift[top] = 0.0, .022 * trunk * full
        out.turn[mid] = -.02 * full
    return out


def filled(of: Skeleton, full, *, back: str, arms: tuple[str, ...] = ()) -> Moves:
    """The chest so `full`, in breaths (`breathing`), below 0 emptied: the shoulders go up with it, and the chin of a head that is seen from the side."""
    spine = [j for j in of.find(back) if of.parent[j]]
    trunk = math.hypot(*of.bone(spine[0]))
    tops = [(of.limb(c)[0], of.limb(c)[1], c) for c in arms]
    return Moves(stretch={spine[0]: 1.0 + .012 * full}, turn={mid: -.02 * full for _, mid, _ in tops} | ({spine[-1]: .022 * of.profile * full} if of.profile and len(spine) > 1 else {}),
                 shift={top: (0.0, .022 * trunk * full) for top, _, c in tops if top in of.own[c]})


def leaned(of: Skeleton, turn: Mapping[str, object], arms, m=X):
    """How far the arms in this pose have taken the weight to positive x, against the figure as drawn: about 1 for one arm
    stretched out from hanging, and 0 for two that mirror each other. `turn`: the joints' turns; `arms`: the chains' names."""
    total = 0.0
    for c in arms:
        top, mid, end = of.limb(c)
        (ax, ay), (bx, by), side = of.bone(mid), of.bone(end), of.side[end]
        a = side * turn.get(top, 0.0) if top in of.own[c] else 0.0
        b = a + side * turn.get(mid, 0.0)
        long = math.hypot(ax, ay) + math.hypot(bx, by)
        upper, fore = ((m.cos(v) - 1) * x - m.sin(v) * y for v, x, y in ((a, ax, ay), (b, bx, by)))
        total = total + (upper + .5 * fore) / (.75 * long)
    return total


def answer(of: Skeleton, turn: Mapping[str, object], *, back: str, arms, much: float = 1.0,
           late: Callable[[str, object], object] = lambda key, v: v, m=X) -> Moves:
    """What the body does about its arms: it leans against them, and turns its shoulders after them. `late(key, value)` gives the value as it
    follows on a spring: the chest goes first and the head after it."""
    spine = [j for j in of.find(back) if of.parent[j]]
    trunk = math.hypot(*of.bone(spine[0]))
    carrier, shift, twist, raised = None, {}, {}, 0.0
    for c in arms:
        top, mid, end = of.limb(c)
        if top in of.own[c]:
            carrier = of.parent[top]
            up = .5 * (1 - m.cos(turn.get(top, 0.0)))  # 0 hanging, 1 straight up
            shift[top] = 0.0, .16 * much * math.hypot(*of.bone(mid)) * up
            raised = raised + (of.profile or of.side[end]) * up  # it takes its side of the chest up with it
    lean = late("lean", much * (leaned(of, turn, arms, m) + .8 * raised))
    first = of.limb(next(iter(arms)))[0] if arms else None
    if of.profile and first in of.carries:  # seen from the side, an arm that goes out takes its shoulder along
        forward = {c: leaned(of, turn, (c,), m) * of.profile * (1 if c.startswith("left ") else -1) for c in arms}
        twist[first] = late("twist", .24 * much * sum(forward.values()))
    out = Moves(swing={spine[0]: .085 * lean}, turn={}, shift=shift, at=(-.05 * trunk * lean, 0.0), twist=twist)
    if carrier in spine:
        out.turn[carrier] = .05 * lean
    if len(spine) > 1:
        out.turn[spine[-1]] = out.turn.get(spine[-1], 0.0) - .10 * late("head", lean)
    return out
