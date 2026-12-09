"""Arrow tips (C3 V4; AD4).

Ported from `manim/mobject/geometry/tips.py` of Manim CE 0.20.1 (MIT; licences in this
directory, NOTICE.md). A tip's first point is its tip point and its point at half its
proportion its base: `TipableVMobject.position_tip` (`arc.py`) turns and moves it by
those two.
"""

from __future__ import annotations

import numpy as np

from palladion.mobject import VMobject
from palladion.theme.constants import DEFAULT_ARROW_TIP_LENGTH, PI

from ._params import classified
from ._space import angle_of_vector
from .arc import Circle
from .polygram import Square, Triangle


class ArrowTip(VMobject):
    """The base of tips: subclasses build the shape."""

    @classified(passed=("args",))
    def __init__(self, *args, **kwargs) -> None:
        raise NotImplementedError("Has to be implemented in inheriting subclasses.")

    @property
    def base(self) -> np.ndarray:
        return self.point_from_proportion(0.5)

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
        return float(np.linalg.norm(self.vector))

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
        return float(np.linalg.norm(self.vector) * 1.6)


class ArrowTriangleTip(ArrowTip, Triangle):
    @classified(expression=("length", "width", "start_angle"), inert=("fill_opacity", "stroke_width"))
    def __init__(self, fill_opacity: float = 0, stroke_width: float = 3, length: float = DEFAULT_ARROW_TIP_LENGTH,
                 width: float = DEFAULT_ARROW_TIP_LENGTH, start_angle: float = PI, **kwargs) -> None:
        Triangle.__init__(self, fill_opacity=fill_opacity, stroke_width=stroke_width, start_angle=start_angle,
                          **kwargs)
        self.width = width
        self.stretch_to_fit_width(length)
        self.stretch_to_fit_height(width)


class ArrowTriangleFilledTip(ArrowTriangleTip):
    @classified(inert=("fill_opacity", "stroke_width"))
    def __init__(self, fill_opacity: float = 1, stroke_width: float = 0, **kwargs) -> None:
        super().__init__(fill_opacity=fill_opacity, stroke_width=stroke_width, **kwargs)


class ArrowCircleTip(ArrowTip, Circle):
    @classified(expression=("length", "start_angle"), inert=("fill_opacity", "stroke_width"))
    def __init__(self, fill_opacity: float = 0, stroke_width: float = 3, length: float = DEFAULT_ARROW_TIP_LENGTH,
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
    def __init__(self, fill_opacity: float = 0, stroke_width: float = 3, length: float = DEFAULT_ARROW_TIP_LENGTH,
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
