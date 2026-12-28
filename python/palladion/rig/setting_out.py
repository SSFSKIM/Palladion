"""When what a pose of an act moves sets out, where nobody says it: **a thing stands still until it has to go**, and is there on the pose's moment.

What moves all the time between two poses says nothing: the eye is drawn to what sets out. So a limb leaves the sooner the farther its end has to go, all of it
at once and its joints one after another as they come; what carries limbs takes longer, for it has weight; a drawing that takes another's place does
so at the moment, and two that blend do it shortly before. The numbers are those of solid figures.

A slow change is said as such: a pair of when it begins and when it is there, `{(3.6, 5): {...}}`, or `within=`.

**That is of a figure**, one rig that has limbs and the body that carries them. A part by itself, an arm on a rig of its own, a head on one joint, a row of drawings,
is one of several that other acts move, at times that it doesn't know: it goes from pose to pose all the time, so that they stay together."""

from __future__ import annotations

import math
from typing import Callable, Mapping

from .places import is_place, is_rest
from .skeleton import SIDES, Skeleton

#: A limb takes so many seconds, and so many more for each radian, or length of the limb, that its end goes: no more than `MOST` of them count.
LIMB, FARTHER, MOST = .32, .38, 2.0
#: What a joint's turn counts at least, of one at the limb's root: a hand that turns takes its end nowhere.
LEAST = .4
#: What limbs hang from, what the whole figure hangs from, and all else that a pose moves.
BODY, WHOLE, OTHER = .75, .85, .60
#: A drawing that blends into another.
BLENDS = .25


class _ByHowFar:
    def __repr__(self) -> str:
        return "by how far it goes"


#: For `within=`: as long as it takes by how far it goes.
BY_HOW_FAR = _ByHowFar()


def takes(of: Skeleton, keys: Mapping[float, Mapping], start: Mapping, at_rest: Callable, about: Mapping[str, tuple]) -> Callable:
    """How long a control takes to its pose at a moment, `(control, seconds)`; `about`: where the shoulder of a hand is that goes to places."""
    chain = {j: c for c, js in of.own.items() for j in js}
    pairs, limbs = [c for c in of.chains if c.startswith(SIDES)], of.limbs()  # the back carries the limbs of a figure that has some, and not a scarf
    carries = {j for c in pairs if (top := next((j for j in of.own[c] if of.parent[j] is not None), None)) for j in _up(of, of.parent[top]) if chain.get(j) != c and j not in limbs}
    bones = {c: [math.hypot(*of.bone(j)) if of.parent[j] is not None else 0.0 for j in js] for c, js in of.own.items()}
    size = {c: sum(b) or 1.0 for c, b in bones.items()}
    lever = {j: max(sum(b[i + 1:]) / (sum(b[1:]) or 1.0), LEAST) for c, b in bones.items() for i, j in enumerate(of.own[c])}
    far, was = {}, dict(start)
    for t in sorted(keys):
        goes, moved = keys[t], {}
        for c, v in goes.items():
            if t and (d := abs(v - was.get(c, at_rest(c)))) > 1e-9:
                moved[c] = d
            was[c] = v
        turns: dict[str, float] = {}  # how far a limb's joints take its end between them
        for (name, what), d in moved.items():
            if name not in chain or name in carries or is_rest(what):
                continue
            if is_place(what):
                x, y = (moved.get((name, k), 0.0) for k in ("at x", "at y"))
                long = max((math.dist((was[name, "at x"], was[name, "at y"]), about[name]) for _ in "x" if name in about and (name, "at x") in was), default=0.0)
                d = math.hypot(x, y) / long if what in ("at x", "at y") and long else 1.0
            elif what in ("x", "y"):
                d /= size[chain[name]]
            elif what in ("turn", "swing"):
                d = turns[chain[name]] = turns.get(chain[name], 0.0) + d * lever[name]
            far[t, chain[name]] = max(far.get((t, chain[name]), 0.0), d)

    def long(c, t: float) -> float:
        name = c[0]
        if is_rest(c[1]):  # the body takes it there
            return BODY
        if name not in chain or c[1] == "view":  # all that turns to another side takes one time, so that a foot that is turned back by as much as the figure turns stands
            return OTHER
        if name in carries or of.parent[name] is None:
            return WHOLE if of.parent[name] is None else BODY
        if any(chain[j] == chain[name] for j in carries):  # what ends the back: a neck, a head
            return OTHER
        return LIMB + FARTHER * min(far.get((t, chain[name]), 0.0), MOST)

    return long


def _up(of: Skeleton, joint: str):
    while joint is not None:
        yield joint
        joint = of.parent[joint]


__all__ = ["BLENDS", "BY_HOW_FAR", "OTHER", "takes"]
