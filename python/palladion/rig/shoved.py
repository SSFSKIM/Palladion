"""A thing that goes along with the part of a figure that is against it: `{"back": {"against": crate, "moves": True}}`.

**He goes as his poses and his steps have him, and the thing goes before him.** How far he leans to it when he has come to it is kept: whatever his body does from there toward the thing takes
that along, and what it does away from it leaves it where it is. So nothing goes in a circle: how far it has gone follows from how the figure would stand by itself, and how the figure stands
from where the thing then is.

What is told of the thing itself, its place, its turn and what the author animates, stays; it lies in a group put round it when the timeline is compiled, as what a hand holds does
(`holding.place`). How far that has gone is worked out frame by frame over the film (`Stepped`), and for a line of the script from the acts that it has come past (`Shoved.passes`)."""

from __future__ import annotations

import math
import weakref
from typing import Mapping, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Group
from palladion.mobject import membership
from palladion.mobject.tracker import ValueTracker
from palladion.timeline.animation import _walk
from palladion.timeline.stepped import Stepped

from . import holding
from .reads import Pair, _script, both, now

#: How often in a second an act is looked at for the lines of the script that come after it.
RATE = 24
#: From which share on a part is there and the thing goes along.
THERE = .999
#: The things that somebody shoves.
_ALL: weakref.WeakSet = weakref.WeakSet()


class _Pusher:
    """A part that takes the thing along: how deep it is in it by its poses alone, in the scene, and whether it is there; and how deep it was when it came, with whether it was there a frame ago."""

    def __init__(self):
        self.way = 0.0, 0.0  # which way it goes before that part
        self.deep = self.there = 0.0
        self.gap = Pair(0.0, 0.0)
        self.stood = None  # the same for the lines of the script; None while it isn't there


class Shoved:
    """What is known of a thing that somebody shoves at some time of the film; for `membership` and the compile what `holding.Held` is of a thing that a hand holds."""

    hands = True

    def __init__(self, thing):
        self.thing = weakref.ref(thing)
        self.node = Group(type_name="Shoved")
        setattr(self.node, "_moves_with", self)
        self.pushers: dict[tuple, _Pusher] = {}
        self.gone, self._far, self.bare = Pair(0.0, 0.0), (0.0, 0.0), False
        state = _script()
        self.of = None if state is None else weakref.ref(state)  # None: from before the first play
        over = [] if state is None else state._taken[:-1] if state._acting[0] else state._taken
        self.before = frozenset(id(x) for play in over for x in _walk(play))
        self._stepped = Stepped(self._steps)
        self.gone.node._stepped = self._stepped
        self.gone.node._says_now = self.far_now
        _ALL.add(self)

    def by(self, figure, part, way: Sequence[float], deep, there) -> None:
        """A part of a figure on a side of it takes it along, `way` by way, by as much as it goes `deep`er than it was when it came to be `there`."""
        p = self.pushers.setdefault((id(figure), part), _Pusher())
        p.way, p.deep, p.there = tuple(map(float, way)), deep, there
        p.gap.node._stepped = self._stepped

    def _together(self, goes: Mapping["_Pusher", object], most) -> tuple:
        """How far it goes over the paper before parts that each take it so far: those on one side of it together as far as the one that takes it farthest, and none back."""
        ways: dict = {}
        for p, far in goes.items():
            ways.setdefault(tuple(round(v, 6) for v in p.way), []).append((p, far))
        x = y = 0.0
        for them in ways.values():
            far = 0.0
            for _, v in them:
                far = most(far, v)
            x, y = x + them[0][0].way[0] * far, y + them[0][0].way[1] * far
        return x, y

    def _steps(self, dt: float) -> list:
        goes, out = {}, []
        for p in self.pushers.values():
            on, gap = X.where(X.lift(p.there) > THERE, 1.0, 0.0), p.gap.node
            stays = (on > .5) & (gap.read("value", 1) > .5)
            goes[p] = X.where(stays, p.deep - gap.read("value", 0), 0.0)
            out.append((gap, lambda n, p=p, on=on, stays=stays: (X.where(stays, n.value[0], p.deep), on)))
        x, y = self._together(goes, X.maximum)
        return [(self.gone.node, lambda n: (n.value[0] + x, n.value[1] + y)), *out]

    # -- for the lines of the script -----------------------------------------------------------------------------------------
    def far_now(self) -> tuple[float, float]:
        """How far it has gone over the paper at this line of the script."""
        return self._far if self.bare else self._goes(self._stand({}))

    def _goes(self, them: Sequence[tuple]) -> tuple[float, float]:
        x, y = self._together({p: d - p.stood for p, d, there in them if there and p.stood is not None}, max)
        return self._far[0] + x, self._far[1] + y

    def _stand(self, instead: Mapping) -> list[tuple]:
        """Each part of a figure that takes it along, how deep it is where the thing was left last, and whether it is there."""
        was, self.bare = self.bare, True
        try:
            them = [p for p in self.pushers.values()]
            what = f"how far {self.thing()!r} has gone"
            there = [bool(t > THERE) for t in now([p.there for p in them], what, instead=instead)] if them else []
            deep = iter(now([p.deep for p, on in zip(them, there) if on], what, instead=instead) if any(there) else ())  # which takes long, all of the figure's pose
            return [(p, float(next(deep)) if on else 0.0, on) for p, on in zip(them, there)]
        finally:
            self.bare = was

    def passes(self, stands: Sequence[Mapping]) -> None:
        """The script comes past an act, in which the figure's values were `stands` one after the other: numbers instead of those that hold at this line."""
        for instead in (*stands, {}):
            them = self._stand(instead)
            self._far = self._goes(them)
            for p, d, there in them:
                p.stood = (d if p.stood is None else p.stood) if there else None

    # -- where it is -------------------------------------------------------------------------------------------------------
    def lies(self) -> tuple:
        return (self.gone.node.read("value", 0), self.gone.node.read("value", 1), 0.0), (1.0, 0.0, 0.0, 0.0)

    def matrix_now(self) -> list:
        return [*np.eye(4)[:3].ravel().tolist(), *self.far_now(), 0.0, 1.0]

    def groups(self, groups: list) -> list:
        """Points of the thing's own surroundings as they are at this line of the script (`membership.to_scene`)."""
        from palladion.mobject.frame import Frame

        if not any(far := self.far_now()):
            return groups
        at = Group()
        at.translation = *far, 0.0
        return Frame(at).map_groups(groups)


def shoved(thing) -> Shoved:
    """From here on somebody may take the thing along."""
    thing = thing.__dict__.get("_real", thing)
    if (got := thing.__dict__.get("_lent")) is not None:
        if isinstance(got, Shoved) and got.thing() is thing:
            return got
        raise NotImplementedError(f"{thing!r}: a hand takes it somewhere in the script, or a part of it, and somebody shoves it: let only one of them move it")
    if membership.scene_affine(thing) is not None:
        raise NotImplementedError(f"{thing!r} is a part of what is moved as a whole, and can't be shoved out of that: have the part rest on the whole, or add this to the scene by itself")
    got = Shoved(thing)
    for h in thing.get_family():
        if membership.owner_of(h) is None or h is thing:
            for m in both(h):
                m.__dict__["_lent"] = got
            for n in both(h.node) if h.node is not None else ():
                setattr(n, "_lent", got)
    holding._ANY[0] = membership.HELD[0] = True
    return got


def trackers(compiler) -> list:
    """What says how far the things of a film have gone that somebody shoves."""
    if not membership.HELD[0]:
        return []
    them = [h.__dict__.get("_lent") for h in compiler.__dict__.get("_reached") or compiler._declaring_handles()]
    return [of.gone.node for of in dict.fromkeys(them) if isinstance(of, Shoved)]


def goes_by(state) -> None:
    """The script has come past a play: what somebody shoves has gone as far as that took it, whatever moved them or the thing."""
    for of in list(_ALL):
        if (of.of is None or of.of() is state) and of.thing() is not None:
            of.passes(())


def comes_past(act) -> None:
    """The script has come past an act: what its figure shoves has gone as far as that took it."""
    figure = act._rig._itself
    them = figure.__dict__.get("_shoves")
    if not them:
        return
    from .misses import instead

    times = np.linspace(0.0, act.seconds, max(math.ceil(act.seconds * RATE), 1) + 1)
    stands = [instead(figure, act._ways, float(t)) for t in times]
    for of in them.values():
        of.passes(stands)


__all__ = ["Shoved", "comes_past", "goes_by", "shoved", "trackers"]
