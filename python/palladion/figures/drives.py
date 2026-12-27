"""A scalar of the performance as a value for another drawing.

The request may precede all acts and even the first mention of the control. Keep the
reader's identity, not today's expression: the figure writes it when the act is settled.
"""
from __future__ import annotations

from palladion import expr as X
from palladion.mobject.tracker import ValueTracker
from palladion.rig.reads import write

from .words import SIDED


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
        figure._drives[key] = figure._own(ValueTracker(figure._at_rest(key)))
        figure._unsettled = True
    return figure._drives[key].node.read("value", 0)


def give(figure, told):
    for key, tracker in figure._drives.items():
        v = told.get(key, figure._at_rest(key))
        if key == ("face", ("number", "blink")) and ("gaze", "down") in told:
            # The same union of authored, spontaneous and gaze blinks as Figure.said.
            v = X.maximum(v, told["gaze", "down"])
        write(tracker.node, "value", (v, 0.0))
