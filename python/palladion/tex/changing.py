"""`ChangingDecimal` and `ChangeDecimalToValue`: a number's value on the timeline (C3 AD5, AD7; V6 M2).

Ported from `manim/animation/numbers.py` of Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file). Manim calls `decimal_mob.set_value(f(alpha))` at
every frame, which re-typesets the number and keeps the critical point of its
`edge_to_fix` where it was. Here the number is a following number (`numbers.py`,
`following.py`): its glyphs for every value are typeset once at build and its slots
follow its value tracker (`DecimalNumber.value_tracker`), and the animation is a change
of that tracker's `value`. A constant number becomes a following one at the author's
line, showing the same value until the animation starts (`DecimalNumber._animated`).

Named differences from Manim 0.20.1:
- `ChangeDecimalToValue` starts from the value the number has when the animation
  starts (AD7), as every change of the timeline does; Manim's takes `decimal_mob.number`
  when the animation is made. The two differ only for a scene that makes the animation,
  then changes the value, then plays it.
- the number shows the values its slots declare (`value_range`, default |v| < 10^6,
  widened to the ends of a `ChangeDecimalToValue` and of a `ChangingDecimal` whose ends
  are numbers); a value outside them shows a comparison sign with all nines (or the
  smallest value), never a wrong digit. Manim grows the string.
- `number_update_func` is called once, with the animation's progress as an expression
  (it is traced, AD7): a function that cannot take an expression (a `math.sin`, an
  `if` on the progress) is refused at the author's line, naming the rewrite.
"""

from __future__ import annotations

import math
import numbers

from palladion.animation._base import ManimAnimation
import numpy as np

from palladion.expr import Expr, Type, call_site, param, substitute
from palladion.timeline.animation import Change

from .numbers import DecimalNumber


def _number(v, what: str):
    """`v` as a value a tracker takes: a finite number (a constant expression folded to
    one, root I1's concrete read) or an F64 expression that varies."""
    if isinstance(v, Expr):
        if v.type != Type.F64:
            raise TypeError(f"{what} gave a boolean expression ({v!r}), not a number: give where(condition, a, b)")
        if v.has_time or v.has_runtime_input or v.has_param or v.has_loop:
            return v
        v = float(v)
    elif isinstance(v, (numbers.Real, np.floating, np.integer)) and not isinstance(v, (bool, np.bool_)):
        v = float(v)
    else:
        raise TypeError(f"{what} gave {v!r}, not a real number")
    if not math.isfinite(v):
        raise ValueError(f"{what} gave {v!r}: a number shows a finite value")
    return v


def _ends(values) -> tuple:
    """The numbers among `values` (an animation's ends, for the number's slots)."""
    return tuple(v for v in values if isinstance(v, float))


class _ValueChange(ManimAnimation):
    """What the two classes share: a change of the number's value tracker, and the
    compile hooks that keep its slots following it while the change plays."""

    def _plan(self, compiler) -> None:
        """The slots' `Choice` and `Translation` are how the number shows its value, not an
        author's updater: no animation that may play while the value changes holds them
        (Manim's suspension freezes updaters, and its `set_value` here is no updater)."""
        super()._plan(compiler)
        number = self.mobjects[0]
        for g in number._glyphs or ():
            for prop in ("choice", "translation"):
                compiler.live(g.node, prop, self)
                for x, _ in compiler.suspenders(g.node, prop):
                    if x is not self and not (compiler.before(x, self) or compiler.before(self, x)):
                        compiler.live(g.node, prop, x)


def check_following(compiler) -> None:
    """The compile's check of the following numbers the scene reaches (`Compiler`'s fixed
    call after every animation's `_check`, when every clip is written and `writers` is
    known). Each refusal names the animation, at its line, and the number:
    - an animation that names a slot of a following number apart from the number
      (`number[i]`, a `LaggedStartMap` over it): a following number's members are its
      slots, every glyph some value may show, not the characters of Manim's number, so
      an index or a lag over them is not Manim's;
    - a per-glyph reveal (`Write`, `Create`, `Unwrite`, ...: what trims the slots) that
      a write of the number's value tracker may precede (an animation, a step, a clip):
      the reveal is laid out for the slots the base value shows and draws no other. It
      is built where every writer is proved to start once the reveal has ended, or the
      value it starts at is known at compile and shows the same slots."""
    from palladion.mobject.membership import reachable

    from .numbers import _SlotGlyph

    handles = compiler.__dict__.get("_reached")
    if handles is None:
        handles = reachable(list(compiler.s._handles) + compiler.s._timeline_handles())
    found = {}
    for h in handles:
        n = h._equation if isinstance(h, _SlotGlyph) else h
        if isinstance(n, DecimalNumber) and n._follow is not None and n._glyphs:
            found.setdefault(id(n), n)
    for n in found.values():
        _check_number(compiler, n)


def _at(w) -> str:
    site = getattr(w, "site", None)
    return f"{site[0]}:{site[1]}" if site else type(w).__name__


def _name(w) -> str:
    """How the author wrote animation `w`: a `.animate` chain by its object's class."""
    from palladion.mobject.animate import AnimationBuilder

    if isinstance(w, AnimationBuilder) and w.mobjects:
        return f"{type(w.mobjects[0]).__name__}.animate"
    return type(w).__name__


def _names_number(w, number) -> bool:
    """Whether animation `w` animates `number` whole (it, or a group holding it)."""
    return any(m is number or any(f is number for f in m.get_family()) for m in getattr(w, "mobjects", None) or ())


def _check_number(compiler, number) -> None:
    slots = {id(g.node): g for g in number._glyphs}
    tracker = number.value_tracker
    follow = number._follow
    changes = compiler.writers(tracker.node, "value")
    unwritten = len(tracker.node.clips("value")) != len(compiler.written.get((id(tracker.node), "value"), ()))
    shown = _shown_slots(follow, tracker.node.base("value")[0])
    for (nid, prop), authors in compiler.authors.items():
        if nid not in slots or prop in ("choice", "translation"):
            continue
        for w in dict.fromkeys(authors):
            if not _names_number(w, number):
                raise NotImplementedError(
                    f"{_at(w)}: {_name(w)} animates {slots[nid]!r} apart from the number: a number whose value "
                    "changes or follows an expression has a slot for every glyph some value may show, not Manim's "
                    "characters, so a slot named alone (an index, a LaggedStartMap over it) is not the glyph Manim's "
                    "would be: animate the whole number")
            if prop not in ("trim_start", "trim_end") or w in changes:
                continue
            first = next((c for c in changes if not compiler.before(w, c)), None)
            if first is None and not unwritten:
                continue
            held = compiler.held(tracker.node, "value", at=w)
            if held is not None and shown is not None and _shown_slots(follow, held[0]) == shown:
                continue
            earlier = (f"{_name(first)} at {_at(first)}" if first is not None else
                       "a clip on its value tracker that no animation of the timeline wrote (a step)")
            raise NotImplementedError(
                f"{_at(w)}: {_name(w)} reveals {number!r} glyph by glyph, and {earlier} may change its value "
                "before: the reveal draws the slots its base value shows, not those of the value it plays at. Reveal "
                "the number first, then change its value (ChangeDecimalToValue), or bring it in whole (FadeIn)")


def _shown_slots(follow, value):
    """The slots a number of `follow`'s format shows at `value`, or None for a value that
    is not a number."""
    if not isinstance(value, float):
        return None
    from .arrangement import GLYPHS, lay_out
    from .digits import NUMBERS

    layout = lay_out(NUMBERS, value, follow.fmt, dict.fromkeys(GLYPHS, (0.0, 0.0)), buff=0.0)
    return frozenset((p.role, p.slot) for p in layout.placed if p.shown)


class ChangingDecimal(_ValueChange):
    """Manim's `ChangingDecimal`: the number shows `number_update_func(alpha)` as the
    animation plays, `alpha` its progress under the rate function. The function is
    traced once, on the progress as an expression, before the number changes form."""

    def __init__(self, decimal_mob, number_update_func, suspend_mobject_updating: bool = False, **kwargs):
        if not isinstance(decimal_mob, DecimalNumber):
            raise TypeError("ChangingDecimal can only take in a DecimalNumber")
        super().__init__(decimal_mob, suspend_mobject_updating=suspend_mobject_updating, **kwargs)
        self.number_update_func = number_update_func
        file, line = self.site if self.site else call_site()
        what = f"{file}:{line}: ChangingDecimal's number_update_func"
        try:
            self._traced = _number(number_update_func(param(0)), what)
        except (TypeError, ValueError, ArithmeticError) as e:
            raise TypeError(f"{what} is called once with the animation's progress as an expression (it is traced: "
                            f"the engine evaluates it at every frame), and it raised {type(e).__name__}: {e}. Write "
                            "it with palladion.expr's functions (sin, where, ...) in place of math's, and with no "
                            "if/else on the progress") from e
        ends = [self._value_at(self.alpha(p), what) for p in (0.0, 1.0)]
        self.tracker = decimal_mob._animated("ChangingDecimal", _ends(ends))

    def _value_at(self, alpha, what: str = "ChangingDecimal's number_update_func"):
        """The traced function at `alpha`: an expression, or its number where it folds."""
        if not isinstance(self._traced, Expr):
            return self._traced
        v, = substitute([self._traced], {0: alpha})
        try:
            return _number(v, what)
        except ValueError:
            raise
        except TypeError:
            return v

    def changes(self) -> list[Change]:
        return [Change(self.tracker.node, "value", lambda p, cur: (self._value_at(self.alpha(p)), cur[1]))]


class ChangeDecimalToValue(_ValueChange):
    """Manim's `ChangeDecimalToValue`: the number's value goes from what it is when the
    animation starts to `target_number`, `(1 - alpha) · start + alpha · target`."""

    def __init__(self, decimal_mob, target_number, **kwargs):
        if not isinstance(decimal_mob, DecimalNumber):  # Manim reads `decimal_mob.number` first
            raise AttributeError(f"'{type(decimal_mob).__name__}' object has no attribute 'number'")
        target = _number(target_number, "ChangeDecimalToValue's target_number")
        self.target_number = target_number
        super().__init__(decimal_mob, suspend_mobject_updating=kwargs.pop("suspend_mobject_updating", False),
                         **kwargs)
        self.tracker = decimal_mob._animated("ChangeDecimalToValue", _ends([target]))
        self._target = target

    def changes(self) -> list[Change]:
        t = self._target

        def value(p, cur):
            a = self.alpha(p)
            return ((1 - a) * cur[0] + a * t, cur[1])

        return [Change(self.tracker.node, "value", value)]


__all__ = ["ChangingDecimal", "ChangeDecimalToValue"]
