"""A scalar of the performance as a value for another drawing.

The request may precede all acts and even the first mention of the control. Keep the
reader's identity, not today's expression: the figure writes it when the act is settled.
"""
from __future__ import annotations

from palladion import expr as X
from palladion.core import Tracker
from palladion.mobject.handle import Mobject
from palladion.mobject.tracker import ValueTracker
from palladion.rig.reads import write

from .words import SIDED


class _Drive(Tracker):
    """A read can reach the drive before the scene hands the figure over, or without the figure on stage.
    Settle before a script reads the base or a compile follows its dependencies. Keep the source alive
    even when this expression is the only thing the script has kept of it."""

    def base(self, prop):
        self.figure._settle()
        return super().base(prop)

    def authored_exprs(self):
        self.figure._settle()
        return super().authored_exprs()


class _Number(ValueTracker):
    def __init__(self, figure):
        Mobject.__init__(self, _Drive())
        self.node.figure = figure
        self.node._follows = True  # a derived value even before the first write (rig.reads.write)


def control(figure, name: str, shape: str | None) -> X.Expr:
    c = figure._controls
    if shape is None:
        if name not in c.numbers["face"]:
            if name in SIDED:
                raise KeyError(f"{name!r} has two sides: read {name + 'Left'!r} or {name + 'Right'!r}")
            raise KeyError(f"{name!r} is not a scalar control of {figure!r}; give a number's name or a part and its shape")
        key = ("face", ("number", name))
    else:
        if name not in c.drawings or shape not in c.drawings[name]:
            raise KeyError(f"{name!r}, {shape!r} is not one part and a shape of {figure!r}")
        key = (name, ("drawing", shape))
    if key not in figure._drives:
        figure._drives[key] = figure._own(_Number(figure))
        figure._unsettled = True
    return figure._drives[key].node.read("value", 0)


def give(figure, told):
    if figure._drives:
        values = dict(told)
        figure.plain._drive_numbers(values, {k: v for (part, k), v in told.items() if part == "walk"})
        for key, tracker in figure._drives.items():
            write(tracker.node, "value", (values.get(key, figure._at_rest(key)), 0.0))
