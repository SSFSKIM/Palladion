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
- Manim's `func` runs `numpy.piecewise` on the rate function's value (speedmodifier.py:
  197-201), and piecewise keeps that value's type: where the rate gives an integer (every
  `unit_interval` rate outside [0, 1], linear included, rate_functions.py:124-132;
  `smooth` from its `min(..., 1)`; `there_and_back_with_pause` over its pause), the
  remapped progress is truncated toward 0, and a profile whose last segment gives
  0.9999999999999999 at 1 draws the held animation back at its start. This build's
  remap does not truncate. `executed` runs Manim's chain beside this build's remap, and
  the compile refuses a ChangeSpeed wherever the two differ on a frame Manim draws or
  at its finish (CHANGE_SPEED_TRUNCATED), and one whose chain no release record places
  (CHANGE_SPEED_UNPLACED): `check_released`.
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


# -- The release's chain (`executed`) and the refusal of what this build draws otherwise ---------

# Manim CE 0.20.1's leaves whose frames call the rate function at the animation's own alpha,
# not at `get_sub_alpha`'s (animation.py:384-391): creation.py:474 (SpiralIn), :530
# (ShowIncreasingSubsets and its subclasses), movement.py:167 (PhaseFlow), :201
# (MoveAlongPath), numbers.py:71 (ChangingDecimal), rotation.py:108 (Rotating),
# updaters/update.py:43 (UpdateFromAlphaFunc). A class whose method resolution names one
# of these is read so.
_AT_ALPHA = frozenset({"SpiralIn", "ShowIncreasingSubsets", "AddTextLetterByLetter", "RemoveTextLetterByLetter",
                       "ShowSubmobjectsOneByOne", "TypeWithCursor", "UntypeWithCursor", "PhaseFlow", "MoveAlongPath",
                       "ChangingDecimal", "ChangeDecimalToValue", "Rotating", "UpdateFromAlphaFunc"})
# Leaves whose frames reach the rate function another way, which no release record places
# under a ChangeSpeed: transform.py:312 (TransformFromCopy interpolates at `1 - alpha`),
# :788 (TransformAnimations interpolates two animations of its own).
_UNPLACED_LEAVES = frozenset({"TransformFromCopy", "TransformAnimations"})
_TOL = 1e-9  # a difference of progress below this draws nothing a frame shows


def _groups() -> tuple:
    """The groups whose chain the release record places under a ChangeSpeed, by class
    identity: composition.py's AnimationGroup (`interpolate` gives the group's rate function
    its alpha, :168; `finish` finishes each member, :102-104), Succession (`interpolate`,
    :287; `finish` finishes each member in turn, its `next_animation`) and LaggedStart (an
    AnimationGroup), and this build's LaggedStartMap (a LaggedStart of one class)."""
    from palladion.timeline.composition import AnimationGroup as Group
    from palladion.timeline.composition import LaggedStart, LaggedStartMap, Succession

    return (Group, Succession, LaggedStart, LaggedStartMap)


def _unplaced(cs, what: str):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = getattr(cs, "site", None) or (None, None)
    return DiagnosticError(
        "CHANGE_SPEED_UNPLACED",
        f"ChangeSpeed {what}. Manim CE 0.20.1's ChangeSpeed remaps through numpy.piecewise, which keeps the type "
        "of the rate function's value and can truncate the remapped progress; this build checks each ChangeSpeed "
        "by running that chain as the release does, and cannot run it here.", file, line)


def _chain(cs) -> tuple[list, object]:
    """`cs` and the ChangeSpeeds it holds, outermost first, and the animation the innermost
    holds: an outer ChangeSpeed's `func` replaces an inner one's rate function
    (`set_rate_func`, speedmodifier.py:207), so an inner one remaps the outer's value."""
    chain, held = [cs], cs.anim
    while isinstance(held, ChangeSpeed):
        chain.append(held)
        held = held.anim
    return chain, held


def _kind(cs, held) -> str:
    """How the release's frames reach the remap in `held`: "group" (its rate function at
    the alpha, its finish each member's), "alpha" (`_AT_ALPHA`), "sub" (`get_sub_alpha`)."""
    if type(held) in _groups():
        return "group"
    if isinstance(held, AnimationGroup):
        raise _unplaced(cs, f"holds a {type(held).__name__}, a group whose frames and finish no release record "
                            "places under a ChangeSpeed (AnimationGroup, Succession, LaggedStart and LaggedStartMap are "
                            "placed)")
    names = {c.__name__ for c in type(held).__mro__}
    if names & _UNPLACED_LEAVES:
        raise _unplaced(cs, f"holds a {type(held).__name__}, whose frames reach the rate function by a path no "
                            "release record places under a ChangeSpeed")
    return "alpha" if names & _AT_ALPHA else "sub"


def _value(cs, rate, arg):
    """`rate(arg)` with the type the call gives (a Python or NumPy number); a constant
    expression's value as a float. Refused where the rate cannot be called with a number
    or gives one that varies."""
    from palladion import expr as X

    try:
        v = rate(arg)
    except Exception as e:  # noqa: BLE001 - a rate this cannot call with a number: not placed
        raise _unplaced(cs, f"plays under the rate function {getattr(rate, '__name__', repr(rate))}, which raised "
                            f"{type(e).__name__} when called with the number {arg!r}") from e
    if isinstance(v, X.Expr):
        k = known_number(v)
        if k is None:
            raise _unplaced(cs, f"plays under the rate function {getattr(rate, '__name__', repr(rate))}, which gives "
                                "a value that varies (a tracker or the time) when called with a number")
        v = k
    return v


def _released_piece(cs, x):
    """The release's `func` of one ChangeSpeed on the value `x` (speedmodifier.py:197-201):
    `numpy.piecewise` of it, each segment's condition and function as Manim's constructor
    builds them (:155-196), so the result keeps `x`'s type (an integer `x` truncates)."""
    import numpy as np

    total = cs.scaled_total_time
    conds, funcs = [], []
    for curr_time, init_speed, final_speed, dur, prevnode in cs._segments:
        lower = curr_time / total
        upper = (curr_time + _f_inv_1(init_speed, final_speed) * dur) / total
        conds.append(lower <= x <= upper)

        def function(t, curr_time=curr_time, init_speed=init_speed, final_speed=final_speed, dur=dur,
                     prevnode=prevnode):
            x = (total * t - curr_time) / dur
            return ((final_speed**2 - init_speed**2) * x**2 / 4 + init_speed * x) * dur + prevnode

        funcs.append(function)
    return np.piecewise(x, conds, funcs)


def _is_finish(alpha) -> bool:
    return isinstance(alpha, int) and not isinstance(alpha, bool) and alpha == 1


def _pair(cs, alpha, index: int, count: int, rate=None, lag=None) -> tuple[float, float, object]:
    """`executed`'s pair and the rate function's value the release remapped; `rate` and
    `lag` replace the outermost rate function and the held animation's lag_ratio (a
    remedy's form)."""
    import copy

    chain, held = _chain(cs)
    kind = _kind(cs, held)
    rate = cs.rate_func if rate is None else rate
    lag = getattr(held, "lag_ratio", 0.0) if lag is None else lag
    # this build's: the remap the compile gives the stand-in (`_stand_in_rate`, composed as
    # `played` composes it), at the held animation's own progress of the member
    ordinary = rate
    for c in chain:
        ordinary = c._stand_in_rate(ordinary)
    p = float(alpha)
    if kind == "group":
        built = float(_value(cs, ordinary, p))
    else:
        stand = copy.copy(held)
        stand.rate_func, stand.lag_ratio = ordinary, lag
        try:
            built = stand.alpha(p, index, count) if kind == "sub" else stand.rate_func(p)
        except Exception as e:  # noqa: BLE001 - as `_value`
            raise _unplaced(cs, f"plays under a rate function that raised {type(e).__name__} when called with the "
                                f"number {p!r}") from e
        k = known_number(built)
        if k is None:
            raise _unplaced(cs, "plays under a rate function whose value at a number varies (a tracker or the time)")
        built = k
    # the release's
    if kind == "group" and _is_finish(alpha):
        # its finish finishes each member (composition.py:102-104; Succession's in turn), and
        # this build's group ends each member at its own end there too (`Succession._unfinished`)
        return 1.0, 1.0, None
    if kind == "sub":
        full = (count - 1) * lag + 1
        value = alpha * full
        lower = index * lag
        arg = 1 - (value - lower) if getattr(held, "reverse_rate_function", False) else value - lower
    else:
        arg = alpha
    r = v = _value(cs, rate, arg)
    for c in chain:
        v = _released_piece(c, v)
    return float(v), float(built), r


def executed(cs, alpha, index: int = 0, count: int = 1) -> tuple[float, float]:
    """`(the release's value, this build's)` at progress `alpha` of the outermost ChangeSpeed
    `cs` (the int 1: its finish, Manim's `interpolate(1)`; a float: a frame's alpha), for
    member `index` of `count` of the animation it holds, or for a held group the group's
    progress (at the finish 1.0 on both sides: each member finishes). The release's runs
    Manim CE 0.20.1's chain: the held animation's
    `get_sub_alpha` with its lag_ratio as given (value and type: an int keeps
    `get_sub_alpha`'s value an int), unclipped, then the rate function called with that,
    keeping the type it returns (this build's rate functions are Manim's, operation for
    operation, `palladion.rate`; an author's is called as given), then each ChangeSpeed's
    `numpy.piecewise`, outermost first. This build's is the remap the compile plays
    (`_stand_in_rate`). Raises CHANGE_SPEED_UNPLACED where no release record places the
    chain (`_kind`, `_value`)."""
    ce, built, _ = _pair(cs, alpha, index, count)
    return ce, built


def _samples(cs, fps: float, grouped: bool) -> tuple[list, float]:
    """The alphas the release draws `cs` at, as a play of its own (`np.arange(0, run_time,
    1 / fps)` over its run time; a group's member is also interpolated at 1.0 once its
    window has passed), and the alpha step of one frame."""
    import numpy as np

    run = float(cs.run_time)
    alphas = [t / run for t in np.arange(0, run, 1 / fps)]
    if grouped:
        alphas.append(np.float64(1.0))
    return alphas, (1 / fps) / run


def _differs(cs, fps: float, grouped: bool, count: int, rate=None, lag=None):
    """The first sample where the release's value and this build's differ, as `(alpha,
    member, release, build, rate value)`, or None: its finish, each frame it draws as a
    play of its own (`_samples`), and any stretch of a frame or longer (a play that starts
    off the frame grid draws one there too)."""
    import numpy as np

    _, held = _chain(cs)
    lag_ = getattr(held, "lag_ratio", 0.0) if lag is None else lag
    members = range(count) if lag_ != 0 and _kind(cs, held) == "sub" else range(1)
    alphas, step = _samples(cs, fps, grouped)

    def at(a, i):
        ce, built, r = _pair(cs, a, i, count, rate, lag)
        return (a, i, ce, built, r) if abs(ce - built) > _TOL else None

    for i in members:
        if (got := at(1, i)) is not None:
            return got
        for a in alphas:
            if (got := at(a, i)) is not None:
                return got
        n = int(np.ceil(8 / step)) if step > 0 else 0
        run, first = 0, None
        for k in range(n):
            got = at(np.float64(k / n), i)
            if got is None:
                run, first = 0, None
                continue
            first = first or got
            run += 1
            if run / n >= step:
                return first
    return None


def _shown(v) -> str:
    return f"{float(v):.6g}"


def check_released(compiler) -> None:
    """CHANGE_SPEED_TRUNCATED and CHANGE_SPEED_UNPLACED, once the timeline's tree is built:
    every outermost ChangeSpeed (a group's member included) is run through `executed` at
    its finish and at each frame the release draws (`_differs`), for each member of a
    lagged leaf, and refused where the release's value differs from this build's, which is
    then where this build draws otherwise than Manim. Nothing that draws as the release
    does is refused. The refusal names the form that lands where this build does, where
    `executed` proves one (rate_func=linear on the ChangeSpeed, and the held animation's
    lag_ratio as a float), and says no form builds yet where none does."""
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.rate import linear
    from palladion.timeline.animation import Hold, Wait
    from palladion.timeline.compile import _parts

    fps = float(compiler.s.frame_rate)
    stack = [(compiler.root_item, False)] if compiler.root_item is not None else []
    while stack:
        it, grouped = stack.pop()
        if isinstance(it, ChangeSpeed):
            chain, held = _chain(it)
            if isinstance(held, AnimationGroup):
                stack.extend((m, True) for m in held.animations)
            if isinstance(held, (Wait, Hold)):  # draws nothing at any progress
                continue
            count = max(_parts(held), 1) if not isinstance(held, AnimationGroup) else 1
            got = _differs(it, fps, grouped, count)
            if got is None:
                continue
            a, i, ce, built, r = got
            lag = getattr(held, "lag_ratio", 0.0)
            float_lag = float(lag) if isinstance(lag, int) else lag
            remedy = None
            if _differs(it, fps, grouped, count, rate=linear, lag=float_lag) is None:
                parts = []
                if it.rate_func is not linear:
                    parts.append("pass rate_func=linear to this ChangeSpeed")
                if float_lag is not lag and _kind(it, held) == "sub":
                    parts.append(f"give the animation it holds lag_ratio={float_lag!r} (a float)")
                if parts:
                    said = " and ".join(parts)
                    remedy = (said[0].upper() + said[1:] + ": Manim then draws the held animation where this build "
                              "does, at its end; this changes what Manim draws, which snaps back as written and lands "
                              "at the end in this form, and the play then runs at an even pace within each speed "
                              "segment.")
            if remedy is None:
                remedy = ("No form builds yet: no rate function or lag_ratio on this ChangeSpeed lands where Manim's "
                          "truncated remap draws it (an emulation of that remap is on the backlog).")
            where = ("at its finish, which every frame after the play shows" if _is_finish(a)
                     else f"at {_shown(a)} of its run")
            member = f" member {i + 1} of {count} of" if count > 1 and _kind(it, held) == "sub" else ""
            file, line = getattr(it, "site", None) or (None, None)
            raise DiagnosticError(
                "CHANGE_SPEED_TRUNCATED",
                f"ChangeSpeed {where}: Manim CE 0.20.1 draws{member} the {type(held).__name__} it holds at progress "
                f"{_shown(ce)}, where this build draws {_shown(built)}. Manim's remap runs numpy.piecewise on the rate "
                f"function's value, {r!r} ({type(r).__name__}) here, and piecewise keeps that type, so the remapped "
                f"progress {_shown(built)} is truncated to {_shown(ce)}. {remedy}", file, line)
        inside = grouped or isinstance(it, AnimationGroup)
        stack.extend((c, inside) for c in reversed([*getattr(it, "items", ()), *getattr(it, "animations", ())]))


__all__ = ["ChangeSpeed", "check_released", "executed"]
