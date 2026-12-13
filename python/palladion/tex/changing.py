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
from palladion.expr import Expr, Type, call_site, param
from palladion.timeline.animation import Change

from .numbers import DecimalNumber


def _number(v, what: str):
    """`v` as a value a tracker takes: a real number or an F64 expression."""
    if isinstance(v, Expr):
        if v.type != Type.F64:
            raise TypeError(f"{what} gave a boolean expression ({v!r}), not a number: give where(condition, a, b)")
        return v
    if isinstance(v, numbers.Real) and not isinstance(v, bool):
        return float(v)
    try:
        import numpy as np

        if isinstance(v, (np.floating, np.integer)):
            return float(v)
    except ImportError:  # pragma: no cover
        pass
    raise TypeError(f"{what} gave {v!r}, not a real number")


def _ends(values) -> tuple:
    """The finite numbers among `values` (an animation's ends, for the number's slots)."""
    return tuple(float(v) for v in values if isinstance(v, float) and math.isfinite(v))


class ChangingDecimal(ManimAnimation):
    """Manim's `ChangingDecimal`: the number shows `number_update_func(alpha)` as the
    animation plays, `alpha` its progress under the rate function. The function is
    traced once on the progress as an expression."""

    def __init__(self, decimal_mob, number_update_func, suspend_mobject_updating: bool = False, **kwargs):
        if not isinstance(decimal_mob, DecimalNumber):
            raise TypeError("ChangingDecimal can only take in a DecimalNumber")
        super().__init__(decimal_mob, suspend_mobject_updating=suspend_mobject_updating, **kwargs)
        self.number_update_func = number_update_func
        file, line = self.site if self.site else call_site()
        what = f"{file}:{line}: ChangingDecimal's number_update_func"
        try:
            traced = _number(number_update_func(self.alpha(param(0))), what)
        except (TypeError, ValueError, ArithmeticError) as e:
            raise TypeError(f"{what} is called once with the animation's progress as an expression (it is traced: "
                            f"the engine evaluates it at every frame), and it raised {type(e).__name__}: {e}. Write "
                            "it with palladion.expr's functions (sin, where, ...) in place of math's, and with no "
                            "if/else on the progress") from e
        del traced
        ends = []
        for p in (0.0, 1.0):  # the ends, where they are numbers: the slots show them
            try:
                ends.append(_number(number_update_func(self.alpha(p)), what))
            except (TypeError, ValueError, ArithmeticError):
                pass
        self.tracker = decimal_mob._animated("ChangingDecimal", _ends(ends))

    def _check(self, compiler) -> None:
        """A slot's own animation (a per-glyph reveal, a lagged group over the number's
        members, a slot's `.animate`) acts on the slots as the number's base value shows
        them: refused where the timeline does not prove it plays at that value, that is,
        unless it ends before every change of the value or the value it starts at is the
        base (at the change's line)."""
        super()._check(compiler)
        number = self.mobjects[0]
        tracker = number.value_tracker
        slots = {id(g.node): g for g in number._glyphs or ()}
        base = tracker.node.base("value")
        changes = [w for w in compiler.writers(tracker.node, "value")]
        for (nid, prop), authors in compiler.authors.items():
            if nid not in slots:
                continue
            for w in dict.fromkeys(authors):
                if w in changes or all(compiler.before(w, c) for c in changes):
                    continue
                held = compiler.held(tracker.node, "value", at=w)
                if held is not None and tuple(held) == tuple(base):
                    continue
                file, line = self.site
                raise NotImplementedError(
                    f"{file}:{line}: {type(w).__name__} acts on {slots[nid]!r} ({prop}) while the number's value may "
                    f"differ from its base ({base[0]!r}), which a slot's own animation is laid out for (which slots "
                    "show, and so what a reveal or a lag staggers over): animate the whole number there, or make a "
                    "constant DecimalNumber of the value for a per-character animation")

    def _value(self, p):
        return _number(self.number_update_func(self.alpha(p)), "ChangingDecimal's number_update_func")

    def changes(self) -> list[Change]:
        return [Change(self.tracker.node, "value", lambda p, cur: (self._value(p), cur[1]))]


class ChangeDecimalToValue(ChangingDecimal):
    """Manim's `ChangeDecimalToValue`: the number's value goes from what it is when the
    animation starts to `target_number`, `(1 - alpha) · start + alpha · target`."""

    def __init__(self, decimal_mob, target_number, **kwargs):
        if not isinstance(decimal_mob, DecimalNumber):  # Manim reads `decimal_mob.number` first
            raise AttributeError(f"'{type(decimal_mob).__name__}' object has no attribute 'number'")
        target = _number(target_number, "ChangeDecimalToValue's target_number")
        self.target_number = target_number
        ManimAnimation.__init__(self, decimal_mob, suspend_mobject_updating=kwargs.pop("suspend_mobject_updating",
                                                                                       False), **kwargs)
        self.tracker = decimal_mob._animated("ChangeDecimalToValue", _ends([target]))
        self._target = target

    def changes(self) -> list[Change]:
        t = self._target

        def value(p, cur):
            a = self.alpha(p)
            return ((1 - a) * cur[0] + a * t, cur[1])

        return [Change(self.tracker.node, "value", value)]


__all__ = ["ChangingDecimal", "ChangeDecimalToValue"]
