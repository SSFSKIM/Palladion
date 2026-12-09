"""`ChangeSpeed`: a time remap of the animation it holds, computed at build (C3 V5; AD5).

Ported from `manim/animation/speedmodifier.py` of Manim CE 0.20.1 (MIT; the licences
beside this file). Manim's constructor reads `speedinfo`, a map from a node (a share of
the held animation's run time, in [0, 1]) to a speed factor there; the speed ramps
linearly between nodes, so the segment from node `n0` at speed `v0` to `n1` at `v1`
takes `(n1 - n0) · 2 / (v0 + v1)` of the held run time, and within it the held
animation's progress is a parabola of the new time (`speed_modifier`). A speed at 0
defaults to 1 and one at 1 to the last one given. The new run time is the sum of the
segments' times the held run time. The held animation's rate function is replaced by
the remap applied after `rate_func` (the held one's unless given), read at each frame
(so `set_rate_func` after construction counts, and an outer ChangeSpeed's remap, which
replaces an inner one's rate function, composes with the inner's): the held animation
asks it at its own progress, so a lag over its members, or a group's clock over its
members (`AnimationGroup.interpolate`), runs on remapped time.

Here the remap is a traced function of the rate function's value, piecewise as Manim's
`numpy.piecewise` is (a later segment wins at a shared bound, 0 outside every segment),
and the held animation is a copy of the author's with that rate function, compiled as
any animation is: its changes, at the ChangeSpeed's progress, over the ChangeSpeed's
interval. What changed:

- Manim mutates the animation it is given (its `rate_func`, and a `Wait`'s
  `interpolate`) and rebuilds a group with the group's type; here the held animation is
  a copy and the author's is left as written.
- `affects_speed_updaters` and `ChangeSpeed.add_updater` rescale the step of updaters
  that take one (`dt`) while a ChangeSpeed plays: Manim sets the class's `dt` to the
  remapped step at each frame and the wrapped updaters read it. A time-step updater is
  C3 AD13's step clip or stepped bake, which this base does not have: `add_updater`
  refuses, naming them, and the flag (Manim's default, True) is kept and steers nothing,
  since no updater here takes a step. Manim's assertion that only one such ChangeSpeed
  exists unplayed at a time (a class flag set by the constructor and cleared by
  `finish`) is about its frame loop, not the remap, and is not ported: animations are
  values here, built before any plays.
- Manim's other base keywords on a ChangeSpeed (`lag_ratio`, `remover`, `introducer`,
  `suspend_mobject_updating`, ...) reach nothing it plays, since it hands `begin`,
  `interpolate`, `finish` and the scene's set-up and clean-up to the held animation:
  the same here, where presence and suspension are the held animation's.
"""

from __future__ import annotations

from palladion import expr as X
from palladion.timeline.animation import Animation
from palladion.timeline.composition import AnimationGroup, Succession

from ._base import ManimAnimation


def _f_inv_1(init_speed, final_speed) -> float:
    """Manim's `f_inv_1`: the time a segment takes, per unit of its share."""
    if init_speed + final_speed == 0:
        raise ValueError(f"ChangeSpeed: a segment with speeds {init_speed} and {final_speed} never ends (the time it "
                         "takes is 2 / (v0 + v1), and Manim divides by zero): give a segment a positive speed sum")
    return 2 / (init_speed + final_speed)


def _segments(speedinfo: dict) -> tuple[dict, float, list[tuple]]:
    """Manim's constructor on `speedinfo`: the nodes with the two ends filled in, the time
    the held animation takes at run time 1 (`get_scaled_total_time`), and per segment
    `(curr_time, init_speed, final_speed, dur, prevnode)`, its bounds and function's
    constants, in Manim's arithmetic."""
    info = dict(speedinfo)  # Manim fills in the author's dict; here a copy
    if 0 not in info:
        info[0] = 1
    if 1 not in info:
        info[1] = sorted(info.items())[-1][1]
    info = dict(sorted(info.items()))
    pairs = list(info.items())[1:]
    total, prevnode, init_speed = 0, 0, info[0]
    for node, final_speed in pairs:
        dur = node - prevnode
        total += dur * _f_inv_1(init_speed, final_speed)
        prevnode, init_speed = node, final_speed
    out = []
    prevnode, init_speed, curr_time = 0, info[0], 0
    for node, final_speed in pairs:
        dur = node - prevnode
        out.append((curr_time, init_speed, final_speed, dur, prevnode))
        curr_time += _f_inv_1(init_speed, final_speed) * dur
        prevnode, init_speed = node, final_speed
    return info, total, out


def _remap(rate_func, total: float, segments: list[tuple]):
    """The held animation's rate function: Manim's `func`, the segment of `rate_func(t)`
    by `numpy.piecewise` (the last segment whose bounds hold it, else 0) and its
    parabola. Traced where `t` is an expression, numbers where it is a number."""

    def function(t, curr_time, init_speed, final_speed, dur, prevnode):
        x = (total * t - curr_time) / dur
        modified = (final_speed**2 - init_speed**2) * (x * x) / 4 + init_speed * x  # Manim's `speed_modifier`
        return modified * dur + prevnode

    def remapped(t):
        x = rate_func(t)
        out = 0.0
        for seg in segments:
            curr_time, init_speed, final_speed, dur, _ = seg
            lower = curr_time / total
            upper = (curr_time + _f_inv_1(init_speed, final_speed) * dur) / total
            if isinstance(x, X.Expr):
                out = X.where((x >= lower) & (x <= upper), function(x, *seg), out)
            elif lower <= x <= upper:
                out = function(x, *seg)
        return out

    remapped.__name__ = f"change_speed({getattr(rate_func, '__name__', 'rate_func')})"
    return remapped


def _intervals_of_its_own(anim) -> bool:
    """Whether the compile gives `anim` intervals of its own (a Succession, at any depth
    of lagged groups), which no leaf's changes can hold."""
    return isinstance(anim, Succession) or (isinstance(anim, AnimationGroup) and bool(anim._successions()))


class ChangeSpeed(ManimAnimation):
    """Plays `anim` with its speed changed: `speedinfo` maps shares of its run time to
    speed factors (Manim's arguments; the module's docstring)."""

    def __init__(self, anim, speedinfo: dict, rate_func=None, affects_speed_updaters: bool = True, *,
                 lag_ratio: float = 0.0, reverse_rate_function: bool = False, name: str | None = None,
                 remover: bool = False, suspend_mobject_updating: bool = True, introducer: bool = False,
                 key: str | None = None):
        if not isinstance(anim, Animation):
            raise TypeError(f"ChangeSpeed holds an animation, not {type(anim).__name__}")
        if anim._at is not None or anim._until is not None:
            raise ValueError(f"{type(anim).__name__} is held by a ChangeSpeed, which places it: anchor the ChangeSpeed")
        if anim.length[0] != "fixed":
            raise ValueError(f"ChangeSpeed: {type(anim).__name__}'s run_time is elastic, and a ChangeSpeed's run time "
                             "is the held animation's scaled: give it a fixed run_time")
        if _intervals_of_its_own(anim):
            raise NotImplementedError(
                f"ChangeSpeed({type(anim).__name__}(...), ...) is not available: a Succession (here or among its "
                "members) makes intervals of its own, which the compile builds from the item's type, so a "
                "ChangeSpeed, one leaf, cannot give it the remapped clock (the kernel would need an item to stand for the group it "
                "holds, with that group's rate function replaced); change the speed of each member instead")
        if not anim._groupable():
            raise TypeError(f"ChangeSpeed cannot hold {type(anim).__name__}: its motion is not a value of its progress "
                            "(a spring, a layout pose), so its time cannot be remapped")
        self.speedinfo, total, segments = _segments(speedinfo)
        self.affects_speed_updaters = affects_speed_updaters
        held = anim.copy()
        self.anim = held
        self.scaled_total_time, self._segments = total, segments
        super().__init__(*held.mobjects, run_time=total * held.run_time,
                         rate_func=held.rate_func if rate_func is None else rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        self._bind()
        # Manim's own flags reach nothing it plays (the module's docstring): the compile
        # asks `subjects()` what is suspended, which is the held animation's answer.
        self.suspend_mobject_updating = True

    def _bind(self) -> None:
        """The held animation's rate function: the remap of this ChangeSpeed's `rate_func`
        as it stands now. Manim's `func` reads `self.rate_func` at each frame, so a
        `set_rate_func` after construction, or an outer ChangeSpeed replacing this one's
        rate function, reaches the motion: bound again whenever the changes are asked."""
        self.anim.rate_func = _remap(self.rate_func, self.scaled_total_time, self._segments)

    def get_scaled_total_time(self) -> float:
        """The time the held animation takes under the assumption that its run time is 1."""
        return self.scaled_total_time

    @classmethod
    def add_updater(cls, mobject, update_function, index=None, call_updater: bool = False):
        raise NotImplementedError(
            "ChangeSpeed.add_updater attaches an updater that takes a time step (`dt`), which a playing ChangeSpeed "
            "rescales (affects_speed_updaters): an updater that steps is C3 AD13's step clip or stepped bake, which "
            "this build does not have yet. An updater that does not take `dt` is a value that follows what it reads: "
            "write it as an expression (`mob.always.<method>(...)`, `other.live`)")

    # The held animation is part of the timeline's tree (`animations`), so the hand-over
    # settles, takes and prepares it as it does every item.
    @property
    def animations(self) -> list:
        return [self.anim]

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new.anim = self.anim._copy_tree(made)
        new._bind()
        return new

    # -- presence and suspension: the held animation's -----------------------------------
    def introduces(self):
        return self.anim.introduces()

    def introduces_at_end(self):
        return self.anim.introduces_at_end()

    def removes(self):
        return self.anim.removes()

    def places(self):
        return self.anim.places()

    def subjects(self):
        # Goes when the kernel answers "the nodes this item suspends" for any item.
        return _suspended(self.anim)

    def _handles(self) -> list:
        return self.anim._handles()

    def _groupable(self) -> bool:
        return self.anim._groupable()

    def changes(self):
        self._bind()
        return self.anim.changes()


def _suspended(anim) -> list:
    """The nodes whose followed properties `anim` suspends while it plays, as the compile
    asks of an item it plays (`Compiler.frozen`, `timeline/compile.py`): its subjects'
    families when it suspends updating; a lagged group's whole group, or with `group=`
    the given group and each member's own; with suspension off, its members' own."""
    from palladion.mobject.handle import family_nodes

    if isinstance(anim, AnimationGroup):
        own = [n for a in anim.animations for n in _suspended(a)]
        if not anim.suspend_mobject_updating:
            return own
        if anim.group is not None:
            return own + family_nodes([anim.group], type(anim).__name__)
        return family_nodes(_members(anim), type(anim).__name__)
    return list(anim.subjects()) if anim.suspend_mobject_updating else []


def _members(g) -> list:
    out = []
    for a in g.animations:
        out.extend(_members(a) if isinstance(a, AnimationGroup) else a.mobjects)
    return out


__all__ = ["ChangeSpeed"]
