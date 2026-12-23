"""Arrow tips (C3 V4; AD4).

Ported from `manim/mobject/geometry/tips.py` of Manim CE 0.20.1 (MIT; licences in this
directory, NOTICE.md). A tip's first point is its tip point and its point at half its
proportion its base: `TipableVMobject.position_tip` (`arc.py`) turns and moves it by
those two. On an expression path, which has no lengths to measure, the base is where
that proportion falls on a tip symmetric about its axis: the base edge's midpoint of a
triangle (refused where its start angle is not a quarter turn's multiple, as its axis
then is off the axes it is stretched along), the anchor half way round a circle or a
square, the stealth tip's notch. A tip stretched unequally after it is turned is no
longer symmetric; its base is then not tracked (a named limit).
"""

from __future__ import annotations

import numpy as np

from palladion.mobject import VMobject
from palladion.theme.constants import DEFAULT_ARROW_TIP_LENGTH, PI

from ._params import classified
from ._space import angle_of_vector, norm, varies
from .arc import Circle
from .polygram import Square, Triangle


class ArrowTip(VMobject):
    """The base of tips: subclasses build the shape."""

    @classified(passed=("args",))
    def __init__(self, *args, **kwargs) -> None:
        raise NotImplementedError("Has to be implemented in inheriting subclasses.")

    @property
    def base(self) -> np.ndarray:
        """`point_from_proportion(0.5)`; on a path that follows values, which has no lengths to
        measure, the point it is on a tip symmetric about its axis (`_axis_base`)."""
        if self.expression_points or self._live:
            return self._axis_base()
        return self.point_from_proportion(0.5)

    def _axis_base(self) -> np.ndarray:
        """Half way round a tip symmetric about its axis through its first point: the
        anchor that starts the second half of its curves (a circle's, a square's, the
        stealth tip's notch)."""
        return self.points[4 * (self.get_num_curves() // 2)]

    @property
    def tip_point(self) -> np.ndarray:
        return self.points[0]

    @property
    def vector(self) -> np.ndarray:
        return self.tip_point - self.base

    @property
    def tip_angle(self) -> float:
        return angle_of_vector(self.vector)

    @property
    def length(self) -> float:
        vector = self.vector
        return norm(vector) if varies(vector) else float(np.linalg.norm(vector))

    # The OpenGL renderer's `OpenGLArrowTip` names these reads as methods
    # (`manim/mobject/opengl/opengl_geometry.py`); one renderer here, so both forms read.
    def get_base(self) -> np.ndarray:
        return self.base

    def get_tip_point(self) -> np.ndarray:
        return self.tip_point

    def get_vector(self) -> np.ndarray:
        return self.vector

    def get_angle(self) -> float:
        return self.tip_angle

    def get_length(self) -> float:
        return self.length


class StealthTip(ArrowTip):
    """A pointed tip with a notched base, after TikZ's stealth."""

    @classified(expression=("length", "start_angle"), inert=("fill_opacity", "stroke_width"))
    def __init__(self, fill_opacity: float = 1, stroke_width: float = 3, length: float = DEFAULT_ARROW_TIP_LENGTH / 2,
                 start_angle: float = PI, **kwargs):
        self.start_angle = start_angle
        VMobject.__init__(self, fill_opacity=fill_opacity, stroke_width=stroke_width, **kwargs)
        self.set_points_as_corners(np.array([[2, 0, 0], [-1.2, 1.6, 0], [0, 0, 0], [-1.2, -1.6, 0], [2, 0, 0]]))
        self.scale(length / self.length)

    @property
    def length(self) -> float:
        # The base is the notch: the visible length runs to the back corners.
        vector = self.vector
        return norm(vector) * 1.6 if varies(vector) else float(np.linalg.norm(vector) * 1.6)


class ArrowTriangleTip(ArrowTip, Triangle):
    @classified(expression=("length", "width", "start_angle"), inert=("fill_opacity", "stroke_width"))
    def __init__(self, fill_opacity: float | None = None, stroke_width: float = 3, length: float = DEFAULT_ARROW_TIP_LENGTH,
                 width: float = DEFAULT_ARROW_TIP_LENGTH, start_angle: float = PI, **kwargs) -> None:
        Triangle.__init__(self, fill_opacity=fill_opacity, stroke_width=stroke_width, start_angle=start_angle,
                          **kwargs)
        self.width = width
        self.stretch_to_fit_width(length)
        self.stretch_to_fit_height(width)
        # Stretched along the axes, the triangle stays symmetric about its tip's axis only
        # where that axis is one of the axes: its tip at a multiple of a quarter turn.
        quarters = None if varies(self.start_angle) else self.start_angle / (PI / 2)  # as the polygon resolved it
        self._on_an_axis = quarters is not None and abs(quarters - round(quarters)) < 1e-12

    def _axis_base(self) -> np.ndarray:
        """The midpoint of the base, the side opposite the tip point (the second curve):
        Manim's half way round, where the two sides from the tip are as long."""
        if not self._on_an_axis:
            raise TypeError(f"{type(self).__name__}'s base is the point half way round it, which on an expression path "
                            "is read as its base's midpoint, half way round only where the tip is symmetric about its "
                            "axis; stretched along the axes it is when its start_angle is a multiple of a quarter "
                            f"turn (PI by default), and it was given {self.start_angle!r}")
        points = self.points
        return (points[4] + points[7]) / 2


class ArrowTriangleFilledTip(ArrowTriangleTip):
    @classified(inert=("fill_opacity", "stroke_width"))
    def __init__(self, fill_opacity: float = 1, stroke_width: float = 0, **kwargs) -> None:
        super().__init__(fill_opacity=fill_opacity, stroke_width=stroke_width, **kwargs)


class ArrowCircleTip(ArrowTip, Circle):
    @classified(expression=("length", "start_angle"), inert=("fill_opacity", "stroke_width"))
    def __init__(self, fill_opacity: float | None = None, stroke_width: float = 3, length: float = DEFAULT_ARROW_TIP_LENGTH,
                 start_angle: float = PI, **kwargs) -> None:
        self.start_angle = start_angle
        Circle.__init__(self, fill_opacity=fill_opacity, stroke_width=stroke_width, **kwargs)
        self.width = length
        self.stretch_to_fit_height(length)


class ArrowCircleFilledTip(ArrowCircleTip):
    @classified(inert=("fill_opacity", "stroke_width"))
    def __init__(self, fill_opacity: float = 1, stroke_width: float = 0, **kwargs) -> None:
        super().__init__(fill_opacity=fill_opacity, stroke_width=stroke_width, **kwargs)


class ArrowSquareTip(ArrowTip, Square):
    @classified(expression=("length", "start_angle"), inert=("fill_opacity", "stroke_width"))
    def __init__(self, fill_opacity: float | None = None, stroke_width: float = 3, length: float = DEFAULT_ARROW_TIP_LENGTH,
                 start_angle: float = PI, **kwargs) -> None:
        self.start_angle = start_angle
        Square.__init__(self, fill_opacity=fill_opacity, stroke_width=stroke_width, side_length=length, **kwargs)
        self.width = length
        self.stretch_to_fit_height(length)


class ArrowSquareFilledTip(ArrowSquareTip):
    @classified(inert=("fill_opacity", "stroke_width"))
    def __init__(self, fill_opacity: float = 1, stroke_width: float = 0, **kwargs) -> None:
        super().__init__(fill_opacity=fill_opacity, stroke_width=stroke_width, **kwargs)


__all__ = ["ArrowTip", "ArrowCircleFilledTip", "ArrowCircleTip", "ArrowSquareTip", "ArrowSquareFilledTip",
           "ArrowTriangleTip", "ArrowTriangleFilledTip", "StealthTip"]
