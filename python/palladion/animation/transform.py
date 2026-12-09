"""Manim's tween-shaped transforms (C3 V5): `FadeToColor`, `ScaleInPlace`,
`ShrinkToCenter`, `CyclicReplace`, `Swap`. The morph family of Manim's module
(`ReplacementTransform` and its kin) is M3's.

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). The first three are Manim's `ApplyMethod` of
one of the subject's methods (`set_color`, `scale`): here that method is recorded on the
kernel's view of the subject (`recorded.py`). `CyclicReplace` moves each subject to the
centre of the next along an arc (`path_along_arc`): every point of a subject travels
the same arc, so the subject is translated, never turned, by
`w - R(progress · path_arc) w` with `w` the arc's centre from its start; that is written
directly, per node (`_direct.py`), from the centres read when the animation starts.
"""

from __future__ import annotations

import math

from palladion.mobject.frame import add
from palladion.rate import smooth
from palladion.theme import constants as C
from palladion.timeline.animation import Animation, Change, _handles_only

from . import _direct as D
from ._base import HandOver
from .growing import STRAIGHT_PATH_THRESHOLD
from .recorded import Recorded


class FadeToColor(Recorded):
    """Blends `mobject`'s fill and stroke to `color` (Manim's `set_color`)."""

    def __init__(self, mobject, color, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.color = color

    def _record(self, target) -> None:
        target.set_color(self.color)


class ScaleInPlace(Recorded):
    """Scales `mobject` by `scale_factor` about its centre."""

    def __init__(self, mobject, scale_factor: float, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.scale_factor = scale_factor

    def _record(self, target) -> None:
        target.scale(self.scale_factor)


class ShrinkToCenter(ScaleInPlace):
    """Shrinks `mobject` to nothing at its centre; it stays on the scene, as in Manim."""

    def __init__(self, mobject, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0, key: str | None = None):
        super().__init__(mobject, 0, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)


class CyclicReplace(HandOver, Animation):
    """Moves each of `mobjects` to the centre of the next (the last to the first's) along
    an arc of `path_arc`; Manim's `Group(*mobjects)` is the subject."""

    def __init__(self, *mobjects, path_arc: float = 90 * C.DEGREES, run_time=1.0, rate_func=smooth,
                 lag_ratio: float = 0.0, key: str | None = None):
        name = type(self).__name__
        _handles_only(mobjects, name)
        from palladion.mobject import Group

        self.group = Group(*mobjects)
        super().__init__(self.group, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.path_arc = path_arc

    def _set_up(self) -> dict:
        """At the hand-over: the members as the group holds them (Manim's Group ignores a
        repeated one), each one's centre as a captured read through a chain's view (taken
        when the animation starts, AD7), and the drawn members a lag staggers."""
        members = list(self.group.submobjects)
        reads = self.group.animate
        return {
            "members": members,
            "centres": [D.captured_point(reads, m, C.ORIGIN) for m in members],
            "lagged": {id(n): (i, k) for n, i, k in D.placed(self.group, type(self).__name__,
                                                               D.drawn(self.group, self.lag_ratio))},
            "nodes": [[n for n, _, _ in D.placed(m, type(self).__name__)] for m in members],
        }

    def changes(self) -> list[Change]:
        made = self._ready()
        members, centres, lagged = made["members"], made["centres"], made["lagged"]
        arc = float(self.path_arc)
        straight = abs(arc) < STRAIGHT_PATH_THRESHOLD
        out = []
        for j, m in enumerate(members):
            # Manim's path_along_arc: the centre of the arc from s to e = s + v is
            # s + w, w = v / 2 + (OUT x v / 2) / tan(arc / 2) (no second term for a half turn).
            v = [_sub(centres[(j + 1) % len(members)][d], centres[j][d]) for d in range(3)]
            w = [0.5 * x if not _zero(x) else 0.0 for x in v]
            if not straight and arc != math.pi:
                t = math.tan(arc / 2)
                w = [add(w[0], -0.5 * v[1] / t if not _zero(v[1]) else 0.0),
                     add(w[1], 0.5 * v[0] / t if not _zero(v[0]) else 0.0), w[2]]
            for node in made["nodes"][j]:
                i, k = lagged[id(node)]

                def translation(p, cur, i=i, k=k, v=v, w=w):
                    a = self.alpha(p, i, k)
                    if straight:  # Manim's straight path
                        return tuple(add(cur[d], a * v[d] if not _zero(v[d]) else 0.0) for d in range(3))
                    R = D.turn_matrix(C.OUT, a * arc)
                    # s + w + R (s - (s + w)) = s + (I - R) w, the same for every point of the subject
                    return tuple(add(cur[d], add(w[d], -_dot(R[d], w))) for d in range(3))

                out.append(Change(node, "translation", translation))
        return out


class Swap(CyclicReplace):
    """`CyclicReplace` of two: each moves to the other's place along an arc."""


def _zero(v) -> bool:
    return isinstance(v, (int, float)) and v == 0


def _sub(a, b):
    return add(a, 0.0 if _zero(b) else -1.0 * b)


def _dot(row, w):
    acc = 0.0
    for r, x in zip(row, w, strict=True):
        if not (_zero(r) or _zero(x)):
            acc = add(acc, r * x)
    return acc


__all__ = ["FadeToColor", "ScaleInPlace", "ShrinkToCenter", "CyclicReplace", "Swap"]
