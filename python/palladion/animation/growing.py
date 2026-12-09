"""Manim's growing animations (C3 V5): `GrowFromPoint`, `GrowFromCenter`, `GrowFromEdge`,
`GrowArrow`, `SpinInFromNothing`.

Ported from `manim/animation/growing.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Each is an introducer whose start is the subject
shrunk to nothing at a point, in `point_color` when one is given, and which grows back
to the subject. Manim builds that start as a copy (`scale(0)`, `move_to(point)`,
`set_color(point_color)`) and interpolates from it; here those edits are recorded on
the kernel's view of the subject and run backwards (`recorded.py`), so the point is
read when the animation starts. `SpinInFromNothing` travels Manim's spiral path, a
scale by progress and a turn by `(progress - 1) · angle` about the centre, which the
recorded chain cannot hold through a scale of 0: it is written directly (`_direct.py`).
"""

from __future__ import annotations

import numpy as np

from palladion.rate import smooth
from palladion.theme import constants as C
from palladion.timeline.animation import Change

from . import _direct as D
from .recorded import Recorded

_IDENTITY = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
# Manim's `STRAIGHT_PATH_THRESHOLD` (utils/paths.py): a spiral by less is a straight path.
STRAIGHT_PATH_THRESHOLD = 0.01


class GrowFromPoint(Recorded):
    """Puts `mobject` on screen and grows it from `point` (a point, or a mobject's
    centre), from `point_color` when one is given."""

    def __init__(self, mobject, point, point_color=None, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key, backwards=True)
        self.point, self.point_color = point, point_color

    def introduces(self):
        return self.mobjects

    def _handles(self) -> list:
        from palladion.mobject.handle import Mobject

        return [self.mobjects[0]] + ([self.point] if isinstance(self.point, Mobject) else [])

    def _prepare(self) -> None:
        """At the hand-over: the start's edits on a fresh chain (they walk the family and
        set up captured reads), so each hand-over records its own."""
        self.target = self.mobjects[0].animate(lag_ratio=self.lag_ratio)
        self.target.site = self.site
        self._start(self.target)
        if self.point_color is not None:
            self.target.set_color(self.point_color)
        self._prepared = self._more()

    def _start(self, target) -> None:
        """Manim's `create_starting_mobject`, on the chain: the subject at nothing, at the point."""
        target.scale(0)
        if self.point is not None:
            target.move_to(self.point)

    def _more(self) -> dict:
        """What a subclass sets up beside the chain."""
        return {}

    def changes(self) -> list[Change]:
        D.prepared(self)
        return super().changes()


class GrowFromCenter(GrowFromPoint):
    """Puts `mobject` on screen and grows it from its centre."""

    def __init__(self, mobject, point_color=None, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 key: str | None = None):
        # Manim's point is the centre, where `scale(0)` leaves the start already.
        super().__init__(mobject, None, point_color, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         key=key)


class GrowFromEdge(GrowFromPoint):
    """Puts `mobject` on screen and grows it from the point of its box toward `edge`."""

    def __init__(self, mobject, edge, point_color=None, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 key: str | None = None):
        self.edge = edge
        super().__init__(mobject, None, point_color, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         key=key)

    def _start(self, target) -> None:
        target.scale(0, about_edge=self.edge)  # every point at the box's critical point, as Manim's move_to puts it


class GrowArrow(GrowFromPoint):
    """Puts `arrow` on screen and grows it from its start toward its tip, its stroke
    widening from nothing as Manim's `Arrow.scale(0, scale_tips=True)` leaves it."""

    def __init__(self, arrow, point_color=None, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 key: str | None = None):
        super().__init__(arrow, None, point_color, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         key=key)

    def _start(self, target) -> None:
        arrow = self.mobjects[0]
        # `Arrow.scale(0, scale_tips=True, about_point=...)` is Mobject's scale of the whole
        # family (tips too), then the arrow's stroke set from its length, now 0.
        target.apply_points_function_about_point(lambda points: 0 * points, _start_of(arrow), None,
                                                 linear=np.zeros((3, 3)))
        if hasattr(arrow, "_set_stroke_width_from_length"):  # an Arrow's own stroke follows its length, now 0
            target.set_stroke(width=0, family=False)


def _start_of(arrow) -> list:
    """Manim's `get_start()` when the animation starts: the first point of the path (of
    its start tip's, if it has one), a constant of its node's coordinates, under the
    node's world transform captured then."""
    has_start_tip = getattr(arrow, "has_start_tip", None)
    src = arrow.start_tip if has_start_tip is not None and has_start_tip() else arrow
    p = src._local_points(False)[0]
    node = src.node
    out = []
    for row in range(3):
        acc = node.read_world(12 + row, captured=True)
        for col in range(3):
            if p[col]:
                acc = node.read_world(4 * col + row, captured=True) * float(p[col]) + acc
        out.append(acc)
    return out


class SpinInFromNothing(GrowFromCenter):
    """Puts `mobject` on screen, growing it from its centre while it turns through
    `angle` (Manim's spiral path), from `point_color` when one is given."""

    def __init__(self, mobject, angle: float = C.PI / 2, point_color=None, *, run_time=1.0, rate_func=smooth,
                 lag_ratio: float = 0.0, key: str | None = None):
        super().__init__(mobject, point_color, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.angle = angle

    def _start(self, target) -> None:
        """The start's place is written directly (`changes`); the chain keeps its colour only."""

    def _more(self) -> dict:
        h = self.mobjects[0]
        # Manim's start is the subject's own `scale(0)`: asked of it on a chain that is
        # discarded, so a subject whose scale is not a scale of its points (an Arrow's keeps
        # its tip) refuses here, with the kernel's message, rather than differ from Manim.
        h.animate.scale(0)
        return {"centre": D.captured_point(self.target, h, C.ORIGIN),
                "nodes": D.placed(h, type(self).__name__, D.drawn(h, self.lag_ratio))}

    def changes(self) -> list[Change]:
        made = D.prepared(self)
        out = Recorded.changes(self)
        c = made["centre"]
        theta = 0.0 if abs(self.angle) < STRAIGHT_PATH_THRESHOLD else float(self.angle)
        for node, i, n in made["nodes"]:
            def a_of(p, i=i, n=n):
                return self.alpha(p, i, n)

            def translation(p, cur, a_of=a_of):
                a = a_of(p)
                return D.about(D.turn_matrix(C.OUT, (a - 1.0) * theta) if theta else _IDENTITY, cur, c, a)

            def angle(p, cur, a_of=a_of):
                return (cur[0] + (a_of(p) - 1.0) * theta,)

            def scale(p, cur, a_of=a_of):
                a = a_of(p)
                return tuple(a * x for x in cur)

            out += [Change(node, "translation", translation), Change(node, "scale", scale)]
            if theta:
                out.append(Change(node, "angle", angle))
        return out


__all__ = ["GrowFromPoint", "GrowFromCenter", "GrowFromEdge", "GrowArrow", "SpinInFromNothing"]
