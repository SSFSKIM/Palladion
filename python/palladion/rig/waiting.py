"""How a drawn figure stands that nobody tells anything (`P.Rig(..., answers=1)`): its weight on one leg, the hip over that one up and the shoulders the other way, the free foot a little ahead with its knee loose,
and never quite still. Now and then the weight goes to the other leg, with a small step. A minute of it is worked out once (`figures.standing`, `people.stirs`), and is a value of the time alone.

**There are ways to stand, as there are to walk**: `{"stands": "tired"}`, or several by how much, `{"stands": {"tired": .6}}` (`MANNERS`). Who works, or is told how a part of his body is to be, stands so and not as here;
his feet stay where they are meanwhile, for the minute stands still too."""

from __future__ import annotations

from collections.abc import Mapping
from typing import NamedTuple

from . import people
from .forces import ANSWERS

STANDS = "stands"
#: How much farther out than a solid figure's a free foot stands: a drawing that faces us shows nothing of how far it is ahead.
WIDER = 2.4


class Manner(NamedTuple):
    """A way of standing. Lengths in legs, turns in radians. What is of the weight is as it is on the left leg."""

    sinks: float = .006  #: how much lower the hips are
    ahead: float = .0  #: how far they are ahead of the feet
    leans: float = .0  #: how far the hips tip forward
    bows: float = .03  #: and the chest on them
    head: float = .0  #: and the head on that
    over: float = .85  #: how far the hips go over the foot that carries, of the way from the middle to it
    hip: float = .10  #: how much the hip on that side is up, as a tilt
    against: float = .18  #: how much the chest tilts back against that
    turns: float = .07  #: how much the free side is ahead
    apart: float = 1.0  #: how much of a free foot's way it takes
    stirs: float = 1.0  #: how much it stirs, by what people do


#: Ways to stand, by their names. The first is how one stands who is told none.
MANNERS = {
    "easy": Manner(),
    "stiff": Manner(sinks=0.0, bows=-.03, head=-.02, over=.06, hip=.006, against=.008, turns=0.0, apart=0.0, stirs=.35),
    "tired": Manner(sinks=.028, ahead=.022, leans=-.02, bows=.17, head=.20, over=1.1, hip=.14, against=.21, turns=.10, apart=1.2, stirs=.9),
    "eager": Manner(sinks=.014, ahead=.035, leans=.085, bows=.03, head=-.10, over=.45, hip=.05, against=.08, turns=.10, apart=1.3, stirs=1.9),
    "proud": Manner(sinks=0.0, ahead=.012, leans=-.02, bows=-.10, head=-.07, over=.9, hip=.11, against=.19, turns=.09, apart=1.3, stirs=.6),
    "shy": Manner(sinks=.012, leans=.015, bows=.12, head=.16, over=.6, hip=.07, against=.13, turns=-.12, apart=.35, stirs=1.2),
}


def told(v, number) -> dict:
    """The controls that a pose's `stands` says: how much of each way there is but of the first, which is what is left."""
    says = {v: 1.0} if isinstance(v, str) else v
    if not isinstance(says, Mapping) or not says:
        raise TypeError(f"{STANDS!r}: a pose says a way of standing, {_words()}, or several by how much, `{{'tired': .5}}`, not {v!r}")
    if odd := [k for k in says if k not in MANNERS]:
        raise KeyError(f"{STANDS!r}: a figure stands {_words()}, not {odd[0]!r}")
    return {(ANSWERS, (STANDS, k)): number(STANDS, says[k]) if k in says else 0.0 for k in list(MANNERS)[1:]}


def _words() -> str:
    *some, last = map(repr, MANNERS)
    return f"{', '.join(some)} or {last}"


def stands(t, seed: int, how: Mapping[str, object], half: float) -> tuple[dict, tuple, list]:
    """How it stands at `t`, a number or an expression: by `balance.WAYS`; how far its head is nodded and tilted to its left besides; and of each foot, the left one first, how far it is ahead, to its left and up, in legs.
    `how`: by how much it stands in which of `MANNERS`; `half`: how far a foot is from the middle, in legs."""
    from palladion.figures import standing

    its = standing.stands(t, seed, ("weight", *((s, k) for s in standing.SIDES for k in ("x", "y", "z"))))
    much = {"easy": 1.0 - sum(how.values()), **how} if how else {"easy": 1.0}
    of = lambda k: sum(a * getattr(MANNERS[n], k) for n, a in much.items())  # noqa: E731
    w, stir, apart = its["weight"], of("stirs"), of("apart")
    hips, chest, head = (people.stirs(t, seed, part) for part in ("hips", "chest", "head"))
    half = half + .5 * WIDER * apart * (its["left", "x"] - its["right", "x"])  # between the feet as they then stand
    ways = {
        "hips f": of("ahead") + stir * hips[1], "hips l": of("over") * half * w + stir * hips[0], "hips z": -of("sinks"),
        "hips yaw": of("turns") * w + stir * hips[2], "hips nod": of("leans") + stir * hips[3], "hips tilt": stir * hips[4] - of("hip") * w,
        "chest yaw": stir * chest[0] - .6 * of("turns") * w, "chest nod": of("bows") + stir * chest[1], "chest tilt": of("against") * w + stir * chest[2]}
    feet = [(-apart * its[s, "y"], WIDER * apart * its[s, "x"], apart * its[s, "z"]) for s in standing.SIDES]
    return ways, (of("head") + .6 * stir * head[1], .6 * stir * head[2] - .35 * of("against") * w), feet


__all__ = ["MANNERS", "Manner", "STANDS", "stands", "told"]
