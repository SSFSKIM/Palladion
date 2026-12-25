"""`robot.motion("walk")`: an animation a model's file brings, played on the timeline (C5).

Each part the file moves gets a clip on its own place, turn and size, relative to what it hangs from, as the file has them.
So the model itself stays the author's to move at the same time. A part it moves in any way takes the file's place, turn
and size, all three, whatever moved it before: a turn about its middle, say, had moved it too. The file's curves are read from even samples (`gltf._even`): the clip is an expression of the progress alone, so
any frame of it is drawn without those before."""

from __future__ import annotations

import math

from palladion import expr as X
from palladion.animation._base import ManimAnimation
from palladion.core.properties import UNPLACED
from palladion.mobject.form import LEANED, Form
from palladion.rate import linear
from palladion.timeline.animation import Change, moved


def _share(at, a: float, b: float):
    return X.minimum(X.maximum((at - a) / (b - a), 0.0), 1.0)


_JUST_PAST = 1e-6  # of a sample: a moment that is one, however it is rounded


class _AsInFile(Form):
    """A part's place, turn and size as the file has them, and nothing of what a turn or a lean had added to these."""

    def __init__(self, node, says: dict):
        self.says = {**says, "angle": lambda p, _: (0.0,)}
        super().__init__(node, None, [Change(node, prop, fn) for prop, fn in self.says.items()], own=(LEANED,))

    def _made(self, prop, p, cur) -> tuple:
        return self.says[prop](p, cur) if prop in self.says else tuple(UNPLACED[prop])


class ModelMotion(ManimAnimation):
    """The file's animation of one name, from its first key to its last, `times` over; made by `Model.motion`."""

    _NO_LAG = "the file says when each part moves; start several models one after another in a `LaggedStart`"

    def __init__(self, model, name: str, curves, *, times, run_time, rate_func=linear, **kwargs):
        super().__init__(model, run_time=run_time, rate_func=rate_func, **kwargs)
        self.motion, self.times = name, times
        self._curves = [(c, X.SampledTable(0.0, len(c.samples) - 1.0, c.samples)) for c in curves]

    def _value(self, curve, table):
        knots = curve.knots
        each = table.domain_max / (len(knots) - 1)

        def value(p, _):
            at = self.alpha(p)
            if self.times != 1:  # several times over: the end of one is the start of the next, but for the last
                turns = _share(at, 0.0, 1.0) * self.times
                at = X.where(at >= 1, self.times - math.ceil(self.times) + 1.0, turns - X.floor(turns))
            if len(knots) > 2:  # which of them it is past, and how far on the way to the next
                at = sum(_share(at, a, b) for a, b in zip(knots[:-1].tolist(), knots[1:].tolist()))
            at = at * each
            if curve.steps:
                at = X.floor(at + _JUST_PAST)
            return tuple(X.sampled(table, at, k) for k in range(table.dims))
        return value

    def changes(self) -> list[Change]:
        model = self.mobjects[0]
        held = {id(m) for m in model.get_family()}
        moves: dict = {}
        for curve, table in self._curves:
            moves.setdefault(curve.number, {})[curve.prop] = self._value(curve, table)
        out = []
        for number, given in moves.items():
            part, rest = model._parts_moved[number]
            if id(part) not in held:  # taken out of the model
                continue
            out += _AsInFile(part.node, {prop: given.get(prop) or (lambda p, _, v=v: v) for prop, v in rest.items()}).changes()
        self._moved = moved(out)
        return out

