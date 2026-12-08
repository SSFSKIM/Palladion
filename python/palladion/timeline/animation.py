"""Animations as values, and the timeline's groups (C3 AD5; owner V3).

An animation does nothing until it is a leaf of the scene's timeline:
`scene.timeline = Sequential(...)`, where `Sequential` and `Parallel` nest and
`Sequential.add(...)` appends. A leaf or group takes `.at(point)`: a point is a
narration cue, another item's `.start` or `.end`, or seconds from the scene's start.

Length: `run_time=d` is fixed (whole frames when `d` is whole frames, else the window
of the frames either side of it); `run_time=(lo, hi)` is elastic and stretches to a
pinned successor (`hi=None` is unbounded). `Wait(d)` is a fixed hold, `Hold()` an
elastic one, and in a `Sequential` a child pinned with `.at` is preceded by an
implicit hold, so fixed content plays at its speed and then holds.

At V3's M1 these are thin: what the fixture vocabulary of AD12 needs. M3 builds the
base class and Manim's composition on them without changing these constructors.
"""

from __future__ import annotations

import copy as _copy
import math
from fractions import Fraction

from palladion.compat import idioms
from palladion.expr import call_site
from palladion.rate import linear, smooth


class TimePoint:
    """The start or end of a timeline item, to anchor another item to."""

    def __init__(self, item, which: str):
        self.item, self.which = item, which

    def __repr__(self) -> str:
        return f"{type(self.item).__name__}.{self.which}"


def _seconds(v, what: str):
    if isinstance(v, bool) or not isinstance(v, (int, float, Fraction)):
        raise TypeError(f"{what}: seconds, not {type(v).__name__}")
    if not math.isfinite(v) or v < 0:
        raise ValueError(f"{what}: a finite number of seconds >= 0, got {v!r}")
    return v


def _length(run_time, what: str):
    """("fixed", d) or ("elastic", lo, hi); hi is None when unbounded."""
    if isinstance(run_time, tuple):
        if len(run_time) != 2:
            raise ValueError(f"{what}: an elastic run_time is (lo, hi)")
        lo = _seconds(run_time[0], what)
        hi = None if run_time[1] is None or run_time[1] == math.inf else _seconds(run_time[1], what)
        if hi is not None and hi < lo:
            raise ValueError(f"{what}: run_time (lo, hi) needs lo <= hi, got {run_time!r}")
        return ("elastic", lo, hi)
    return ("fixed", _seconds(run_time, what))


class Item:
    """A node of the timeline tree: an animation, or a `Sequential` or `Parallel`."""

    def __init__(self):
        self._at = None
        self.site = call_site()

    def at(self, point):
        """Starts this item at `point`: a narration cue, another item's `.start` or
        `.end`, or seconds from the scene's start. Returns the item."""
        from palladion.narration.narration import NarrationCue

        if not isinstance(point, (TimePoint, NarrationCue)):
            _seconds(point, f"{type(self).__name__}.at")
        if isinstance(point, TimePoint) and point.item is self:
            raise ValueError(f"{type(self).__name__}.at: an item cannot be anchored to itself")
        self._at = point
        return self

    def copy(self):
        """Manim's `copy`: an item with the same values and an identity of its own (so it
        is a second place on the timeline), acting on the same handles. A group's items
        are copied with it; an anchor to an item inside the copied tree points to that
        item's copy, and one to an item outside stays."""
        made: dict[int, Item] = {}
        new = self._copy_tree(made)
        for it in made.values():
            at = it._at
            if isinstance(at, TimePoint) and id(at.item) in made:
                it._at = TimePoint(made[id(at.item)], at.which)
        return new

    def _copy_tree(self, made: dict):
        new = _copy.copy(self)
        made[id(self)] = new
        return new

    @property
    def start(self) -> TimePoint:
        return TimePoint(self, "start")

    @property
    def end(self) -> TimePoint:
        return TimePoint(self, "end")


class Animation(Item):
    """A leaf: a length, and what it does to its subjects over its interval."""

    # What a second off an elastic length's preferred (its lower bound) costs in the
    # solve, relative to other leaves.
    weight = 1.0

    def __init__(self, *mobjects, run_time=1.0, rate_func=smooth, key: str | None = None):
        # An author's subclass whose behaviour is a Manim per-frame hook (`interpolate_mobject`,
        # ...) and that writes no clips of its own: a function of progress here (MANIM_IDIOM).
        idioms.hook_in_use(self, "Animation", unless=lambda cls: cls.emit is not Animation.emit)
        super().__init__()
        self.mobjects = mobjects
        self.length = _length(run_time, f"{type(self).__name__}.run_time")
        self.rate_func = rate_func
        self.key = key

    def introduces(self):
        """The nodes this animation puts on screen at its start."""
        return ()

    def subjects(self):
        """The nodes this animation acts on: its subjects' families' (a collection's members')."""
        from palladion.mobject.handle import family_nodes

        return family_nodes(self.mobjects, type(self).__name__)

    def outermost_subjects(self):
        """The subjects no other subject holds (through settled node ancestry): what a clip
        of a property a node's subtree inherits (opacity) goes on, so a child selected
        beside its parent is not given the property twice. Placement walks geometry
        apart from this."""
        nodes = self.subjects()
        ids = {id(n) for n in nodes}

        def held(n) -> bool:
            p = n.parent
            while p is not None:
                if id(p) in ids:
                    return True
                p = p.parent
            return False

        return [n for n in nodes if not held(n)]

    def emit(self, compiler, interval) -> None:
        """Writes this animation's clips over `interval` (a core interval)."""


# Manim's per-frame and lifecycle methods of an animation raise MANIM_IDIOM (compat/).
idioms.install(Animation, "Animation")


class Wait(Animation):
    """Manim's fixed hold: nothing changes for `run_time` seconds."""

    def __init__(self, run_time=1.0, *, key: str | None = None):
        super().__init__(run_time=run_time, rate_func=linear, key=key)


class Hold(Animation):
    """An elastic hold: as long as its pinned successor needs, and free to be zero.
    It costs nothing, so elastic content beside it keeps its preferred length."""

    weight = 0.0

    def __init__(self, *, key: str | None = None):
        super().__init__(run_time=(0, None), rate_func=linear, key=key)


class _Group(Item):
    def __init__(self, *items):
        super().__init__()
        self.items: list[Item] = []
        self.add(*items)

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new.items = [it._copy_tree(made) for it in self.items]
        return new

    def add(self, *items):
        """Appends `items`; returns the group."""
        for it in items:
            if not isinstance(it, Item):
                raise TypeError(f"{type(self).__name__} holds animations, Sequential and Parallel, "
                                f"not {type(it).__name__}")
        self.items.extend(items)
        return self


class Sequential(_Group):
    """Runs its items back to back."""


class Parallel(_Group):
    """Starts its items together; it ends with the one of the latest preferred end."""


__all__ = ["Item", "Animation", "TimePoint", "Wait", "Hold", "Sequential", "Parallel"]
