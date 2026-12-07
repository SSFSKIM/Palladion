"""What Manim's `VMobject` does to its whole family, shared by every handle Manim calls a
VMobject: a path, a `VGroup` and a typeset handle (C3 AD2, AD4; Z4).

Ported from `manim/mobject/types/vectorized_mobject.py` of Manim CE 0.20.1 (MIT,
licence in MANIM-LICENSE.txt beside this file). Manim's `VGroup` and `MathTex` are
VMobjects and inherit these: a scale that scales strokes, a turn that turns the sheen
direction, and the edits of control points over `family_members_with_points()`
(smoothing, handle scaling, a function of the points). A collection owns no geometry
here either: each edit reaches its members.

A typeset handle's members with points are its glyphs, whose outlines the build
draws. An edit of control points that would reach them (Manim bends the glyphs'
outlines) is not available yet: the engine's warp (AD8) will carry it. Until then it
is refused before anything changes, naming the member.
"""

from __future__ import annotations

import numpy as np

from palladion.theme import constants as C

from . import manim_math as mm
from .placement import _linear_number


class VectorFamily:
    pre_function_handle_to_anchor_scale_factor = 0.01
    make_smooth_after_applying_functions = False

    def scale(self, scale_factor, scale_stroke: bool = False, *, about_point=None, about_edge=None):
        if scale_stroke:
            self.set_stroke(width=abs(scale_factor) * self.get_stroke_width())
            self.set_stroke(width=abs(scale_factor) * self.get_stroke_width(background=True), background=True)
        return super().scale(scale_factor, about_point=about_point, about_edge=about_edge)

    def rotate(self, angle, axis=C.OUT, *, about_point=None, about_edge=None):
        self.rotate_sheen_direction(_linear_number(angle, "rotate"), axis)
        return super().rotate(angle, axis, about_point=about_point, about_edge=about_edge)

    def rotate_sheen_direction(self, angle, axis=C.OUT, family: bool = True):
        for m in (self.get_family() if family else [self]):
            m.sheen_direction = mm.rotate_vector(m.sheen_direction, angle, axis)
        return self

    def _paths(self, what: str) -> list:
        """The family's members with points, each a path; one that is not is refused
        before anything changes."""
        members = self.family_members_with_points()
        for m in members:
            if not getattr(m, "_PATH", False):
                raise NotImplementedError(f"{what} would edit the outlines of {m!r}, which the build draws: that is "
                                          "not available yet (the engine's warp, C3 AD8, will carry it)")
        return members

    def change_anchor_mode(self, mode: str):
        assert mode in ["jagged", "smooth"], 'mode must be either "jagged" or "smooth"'
        for m in self._paths("change_anchor_mode"):
            m._change_anchor_mode_own(mode)
        return self

    def make_smooth(self):
        return self.change_anchor_mode("smooth")

    def make_jagged(self):
        return self.change_anchor_mode("jagged")

    def scale_handle_to_anchor_distances(self, factor: float):
        for m in self._paths("scale_handle_to_anchor_distances"):
            m._scale_handles_own(factor)
        return self

    def apply_function(self, function, *, about_point=None, about_edge=None):
        """Manim's: `about_point` and `about_edge` are accepted and not used (its
        `VMobject.apply_function` calls `Mobject.apply_function(function)`), so the
        function is applied about the origin."""
        if any(m._T != (None, None, None) for m in self._paths("apply_function")):
            raise TypeError("apply_function maps the points through a Python function, which cannot move a "
                            "path whose position is an expression: a warp does (C3 AD8)")
        factor = self.pre_function_handle_to_anchor_scale_factor
        self.scale_handle_to_anchor_distances(factor)
        self.apply_points_function_about_point(lambda points: np.apply_along_axis(function, 1, points), C.ORIGIN)
        self.scale_handle_to_anchor_distances(1.0 / factor)
        if self.make_smooth_after_applying_functions:
            self.make_smooth()
        return self

    def apply_complex_function(self, function, **kwargs):
        def R3_func(point):
            x, y, z = point
            xy_complex = function(complex(x, y))
            return [xy_complex.real, xy_complex.imag, z]

        return self.apply_function(R3_func, **kwargs)


__all__ = ["VectorFamily"]
