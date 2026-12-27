"""Value trackers (C3 AD6; owner V3): Manim's `ValueTracker` and `ComplexValueTracker`.

A tracker is a handle over the core's `Tracker` node: one property, `value`, and no
geometry. `tracker.get_value()` (and `tracker.value`) is a read of it, an expression
the engine evaluates at each instant, never a number in Python; `tracker.base` is the
number it starts from. `set_value` and `increment_value` (and `+=`, `-=`, ...) edit
the base; on the timeline `tracker.animate.set_value(v)` moves it from its value when
the animation starts (AD7), so `tracker.animate.increment_value(1)` twice ends 2 above
where it began. On the native timeline, assigning to a tracker that
starts with a live expression takes over from that expression and holds the
assignment's end. For example, with saved = ValueTracker(a.value), play
saved.animate(run_time=0).set_value(a.value) to freeze the comparison at that
instant. A tracker the scene reads is put on the scene at the compile.
"""

from __future__ import annotations

import operator
import sys

import numpy as np

from palladion import expr as X
from palladion.core import Node, Tracker

from .handle import Mobject, is_view
from . import stepping as _stepping
from .stepping import CALL
from .values import fold

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


class ValueTracker(Mobject):
    """Manim's `ValueTracker`: a number the scene's expressions read. `girl.add(tracker)` makes it belong to `girl`: a
    copy of her has one of its own (`girl.trackers`)."""

    _VALUE = True

    def __init__(self, value=0, *, key: str | None = None):
        super().__init__(Tracker(key=key))
        self._set_tracked(self._components(value))

    # -- the two primitives a view overrides (animate.py) ----------------------------------
    def _get_tracked(self) -> tuple:
        if _IN_CALL and (call := CALL.get()) is not None:  # a baked call: its own write first, else the source's
            return call.tracked(self)
        node = self.node
        reads = node.__dict__.get("_tracked")  # a scene asks for them thousands of times
        if reads is None or reads[0].owner.node is not node:  # none yet, or those of the node this one is a copy of
            reads = node._tracked = tuple([node.read("value", i) for i in range(type(node).value.components)])
        return reads

    def _set_tracked(self, components: tuple) -> None:
        from .handle import _guard_edit

        if _IN_CALL and (call := CALL.get()) is not None:
            call.set_tracked(self, components)
            return
        _guard_edit(self)
        self.node.value = tuple(components)

    # -- Manim's names -----------------------------------------------------------------------
    @staticmethod
    def _components(value) -> tuple:
        return (fold(value), 0.0)

    def _of(self, components: tuple):
        return components[0]

    def get_value(self):
        """The tracker's value as the engine evaluates it at each instant (an expression)."""
        return self._of(self._get_tracked())

    @property
    def value(self):
        return self.get_value()

    @property
    def base(self):
        """The number the tracker starts from (its base value, whatever clips move it). Not read
        in a baked call, where the tracker's value is the frame's (`get_value`)."""
        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_base_read(self)
        by = sys._getframe(1)
        if not (name := by.f_globals.get("__name__", "")).startswith("palladion.") or ".tests." in name:
            self.node.__dict__.setdefault("_counted_on", (by.f_code.co_filename, by.f_lineno))  # no view may give it another (inset.py)
        return self._of(tuple(fold(c) for c in self.node.base("value")))

    def set_value(self, value):
        self._set_tracked(self._components(value))
        return self

    def increment_value(self, d_value):
        current = self._get_tracked() if is_view(self) or _IN_CALL and CALL.get() is not None else \
            tuple(fold(c) for c in self.node.base("value"))
        self.set_value(self._of(current) + d_value)
        return self

    def _apply(self, op, other):
        current = self._get_tracked() if is_view(self) or _IN_CALL and CALL.get() is not None else \
            tuple(fold(c) for c in self.node.base("value"))
        return self.set_value(op(self._of(current), other))

    def __iadd__(self, d_value):
        return self._apply(operator.add, d_value)

    def __isub__(self, d_value):
        return self._apply(operator.sub, d_value)

    def __imul__(self, d_value):
        return self._apply(operator.mul, d_value)

    def __itruediv__(self, d_value):
        return self._apply(operator.truediv, d_value)

    def __ifloordiv__(self, d_value):
        return self._apply(operator.floordiv, d_value)

    def __imod__(self, d_value):
        return self._apply(operator.mod, d_value)

    def __ipow__(self, d_value):
        return self._apply(operator.pow, d_value)

    def __repr__(self) -> str:
        if _IN_CALL and CALL.get() is not None:  # in a baked call: the frame's value, as the step has it
            return f"{type(self).__name__}({self.get_value()!r})"
        return f"{type(self).__name__}({self.base!r})"


class ComplexValueTracker(ValueTracker):
    """Manim's `ComplexValueTracker`: the value's real and imaginary parts are the
    property's two components; `get_value()` is a `ComplexValue` of the two reads."""

    @staticmethod
    def _components(value) -> tuple:
        if isinstance(value, ComplexValue):
            return (fold(value.real), fold(value.imag))
        z = complex(value) if isinstance(value, (int, float, complex)) else value
        if isinstance(z, complex):
            return (z.real, z.imag)
        return (fold(z), 0.0)

    def _of(self, components: tuple):
        re, im = components
        if isinstance(re, float) and isinstance(im, float):
            return complex(re, im)
        return ComplexValue(re, im)


class ComplexValue:
    """A complex value whose parts may be expressions: `.real`, `.imag`, and the
    arithmetic Manim's scenes do on a tracker's value."""

    __slots__ = ("real", "imag")

    def __init__(self, real, imag=0.0):
        self.real, self.imag = fold(real), fold(imag)

    @staticmethod
    def of(v) -> ComplexValue:
        if isinstance(v, ComplexValue):
            return v
        if isinstance(v, complex):
            return ComplexValue(v.real, v.imag)
        return ComplexValue(v, 0.0)

    def __add__(self, other):
        o = ComplexValue.of(other)
        return ComplexValue(self.real + o.real, self.imag + o.imag)

    __radd__ = __add__

    def __sub__(self, other):
        o = ComplexValue.of(other)
        return ComplexValue(self.real - o.real, self.imag - o.imag)

    def __rsub__(self, other):
        return ComplexValue.of(other) - self

    def __mul__(self, other):
        o = ComplexValue.of(other)
        return ComplexValue(self.real * o.real - self.imag * o.imag, self.real * o.imag + self.imag * o.real)

    __rmul__ = __mul__

    def __neg__(self):
        return ComplexValue(-self.real, -self.imag)

    def conjugate(self):
        return ComplexValue(self.real, -self.imag)

    def __abs__(self):
        return (self.real * self.real + self.imag * self.imag) ** 0.5

    def __repr__(self) -> str:
        return f"ComplexValue({self.real!r}, {self.imag!r})"


def at_opening(value, *, of=None):
    """`value` as it is when the frame's shutter opens: one number in a frame, whatever the shutter.

    A shader's numbers follow each instant at which it is shaded, so what has to be one choice
    through a frame is said here, and what goes on from it stays live:

        moment = P.at_opening(X.floor(X.time() / every))
        P.ShaderMaterial(..., since=X.time() - moment * every)

    `value` is a number, an expression, or a point or tuple of such. It is taken in the scene's
    time; `of=` an object (the one that wears the shader) takes it in that object's time, which
    matters where that has `own_time` or `shown_frame`. A value of a formula's parameter (`u`,
    `v`) is many numbers and is refused: hold the part that goes by the time."""
    if of is not None and not isinstance(of, (Mobject, Node)):
        raise TypeError(f"at_opening: of= takes an object of the scene, not {type(of).__name__}")
    if isinstance(value, np.ndarray):
        out = np.empty(value.shape, dtype=object)
        for i, v in np.ndenumerate(value):
            out[i] = at_opening(v, of=of)
        return out.view(type(value)) if value.ndim else out.item()
    if isinstance(value, (tuple, list)):
        return type(value)(at_opening(v, of=of) for v in value)
    if isinstance(value, (int, float, np.number, np.bool_)):
        return value
    if not isinstance(value, X.Expr):  # a tracker or a colour handed back as it is would go on changing
        raise TypeError(f"at_opening: a number, an expression, or a point or tuple of them, not {type(value).__name__}"
                        + (": write `at_opening(x.value)`" if isinstance(value, ValueTracker) else ""))
    if not value.has_time:
        return value
    if value.has_param:
        raise ValueError("at_opening: a value of a formula's parameter is not one number in a frame; hold the part "
                         "that goes by the time, as in `u * P.at_opening(t)`")
    under = of.node if isinstance(of, Mobject) else of
    if of is not None and under is None:
        raise ValueError(f"at_opening: of= takes a thing with a node of its own, and this {type(of).__name__} has none: "
                         "name a shape or a solid in it")
    truth = value.type == X.Type.Bool
    held = Tracker(label="at_opening")
    held.at_opening = True
    held.value = (X.where(value, 1.0, 0.0) if truth else value, 0.0)
    if of is not None:
        held._of_a_play = True  # no member of the object's: what settles its members leaves it (`membership.py`)
        under.add(held)
    out = held.read("value", 0)
    return out > 0.5 if truth else out


__all__ = ["ValueTracker", "ComplexValueTracker", "ComplexValue", "at_opening"]
