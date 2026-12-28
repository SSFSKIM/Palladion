"""A hand or a foot that is told to be where its limb does not reach: it goes nearly straight towards it and stops, and no still says that this was not
meant. So an act says it, by the hand, the moment and how far off it is, and so it does of a part that is told to rest on what it doesn't come to (`against`).

**It is said of that moment**: what walks and other acts of the same play have done by then counts, and so do the edits beside them, or one who walks to a table would be told
at each place on it how far off it was before. What nobody can say of that moment, a thing that goes by an updater or by a figure of another kind, is looked at twice, with
all else as it is before the act's play and as it is after that (`Act._starts_here`, `Act._has_played`), and said where the hand falls short by both."""

from __future__ import annotations

import contextlib
import math
import warnings
from typing import Mapping, NamedTuple

import numpy as np

from palladion import expr as X

from .reads import _script, now

#: What a hand may be off by, as a share of its limb's length: one that comes to its last tenth slows down and is a little short by that alone
#: (`Reach.soft`), which nobody sees.
SEEN = .05
#: How long after its moment a hand is looked at again, in seconds: the joints that carry it come a little later.
LATER = .3


class ReachWarning(UserWarning):
    """A hand or a foot is told to be where it does not reach."""


class Short(NamedTuple):
    """How far a hand stops short in the scene's units, how long its limb is, and whether all is known that this goes by at that moment."""

    off: float
    long: float
    sure: bool = False


def misses(act, only: Mapping | None = None) -> dict:
    """How far each hand stops short of where a pose of `act` has it, `{(hand, second): Short}`, of those it can be seen of: all that goes on beside the act being as it is at that
    second, where the script has come to the act's play, and else as it is at this line. `only`: of these."""
    figure, out = getattr(act._rig, "_itself", None), {}
    s, moments = getattr(figure, "skeleton", None), sorted(act._poses)
    if s is None:
        return figure._short_of(act, only) if hasattr(figure, "_short_of") else out
    ways, looks = {**act._stay, **act._ways}, _Looks(act)
    for hand in dict.fromkeys(c[0] for p in act._poses.values() for c, v in p.items() if c[1] == "reach" and v and c[0] in s.rest):
        its = [t for t in moments if (hand, "reach") in act._poses[t]]
        for t in its:
            if act._poses[t][hand, "reach"] != 1 or only is not None and (hand, t) not in only:
                continue
            until = next((u for u in its if u > t), math.inf)
            if any(act._poses[u].get((hand, "grips")) for u in (t, until) if u in act._poses):
                continue  # where cloth is that is in the air or over something (`draped`) is known in no moment but its own
            off = min((looks.off(figure, hand, ways, u) for u in dict.fromkeys((t, min(t + LATER, .5 * (t + until))))), key=lambda o: o.off)
            if off.off > SEEN * off.long:
                out[hand, t] = off
    for name in dict.fromkeys(c[0] for p in act._poses.values() for c, v in p.items() if c[1] == "rests" and v == 1):
        for t in (t for t in moments if act._poses[t].get((name, "rests")) == 1 and (only is None or (name, t) in only)):
            far, long = figure._short_of(name, _instead(figure, ways, t) | act._beside(t))
            if far > SEEN * long:
                out[name, t] = Short(far, long)
    return out


def _instead(figure, ways: Mapping, t: float) -> dict:
    """What the figure's values are at a second of an act."""
    return {figure._said[k].node.read("value", 0).owner: float(w(np.array([t]))[0]) for k, w in ways.items() if k in figure._said}


class _Looks:
    """How all is at the seconds of an act, as far as anybody knows who comes to its play."""

    def __init__(self, act):
        self.act, others = act, act.__dict__.get("_others") or ()
        self.edits = [x for x in others if not hasattr(x, "_starts_here")]
        self.all_known = all(hasattr(x, "_values_at") or x in self.edits for x in others) and bool(others)

    def off(self, figure, hand: str, ways: Mapping, t: float) -> Short:
        """How far a hand is off at a second."""
        if not self.act.__dict__.get("_others"):
            return Short(*_far(figure, *_placed(figure, hand), _instead(figure, ways, t)))
        values = _placed(figure, hand)
        state, seconds, of = _script(), self.act._how["when"].seconds(t), _by_what(values[0])
        with state.meanwhile(seconds, {*of}) if self.edits else contextlib.nullcontext([]) as moves:
            got = _far(figure, *values, _instead(figure, ways, t) | self.act._beside(t))
        moved = {id(h.node) for h in state.with_updaters()} & {*of} or any(h == hand for h, _ in figure._on_held)  # or goes with another hand
        return Short(*got, self.all_known and "unknown" not in moves and not moved)


def _by_what(values) -> dict:
    """The nodes by which values go, by their ids: those that they read, what these read, and what they are in."""
    out, stack = {}, [e.owner.node for e in X.leaves(*(v for v in values if isinstance(v, X.Expr))) if e.op == X.Op.Read]
    while stack:
        if id(n := stack.pop()) not in out:
            out[id(n)] = n
            stack += [e.owner.node for _, es in n.authored_exprs() for e in X.leaves(*es) if e.op == X.Op.Read]
            stack += [n.parent] if n.parent is not None else []
    return out


def _placed(figure, hand: str) -> tuple:
    """What says where a hand is, where it is told to be, by how much and how large that is in the scene; and the length of its limb."""
    unsettled = figure._unsettled or bool(figure._on_held)  # who goes by whom among hands on one thing isn't all said yet
    figure._settle()
    s, (to, much) = figure.skeleton, figure._placing(hand)
    node, world = figure._places[hand].node, [figure.node.read_world(i) for i in (0, 1, 4, 5)]
    turn, part = node.read("angle"), figure._reaching(hand).get("part", (0.0, 0.0))
    c, d = X.cos(turn), X.sin(turn)
    if len(to) > 2:  # it is posed otherwise than it is seen
        part = figure._shown(hand) * part[0], part[1]
    at = [node.read("translation", i) + v for i, v in enumerate((c * part[0] - d * part[1], d * part[0] + c * part[1]))]
    figure._unsettled = unsettled
    end = hand if s.parent[hand] is not None else next((leg[-1] for leg in figure._legs()), next(j for j, up in s.parent.items() if up == hand))  # the hips, which the legs keep
    long = sum(math.hypot(*s.bone(j)) for j in (end, s.parent[end]) if s.parent[j] is not None)
    return [*at, *to[-2:], much, *world], long


def _far(figure, values, long: float, instead: Mapping) -> tuple[float, float]:
    """How far a hand is from where it is told to be, and the length of its limb, in the scene's units."""
    x, y, tx, ty, much, a, b, m, n = now(values, "where a hand is", instead=instead).tolist()
    dx, dy = tx - x, ty - y
    return much * math.hypot(a * dx + m * dy, b * dx + n * dy), long * math.sqrt(abs(a * n - b * m))


def warn(act, found: Mapping) -> None:
    from palladion.timeline.presence import _site

    who, says, its = act._rig._itself, [], None
    for (hand, t), (off, long, _) in found.items():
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
