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
from palladion.theme import constants as C
from palladion.timeline.animation import Change, _handles_only, moved

from . import _direct as D
from ._base import ManimAnimation, ScoreValue
from .growing import STRAIGHT_PATH_THRESHOLD
from .recorded import Recorded


class FadeToColor(Recorded):
    """Blends `mobject`'s fill and stroke to `color` (Manim's `set_color`)."""

    color = ScoreValue()

    def __init__(self, mobject, color, **kwargs):
        super().__init__(mobject, **kwargs)
        self.color = color

    def _record(self, target) -> None:
        target.set_color(self.color)


class ScaleInPlace(Recorded):
    """Scales `mobject` by `scale_factor` about its centre."""

    _mapped_props = ("translation", "scale")
    _translation_offset = True

    def __init__(self, mobject, scale_factor: float, **kwargs):
        super().__init__(mobject, **kwargs)
        self.scale_factor = scale_factor

    def _record(self, target) -> None:
        D.own_scale(self.mobjects[0], type(self).__name__, "scales it", grows=False)
        target.scale(self.scale_factor)


class ShrinkToCenter(ScaleInPlace):
    """Shrinks `mobject` to nothing at its centre; it stays on the scene, as in Manim."""

    def __init__(self, mobject, **kwargs):
        super().__init__(mobject, 0, **kwargs)


class CyclicReplace(ManimAnimation):
    """Moves each of `mobjects` to the centre of the next (the last to the first's) along
    an arc of `path_arc`; Manim's `Group(*mobjects)` is the subject."""

    _mapped_props = ("translation",)
    EACH_ITS_OWN = True  # it moves each by a way of its own, and not the group (`timeline.carried`)

    def __init__(self, *mobjects, path_arc: float = 90 * C.DEGREES, **kwargs):
        _handles_only(mobjects, type(self).__name__)
        from palladion.mobject import Group

        self.group = Group(*mobjects)
        super().__init__(self.group, **kwargs)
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
            "lagged": {id(n): (i, k) for n, i, k, _ in D.placed(self.group, type(self).__name__,
                                                                  D.drawn(self.group, self.lag_ratio))},
            "nodes": [[(n, f) for n, _, _, f in D.placed(m, type(self).__name__)] for m in members],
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
            for node, frame in made["nodes"][j]:
                i, k = lagged[id(node)]

                def translation(p, cur, i=i, k=k, v=v, w=w, frame=frame):
                    a = self.alpha(p, i, k)
                    if straight:  # Manim's straight path
                        d = [a * v[d] if not _zero(v[d]) else 0.0 for d in range(3)]
                    else:  # s + w + R (s - (s + w)) = s + (I - R) w, the same for every point of the subject
                        R = D.turn_matrix(C.OUT, a * arc)
                        d = [add(w[d], -_dot(R[d], w)) for d in range(3)]
                    d = frame.vector(d)  # where the node is drawn
                    return tuple(add(cur[e], d[e]) for e in range(3))

                out.append(Change(node, "translation", translation))
        self._moved = moved(out)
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
