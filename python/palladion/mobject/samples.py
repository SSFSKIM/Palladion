"""What holds samples along time, a field or a table's rows: its `time` is a quantity as a tracker's value is (C3)."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import Expr, call_site
from palladion.ir.diagnostics import DiagnosticError

from .handle import Mobject
from .tracker import ValueTracker
from .values import fold


def number(v, refuse, what: str):
    """A number that an author gives: an array of numbers, or an expression, or an array with one among its items."""
    if isinstance(v, Mobject):
        is_value = isinstance(v, ValueTracker)
        refuse(f"{what} is a number, and {v!r} is {'a ValueTracker' if is_value else 'an object'}.",
               "Give `tracker.value`." if is_value else "Give its place, `dot.get_x(), dot.get_y()`.")
    v = fold(v)
    if isinstance(v, Expr):
        return v
    a = np.asarray(v)
    if a.dtype.kind == "O":
        items = [fold(x) for x in a.reshape(-1)]
        if any(isinstance(x, Expr) for x in items) and all(isinstance(x, (Expr, float, int, bool)) for x in items):
            changing = np.empty(len(items), object)
            changing[:] = items
            return changing.reshape(a.shape)
    try:
        if a.dtype.kind not in "biufO":
            raise TypeError
        return a.astype(float)
    except (TypeError, ValueError):
        refuse(f"{what} is a number, an array of them or a value that changes, not {short(v)}.", "Give one number along each axis.")


def short(v) -> str:
    text = repr(v).replace("\n", "")
    return text if len(text) <= 40 else text[:36] + "...)"


# Not a column's name: `source=` and `unit=` will say where the numbers come from and what they are counted in, for a list of
# what a film claims (docs/doperpowers/specs/2026-12-25-what-a-film-claims.md).
KEPT = {"source": "where its numbers come from", "unit": "what its numbers are counted in"}


class AlongSamples(Mobject):
    """The author's handle of a table's or a field's node: `time`, the seconds along its samples, is set (`x.time = 2`,
    `x.set(time=2)`), animated (`x.animate.set(time=3)`) and followed (`x.time` in a formula)."""

    _CODE = "TABLE_INVALID"
    _get_tracked, _set_tracked = ValueTracker._get_tracked, ValueTracker._set_tracked

    @classmethod
    def _refuse(cls, message: str, fix: str | None = None):
        raise DiagnosticError(cls._CODE, message, *call_site(), fix=fix)

    @classmethod
    def _refuse_kept(cls, names) -> None:
        for name in names:
            if name in KEPT:
                cls._refuse(f"{cls.__name__}({name}=...): {name!r} is no name of a column. It is kept to say {KEPT[name]}, which "
                            f"`P.{cls.__name__}` does not take yet.", "Give a column another name; say the rest in a comment for now.")

    @classmethod
    def _seconds(cls, value):
        """A moment as an author gives it: a finite number, or an expression."""
        value = number(value, cls._refuse, f"the time of {cls.__name__}, seconds along the samples,")
        if isinstance(value, np.ndarray):
            if value.shape or not np.isfinite(value).all():
                cls._refuse(f"{cls.__name__}(time=...): one finite number of seconds, or a value that changes.", "Give `.25*P.time()`, or a number.")
            value = float(value)
        return value

    def _stand(self, time) -> None:
        """Where it stands along its samples from the start, once it has them: at `time`, or None, at the scene's time and
        after its last sample there, so that a film in which it is over stands still, and a move of its time starts there."""
        last = (sum(s.count for s in self.node.samples) - 1) * self.node.step / FLICKS_PER_SECOND
        self.node.value = X.minimum(X.time(), last) if time is None else self._seconds(time)

    def _refuse_still(self) -> None:
        if not self.node.step:
            self._refuse(f"{self!r} stands still and has no time.", f"Give the moments, `P.{type(self).__name__}.from_samples(fps, samples, ...)`, "
                         "each array moments first.")

    @property
    def time(self):
        """The seconds along its samples, as they are at each instant."""
        self._refuse_still()
        return self._get_tracked()[0]

    @time.setter
    def time(self, value) -> None:
        self._refuse_still()
        self._set_tracked((self._seconds(value),))
