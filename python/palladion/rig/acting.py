"""An act on the SDK: `P.Act(girl, {.5: UP, .8: OUT, 1.4: girl.rest})`."""

from __future__ import annotations

import math
from typing import Mapping

import numpy as np

from palladion import expr as X
from palladion.rate import linear
from palladion.timeline.animation import Animation, Change

from .figure import Rig
from .pose import Pose, act

#: Rows a second of what an act or a walk says: between two of them a hand is right to a twentieth of a pixel of a 4K frame.
RATE = 240


class Act(Animation):
    """Goes through the poses at their seconds, without stopping at those it only passes. The hand comes a little after the
    elbow and the elbow after the shoulder: `overlap` seconds a joint, or a dict of chains and joints. It moves as animation
    does, back a little before it goes and past where it stops; `push` is how much of that, 0 for none. It lasts until the last
    joint has come to rest; `run_time` plays all of it in another time.

    A pose names only what it moves, so another play can move the other arm at the same time."""

    _SETS_VALUES = True  # its changes say where they end: a line after it reads that (`ScriptState._decide`)

    def __init__(self, rig: Rig, poses: Mapping[float, Pose | Mapping], *, overlap: float | Mapping[str, float] = .06, push: float = 1.0,
                 run_time=None, rate_func=linear, key: str | None = None):
        if not isinstance(rig, Rig):
            raise TypeError(f"an act is a rig's, not a {type(rig).__name__}'s")
        self._poses = {float(t): p if isinstance(p, Pose) else rig.pose(p) for t, p in poses.items()}
        for p in self._poses.values():
            rig._mine(p)
        self._how = {"overlap": overlap, "push": push}
        start = rig.get_pose()
        self._work_out(start)
        for c in self._ways:  # each has its value from here on, whichever play comes first
            rig._value(c)
        super().__init__(rig, run_time=self.seconds if run_time is None else run_time, rate_func=rate_func, key=key)
        self.suspend_mobject_updating = False

    def _work_out(self, start: Pose) -> None:
        """The way of each control that is anywhere other than where it began."""
        self._start = start
        ways = act(self._poses, start, **self._how)
        self._ways = {c: w for c, w in ways.items() if np.any(w.values != w.values[0])}
        self.seconds = max([float(w.times[-1]) for w in self._ways.values()] or [max(self._poses) or 1.0])
        self._table = None

    def _handles(self) -> list:
        rig = self.mobjects[0]
        return [rig, *(rig._value(c) for c in self._ways)]

    def changes(self) -> list[Change]:
        rig, out = self.mobjects[0], []
        if not self._ways:
            return out
        if self._table is None:
            t = np.linspace(0, self.seconds, math.ceil(self.seconds * RATE) + 1)
            self._table = X.SampledTable(0.0, self.seconds, np.stack([w(t) for w in self._ways.values()], axis=1))
        for i, (c, w) in enumerate(self._ways.items()):
            began, first = self._start.get(c, rig._controls.value_at_rest(c)), float(max(w.times[1], 1e-3))

            def value(p, cur, i=i, began=began, first=first):
                t = self.alpha(p) * self.seconds
                v = X.sampled(self._table, t, i)
                off = cur[0] - began  # what something else has made of it by then, gone by the first pose
                if not (isinstance(off, float) and off == 0):
                    u = X.clip(t / first, 0.0, 1.0)
                    v = v + off * (1 - u * u * (3 - 2 * u))
                return v, 0.0

            out.append(Change(rig._value(c).node, "value", value, destination=(float(w.values[-1]), 0.0)))
        return out


__all__ = ["Act"]
