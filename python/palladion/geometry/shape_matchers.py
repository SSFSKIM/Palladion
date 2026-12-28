"""Shapes sized from other mobjects: surrounding and background rectangles, a cross,
an underline (C3 V4; AD4).

Ported from `manim/mobject/geometry/shape_matchers.py` of Manim CE 0.20.1 (MIT;
licences in this directory, NOTICE.md). Each is sized from its target's box. A target
that varies (an expression path, a path an expression moves, or a live view
`target.live`, read as the timeline has it) makes the shape an expression path that
follows it; targets among which a live view is (a Group holds none) are read by the
least and greatest of each one's control points along each axis, which is Manim's
Group's box (every control point, not a VGroup's anchors). A `Cross`'s two lines are keyed
`child_key("line1")` and `"line2"` (Z4).
"""

from __future__ import annotations

import functools

import numpy as np

from palladion.mobject import Group, Mobject, VGroup
from palladion.mobject.membership import looking
from palladion.mobject.style import STROKE_FORMS, STYLE_KEYWORDS
from palladion.mobject.values import point
from palladion.theme.colors import BLACK, PURE_YELLOW, RED
from palladion.theme.constants import DOWN, LEFT, RIGHT, SMALL_BUFF, UP
from palladion.theme.default import current_theme

from ._params import _follows, classified
from .line import Line
from .polygram import RoundedRectangle


class SurroundingRectangle(RoundedRectangle):
    """A rectangle around `mobjects` with `buff` (or `(buff_x, buff_y)`) on each side."""

    @classified(
        expression=("buff",),
        structural={"corner_radius": "whether the corners are rounded (at 0 Manim keeps the four sharp corners)"},
        targets=("mobjects",),
        inert=("color",),
    )
    def __init__(self, *mobjects, color=PURE_YELLOW, buff: float | tuple[float, float] = SMALL_BUFF,
                 corner_radius: float = 0.0, **kwargs) -> None:
        if not all(isinstance(mob, Mobject) for mob in mobjects):
            raise TypeError("Expected all inputs for parameter mobjects to be a Mobjects")
        if isinstance(buff, tuple):
            buff_x = buff[0]
            buff_y = buff[1]
        else:
            buff_x = buff_y = buff
        if any(getattr(m, "_real", None) is not None for m in mobjects):
            # A Group of live views is refused (a Group holds no view): its box, which is
            # Manim's Group's over every control point (not a VGroup's anchors), is the
            # least and the greatest of the members' own along each axis.
            low = point([functools.reduce(np.minimum, [m.reduce_across_dimension(min, d) for m in mobjects])
                         for d in range(3)])
            high = point([functools.reduce(np.maximum, [m.reduce_across_dimension(max, d) for m in mobjects])
                          for d in range(3)])
            width, height, center = high[0] - low[0], high[1] - low[1], (low + high) / 2
        else:
            group = Group(*mobjects)
            with looking():
                width, height, center = group.width, group.length_over_dim(1), group
        super().__init__(color=color, width=width + 2 * buff_x, height=height + 2 * buff_y,
                         corner_radius=corner_radius, **kwargs)
        self.buff = buff
        self.move_to(center)


class BackgroundRectangle(SurroundingRectangle):
    """A filled rectangle behind `mobjects`, in the background's colour by default."""

    @classified(
        expression=("buff",),
        targets=("mobjects",),
        inert=("color", "stroke_width", "stroke_opacity", "fill_opacity"),
    )
    def __init__(self, *mobjects, color=None, stroke_width: float = 0, stroke_opacity: float = 0,
                 fill_opacity: float = 0.75, buff: float | tuple[float, float] = 0, **kwargs) -> None:
        if color is None:
            color = current_theme().background
        super().__init__(*mobjects, color=color, stroke_width=stroke_width, stroke_opacity=stroke_opacity,
                         fill_opacity=fill_opacity, buff=buff, **kwargs)
        self.original_fill_opacity = self.fill_opacity

    def _become_partial(self, vmobject, a: float, b: float):
        """Manim's `pointwise_become_partial`: a partial background is the whole rectangle,
        its fill opacity `b` of the original's; the points stay."""
        self.set_fill(opacity=b * self.original_fill_opacity)
        return self

    def set_style(self, fill_opacity, **kwargs):
        """Manim's: only the fill's opacity is taken; the paint stays black with no stroke."""
        super().set_style(stroke_color=BLACK, stroke_width=0, fill_color=BLACK, fill_opacity=fill_opacity)
        return self


class Cross(VGroup):
    """Two red lines crossing over `mobject` (or over the square from (-1, -1) to (1, 1))."""

    @classified(expression=("scale_factor",), targets=("mobject",), inert=("stroke_color", "stroke_width", "key"))
    def __init__(self, mobject=None, stroke_color=RED, stroke_width: float = 6.0, scale_factor: float = 1.0, *,
                 key: str | None = None, **kwargs) -> None:
        self._key = key
        # Lines that follow a target or a factor that varies are expression paths.
        follows = {"expression_points": True} if _follows(mobject) or _follows(scale_factor) else {}
        super().__init__(Line(UP + LEFT, DOWN + RIGHT, key=self.child_key("line1"), **follows),
                         Line(UP + RIGHT, DOWN + LEFT, key=self.child_key("line2"), **follows))
        unknown = set(kwargs) - {*STYLE_KEYWORDS, *STROKE_FORMS, "z_index"}
        if unknown:
            raise TypeError(f"Cross got unexpected keyword arguments {sorted(unknown)}")
        # As Manim's VGroup takes them: the group's own style, which its lines do not take.
        if "z_index" in kwargs:
            self.z_index = kwargs.pop("z_index")
        if kwargs.get("color") is not None:
            self.set_color(kwargs["color"], family=False)
        self.set_fill(kwargs.get("fill_color"), kwargs.get("fill_opacity"), family=False)
        self.set_stroke(kwargs.get("stroke_color"), kwargs.get("stroke_width"), kwargs.get("stroke_opacity"),
                        family=False)
        if mobject is not None:
            self.replace(mobject, stretch=True)
        self.scale(scale_factor)
        self.set_stroke(color=stroke_color, width=stroke_width)
        self._init_stroke_form(*map(kwargs.get, STROKE_FORMS))  # of its lines

    @property
    def key(self) -> str | None:
        return self._key

    def child_key(self, role: str) -> str | None:
        return None if self._key is None else f"{self._key}.{role}"


class Underline(Line):
    """A line as wide as `mobject`, `buff` below it, its ends first pulled in by `buff`
    as Manim's are (a `buff` that varies is chosen by `where`; on a curved line it is
    refused, as its curves would be as many as the buff decides)."""

    @classified(expression=("buff",), targets=("mobject",))
    def __init__(self, mobject, buff: float = SMALL_BUFF, **kwargs) -> None:
        if _follows(buff):  # Line's buff is a number: the same pull-in, on the expression
            super().__init__(LEFT, RIGHT, buff=0, **kwargs)
            self._account_for_buff(buff)
        else:
            super().__init__(LEFT, RIGHT, buff=buff, **kwargs)
        self.buff = buff
        self.match_width(mobject)
        self.next_to(mobject, DOWN, buff=self.buff)


__all__ = ["SurroundingRectangle", "BackgroundRectangle", "Cross", "Underline"]
