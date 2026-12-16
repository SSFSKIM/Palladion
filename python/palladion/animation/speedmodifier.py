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
`numpy.piecewise` is (a later segment wins at a shared bound, 0 outside every segment).
A ChangeSpeed stands for the animation it holds (the kernel's wrapper protocol,
`Item._stands_for`): the compile plays a copy of the held animation in its place, with
its length and its rate function remapped (`_stand_in_rate`), so a group, a
`Succession` among them, runs its own clock on remapped time, and an outer ChangeSpeed's
remap composes with an inner one's. What changed:

- Manim mutates the animation it is given (its `rate_func`, and a `Wait`'s
  `interpolate`) and rebuilds a group with the group's type; here the held animation is
  a copy and the author's is left as written.
- `affects_speed_updaters` and `ChangeSpeed.add_updater` rescale the step of updaters
  that take one (`dt`) while a ChangeSpeed plays: Manim sets the class's `dt` to the
  remapped step at each frame and the wrapped updaters read it. An updater attached with
  `add_updater` steps by the scene's frame time here, and no step is rescaled:
  `ChangeSpeed.add_updater` refuses, and the flag (Manim's default, True) is kept and
  steers nothing. Manim's assertion that only one such ChangeSpeed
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
from palladion.timeline.composition import AnimationGroup

from ._base import ManimAnimation
from .fading import known_number, shown, unwrapped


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
    info = {}  # Manim fills in the author's dict; here a copy, of numbers
    for node, speed in dict(speedinfo).items():
        k, v = known_number(node), known_number(speed)
        if k is None or v is None:
            raise NotImplementedError(
                f"ChangeSpeed: speedinfo maps {shown(node)} to {shown(speed)}, and its shares and speeds are numbers "
                "Manim's constructor reads once (a tracker's get_value() there is the number it holds then), from "
                "which the remap of time is built before anything plays; a value that varies has no such number: "
                "give the numbers")
        # a Python number as given (Manim's arithmetic on it); a NumPy scalar's or a constant
        # expression's value as a float
        node, speed = unwrapped(node), unwrapped(speed)
        info[node if type(node) in (int, float) else k] = speed if type(speed) in (int, float) else v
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
        return piece(rate_func(t))

    def piece(x):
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

    def as_released(t):
        """The release's value at `t`, a number: `numpy.piecewise` keeps the type of the rate's
        value, so where the rate gives an integer the remap is truncated to one."""
        x = getattr(rate_func, "_as_released", rate_func)(t)
        y = piece(float(x))
        return int(y) if _integral_type(x) else y

    remapped.__name__ = f"change_speed({getattr(rate_func, '__name__', 'rate_func')})"
    remapped._as_released = as_released
    return remapped


def _integral_type(x) -> bool:
    """Whether `numpy.piecewise` keeps `x`'s value as an integer (`zeros_like` of it)."""
    import numpy as np

    return np.issubdtype(np.asarray(x).dtype, np.integer) or np.asarray(x).dtype == np.bool_


def _refuse_truncated(cs, rate) -> None:
    """CHANGE_SPEED_TRUNCATED: the release's `func` remaps `numpy.piecewise(self.rate_func(t),
    ...)` (speedmodifier.py:197-201), whose result keeps the type of the rate's value: where a
    rate gives the integer 1 (`smooth(1.0)`, by its `min(..., 1)`) and the profile's last
    segment rounds a hair under 1, the value is truncated to 0 and the release draws the held
    animation at its start. Refused where the release's value (`_as_released`) differs from
    this build's at the end (the state after the play), or over an interval of the play (a
    pause at the integer 1), and where the rate cannot be read at a number. An integer 1 at
    one instant inside the play only (`there_and_back` at its middle) draws differently only
    on a frame of the release at that very instant, and is not refused."""
    from palladion.ir.diagnostics import DiagnosticError

    fl = _remap(rate, cs.scaled_total_time, cs._segments)
    ce = fl._as_released
    try:
        def differs(a):
            return abs(float(ce(a)) - float(fl(a))) > 1e-12

        at_end = differs(1.0)
        grid = [differs(i / 1000) for i in range(1001)]
    except Exception:  # noqa: BLE001 - a rate this cannot read at a number: refused, as unknown
        at_end, grid = True, []
    if not at_end and not any(a and b for a, b in zip(grid, grid[1:])):
        return
    end = _remap(lambda x: x, cs.scaled_total_time, cs._segments)(1.0)
    file, line = getattr(cs, "site", None) or (None, None)
    raise DiagnosticError(
        "CHANGE_SPEED_TRUNCATED",
        f"ChangeSpeed's speed profile {dict(cs.speedinfo)!r} brings the held animation to {end!r} of its end, not "
        f"1.0, in floating point, and its rate function {getattr(rate, '__name__', repr(rate))} returns the integer "
        "1 (smooth does at its end): Manim's remap keeps that integer type and truncates the value to 0, so Manim "
        "draws the held animation back at its start from that frame on, after the play included, where this "
        "build draws its end.", file, line)


class ChangeSpeed(ManimAnimation):
    """Plays `anim` with its speed changed: `speedinfo` maps shares of its run time to
    speed factors (Manim's arguments; the module's docstring)."""

    def __init__(self, anim, speedinfo: dict, rate_func=None, affects_speed_updaters: bool = True, **kwargs):
        if not isinstance(anim, Animation):
            raise TypeError(f"ChangeSpeed holds an animation, not {type(anim).__name__}")
        if anim._at is not None or anim._until is not None:
            raise ValueError(f"{type(anim).__name__} is held by a ChangeSpeed, which places it: anchor the ChangeSpeed")
        if anim.length[0] != "fixed":
            raise ValueError(f"ChangeSpeed: {type(anim).__name__}'s run_time is elastic, and a ChangeSpeed's run time "
                             "is the held animation's scaled: give it a fixed run_time")
        if not isinstance(anim, AnimationGroup) and not anim._groupable():
            raise TypeError(f"ChangeSpeed cannot hold {type(anim).__name__}: its motion is not a value of its progress "
                            "(a spring, a layout pose), so its time cannot be remapped")
        self.speedinfo, total, segments = _segments(speedinfo)
        self.affects_speed_updaters = affects_speed_updaters
        held = anim.copy()
        self.anim = held
        self.scaled_total_time, self._segments = total, segments
        super().__init__(*held.mobjects, run_time=total * held.run_time,
                         rate_func=held.rate_func if rate_func is None else rate_func, **kwargs)

    def _stands_for(self):
        return self.anim

    def _stand_in_check(self) -> None:
        """Refuses, once the compile has taken every stand-in (after Manim's frame clock has
        refused any ChangeSpeed), the remap the release truncates (`_refuse_truncated`), of
        the rate function this ChangeSpeed's stand-in took (an outer remap included)."""
        _refuse_truncated(self, self.rate_func)

    def _hold(self, held) -> None:
        self.anim = held

    def _stand_in_rate(self, rate):
        """Manim's `func`: the remap of `rate` (this ChangeSpeed's rate function, or the
        one an outer ChangeSpeed gave it), read at each compile, so `set_rate_func` after
        construction counts."""
        return _remap(rate, self.scaled_total_time, self._segments)

    # The held animation is part of the timeline's tree (`animations`), so the hand-over
    # settles, takes and prepares it as it does every item.
    @property
    def animations(self) -> list:
        return [self.anim]

    def _handles(self) -> list:
        return self.anim._handles()

    def get_scaled_total_time(self) -> float:
        """The time the held animation takes under the assumption that its run time is 1."""
        return self.scaled_total_time

    @classmethod
    def add_updater(cls, mobject, update_function, index=None, call_updater: bool = False):
        raise NotImplementedError(
            "ChangeSpeed.add_updater attaches an updater whose time step (`dt`) a playing ChangeSpeed rescales "
            "(affects_speed_updaters), and this build rescales no updater's step. Attach it with "
            "mobject.add_updater(update_function), which steps it by the scene's frame time.")


__all__ = ["ChangeSpeed"]
