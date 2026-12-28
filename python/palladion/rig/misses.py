"""A hand or a foot that is told to be where its limb does not reach: it goes nearly straight towards it and stops, and no still says that this was not
meant. So an act says it, by the hand, the moment and how far off it is, and so it does of a part that is told to rest on what it doesn't come to (`against`).

What an act takes a hand to is known only as the film goes, for a cup may come nearer while the arm goes out. It is looked at twice, with all else as it is
before the act's play and as it is after that (`Act._starts_here`, `Act._has_played`), and said where the hand falls short by both."""

from __future__ import annotations

import math
import warnings
from typing import Mapping

import numpy as np

from palladion import expr as X

from .reads import now

#: What a hand may be off by, as a share of its limb's length: one that comes to its last tenth slows down and is a little short by that alone
#: (`Reach.soft`), which nobody sees.
SEEN = .05
#: How long after its moment a hand is looked at again, in seconds: the joints that carry it come a little later.
LATER = .3


class ReachWarning(UserWarning):
    """A hand or a foot is told to be where it does not reach."""


def misses(act, only: Mapping | None = None) -> dict:
    """How far each hand stops short of where a pose of `act` has it, all else being as it is at this line of the script: `{(hand, second): (how far, how
    long its limb is)}` in the scene's units, for those it can be seen of. `only`: of these."""
    figure, out = getattr(act._rig, "_itself", None), {}
    s, moments = getattr(figure, "skeleton", None), sorted(act._poses)
    if s is None:
        return out
    ways = {**act._stay, **act._ways}
    for hand in dict.fromkeys(c[0] for p in act._poses.values() for c, v in p.items() if c[1] == "reach" and v and c[0] in s.rest):
        its = [t for t in moments if (hand, "reach") in act._poses[t]]
        for t in its:
            if act._poses[t][hand, "reach"] != 1 or only is not None and (hand, t) not in only:
                continue
            until = next((u for u in its if u > t), math.inf)
            if any(act._poses[u].get((hand, "grips")) for u in (t, until) if u in act._poses):
                continue  # where cloth is that is in the air or over something (`draped`) is known in no moment but its own
            off = min((_off(figure, hand, ways, u) for u in dict.fromkeys((t, min(t + LATER, .5 * (t + until))))), key=lambda o: o[0])
            if off[0] > SEEN * off[1]:
                out[hand, t] = off
    for name in dict.fromkeys(c[0] for p in act._poses.values() for c, v in p.items() if c[1] == "rests" and v == 1):
        for t in (t for t in moments if act._poses[t].get((name, "rests")) == 1 and (only is None or (name, t) in only)):
            far, long = figure._short_of(name, _instead(figure, ways, t))
            if far > SEEN * long:
                out[name, t] = far, long
    return out


def _instead(figure, ways: Mapping, t: float) -> dict:
    """What the figure's values are at a second of an act."""
    return {figure._said[k].node.read("value", 0).owner: float(w(np.array([t]))[0]) for k, w in ways.items() if k in figure._said}


def _off(figure, hand: str, ways: Mapping, t: float) -> tuple[float, float]:
    """How far a hand then is from where it is told to be, and the length of its limb."""
    unsettled = figure._unsettled or bool(figure._on_held)  # who goes by whom among hands on one thing isn't all said yet
    figure._settle()
    s, (to, much) = figure.skeleton, figure._placing(hand)
    node, world = figure._places[hand].node, [figure.node.read_world(i) for i in (0, 1, 4, 5)]
    turn, part = node.read("angle"), figure._reaching(hand).get("part", (0.0, 0.0))
    c, d = X.cos(turn), X.sin(turn)
    if len(to) > 2:  # it is posed otherwise than it is seen
        part = figure._aspect(hand) * part[0], part[1]
    at = [node.read("translation", i) + v for i, v in enumerate((c * part[0] - d * part[1], d * part[0] + c * part[1]))]
    x, y, tx, ty, much, a, b, m, n = now([*at, *to[-2:], much, *world], "where a hand is", instead=_instead(figure, ways, t)).tolist()
    figure._unsettled = unsettled
    end = hand if s.parent[hand] is not None else next((leg[-1] for leg in figure._legs()), next(j for j, up in s.parent.items() if up == hand))  # the hips, which the legs keep
    long = sum(math.hypot(*s.bone(j)) for j in (end, s.parent[end]) if s.parent[j] is not None)
    dx, dy = tx - x, ty - y
    return much * math.hypot(a * dx + m * dy, b * dx + n * dy), long * math.sqrt(abs(a * n - b * m))


def warn(act, found: Mapping) -> None:
    from palladion.timeline.presence import _site

    who, says, its = act._rig._itself, [], None
    for (hand, t), (off, long) in found.items():
        if act._poses[t].get((hand, "rests")) == 1:
            says.append(f"{hand!r} at {t:g} s stops {off:.2g} short of what it is against ({off / long:.0%} of its legs): from so far it doesn't lean there")
        else:
            its = its or hand
            says.append(f"{hand!r} at {t:g} s stops {off:.2g} short of its place ({off / long:.0%} of its limb)")
    if says:
        warnings.warn_explicit(ReachWarning(
            f"{who!r}: {'; '.join(says)}. Take the figure nearer, lean it or shift its hips" + (f", or have the thing go by the hand, `figure[{its!r}].live.get_center()`" if its else "")),
            ReachWarning, *_site(act))


__all__ = ["ReachWarning", "misses", "warn"]
