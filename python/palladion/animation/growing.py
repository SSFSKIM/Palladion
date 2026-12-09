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

    def __init__(self, mobject, point, point_color=None, **kwargs):
        super().__init__(mobject, introducer=True, backwards=True, **kwargs)
        self.point, self.point_color = point, point_color

    def _read_handles(self) -> list:
        from palladion.mobject.handle import Mobject

        return [self.point] if isinstance(self.point, Mobject) else []

    # Manim's start is the subject's own `scale(0)` (GrowArrow's is Mobject's, with the tips).
    _OWN_SCALE = "builds its start"

    def _record(self, target) -> None:
        if self._OWN_SCALE:
            D.own_scale(self.mobjects[0], type(self).__name__, self._OWN_SCALE, grows=True)
        self._start(target)
        if self.point_color is not None:
            target.set_color(self.point_color)

    def _set_up(self) -> dict:
        super()._set_up()
        return self._more()

    def _start(self, target) -> None:
        """Manim's `create_starting_mobject`, on the chain: the subject at nothing, at the point."""
        target.scale(0)
        if self.point is not None:
            target.move_to(self.point)

    def _more(self) -> dict:
        """What a subclass sets up beside the chain."""
        return {}

class GrowFromCenter(GrowFromPoint):
    """Puts `mobject` on screen and grows it from its centre."""

    def __init__(self, mobject, point_color=None, **kwargs):
        # Manim's point is the centre, where `scale(0)` leaves the start already.
        super().__init__(mobject, None, point_color, **kwargs)


class GrowFromEdge(GrowFromPoint):
    """Puts `mobject` on screen and grows it from the point of its box toward `edge`."""

    def __init__(self, mobject, edge, point_color=None, **kwargs):
        self.edge = edge
        super().__init__(mobject, None, point_color, **kwargs)

    def _start(self, target) -> None:
        target.scale(0, about_edge=self.edge)  # every point at the box's critical point, as Manim's move_to puts it


class GrowArrow(GrowFromPoint):
    """Puts `arrow` on screen and grows it from its start toward its tip, its stroke
    widening from nothing as Manim's `Arrow.scale(0, scale_tips=True)` leaves it."""

    _OWN_SCALE = None

    def __init__(self, arrow, point_color=None, **kwargs):
        super().__init__(arrow, None, point_color, **kwargs)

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

    def __init__(self, mobject, angle: float = C.PI / 2, point_color=None, **kwargs):
        super().__init__(mobject, point_color, **kwargs)
        self.angle = angle

    def _start(self, target) -> None:
        """The start's place is written directly (`changes`); the chain keeps its colour only."""

    def _theta(self) -> float:
        return 0.0 if abs(self.angle) < STRAIGHT_PATH_THRESHOLD else float(self.angle)

    def _more(self) -> dict:
        h = self.mobjects[0]
        return {"centre": D.captured_point(self.target, h, C.ORIGIN),
                "nodes": D.placed(h, type(self).__name__, D.drawn(h, self.lag_ratio), turns=bool(self._theta()),
                                  scales=True)}

    def changes(self) -> list[Change]:
        made = self._ready()
        out = Recorded.changes(self)
        theta = self._theta()
        for node, i, n, frame in made["nodes"]:
            c = frame.point(made["centre"])  # the spiral's centre where the node is drawn

            def a_of(p, i=i, n=n):
                return self.alpha(p, i, n)

            def translation(p, cur, a_of=a_of, c=c):
                a = a_of(p)
                return D.about(D.turn_matrix(C.OUT, (a - 1.0) * theta) if theta else _IDENTITY, cur, c, a)

            def angle(p, cur, a_of=a_of):
                return (cur[0] + (a_of(p) - 1.0) * theta,)

            def scale(p, cur, a_of=a_of):
                a = a_of(p)
                return tuple(a * x for x in cur)

            out += [Change(node, "translation", translation), Change(node, "scale", scale)]
            if theta:  # a turn about the scene's OUT (the compile weighs it against tilts and owners' stretches)
                out.append(Change(node, "angle", angle, from_scene=True))
        return out


__all__ = ["GrowFromPoint", "GrowFromCenter", "GrowFromEdge", "GrowArrow", "SpinInFromNothing"]
