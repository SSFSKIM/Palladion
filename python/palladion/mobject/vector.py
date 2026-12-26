"""What Manim's `VMobject` does to its whole family, shared by every handle Manim calls a
VMobject: a path, a `VGroup` and a typeset handle (C3 AD2, AD4; Z4).

Ported from `manim/mobject/types/vectorized_mobject.py` of Manim CE 0.20.1 (MIT: the
licences of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file). Manim's `VGroup` and `MathTex` are
VMobjects and inherit these: a scale that scales strokes, a turn that turns the sheen
direction, and the edits of control points over `family_members_with_points()`
(smoothing, handle scaling, a function of the points). A collection owns no geometry
here either: each edit reaches its members.

A typeset handle's members with points are its glyphs, whose outlines the build
draws. Of the edits of control points that would reach them (Manim bends the glyphs'
outlines), `apply_function` and `make_smooth` are a warp at the scene's start (AD8;
`Typeset._base_warp_entry`); the others are refused before anything changes, naming the
member.
"""

from __future__ import annotations

import numpy as np

from palladion.theme import constants as C

from . import manim_math as mm
from .frame import mul
from .placement import _direction, plain_scale
from .values import fold, is_expr


class VectorFamily:
    pre_function_handle_to_anchor_scale_factor = 0.01
    make_smooth_after_applying_functions = False

    # The transform first, the style after: every refusal of the transform (an expression
    # on a constant path, a captured operand) comes before anything is written.
    @plain_scale  # the stroke only where asked (`scale_stroke`), which put_start_and_end_on does not
    def scale(self, scale_factor, scale_stroke: bool = False, *, about_point=None, about_edge=None):
        if scale_stroke:
            k = abs(fold(scale_factor))
            widths = mul(k, self.get_stroke_width()), mul(k, self.get_stroke_width(background=True))
        super().scale(scale_factor, about_point=about_point, about_edge=about_edge)
        if scale_stroke:
            self.set_stroke(width=widths[0])
            self.set_stroke(width=widths[1], background=True)
        return self

    def rotate(self, angle, axis=C.OUT, *, about_point=None, about_edge=None):
        super().rotate(angle, axis, about_point=about_point, about_edge=about_edge)
        a = fold(angle)  # by a value: the direction, which nothing draws, stays a number
        return self if is_expr(a) else self.rotate_sheen_direction(float(a), axis)

    def rotate_sheen_direction(self, angle, axis=C.OUT, family: bool = True):
        axis = _direction(axis)
        turn = None  # one for all of the family
        for m in (self.get_family() if family else [self]):
            if len(d := m.sheen_direction) != 3:
                m.sheen_direction = mm.rotate_vector(d, angle, axis)
                continue
            if turn is None:
                turn = mm.rotation_matrix(angle, axis)
            m.sheen_direction = turn @ d
        return self

    def change_anchor_mode(self, mode: str):
        assert mode in ["jagged", "smooth"], 'mode must be either "jagged" or "smooth"'
        if mode == "jagged":
            for m in self._path_members("change_anchor_mode"):
                m._change_anchor_mode_own(mode)
            return self
        paths, warped = self._warp_members("change_anchor_mode")
        entries = [m._base_warp_entry(None, "make_smooth") for m in warped]  # each refuses before anything changes
        for m in paths:
            m._change_anchor_mode_own(mode)
        for m, e in zip(warped, entries, strict=True):
            m._add_base_warp(e)
        return self

    def make_smooth(self):
        return self.change_anchor_mode("smooth")

    def make_jagged(self):
        return self.change_anchor_mode("jagged")

    def scale_handle_to_anchor_distances(self, factor: float):
        for m in self._path_members("scale_handle_to_anchor_distances"):
            m._scale_handles_own(factor)
        return self

    def apply_function(self, function, *, about_point=None, about_edge=None):
        """Manim's: `about_point` and `about_edge` are accepted and not used (its
        `VMobject.apply_function` calls `Mobject.apply_function(function)`), so the
        function is applied about the origin."""
        paths, warped = self._warp_members("apply_function")
        placed = [m for m in paths if m._live or m._T != (None, None, None)]  # by a value: the points are its scene's
        if placed and warped:
            raise TypeError(f"apply_function: {placed[0]!r} follows a value, and {warped[0]!r} beside it is bent at the "
                            "scene's start, by numbers: map the two apart")
        factor = self.pre_function_handle_to_anchor_scale_factor

        def mapped(points):
            return np.apply_along_axis(function, 1, points) if points.dtype != object else \
                np.array([[*function(p)] for p in points], dtype=object)

        if placed:
            self.scale_handle_to_anchor_distances(factor)
            for m in paths:
                m.set_points(mapped(m.points))
            self.scale_handle_to_anchor_distances(1.0 / factor)
        elif not warped:
            self.scale_handle_to_anchor_distances(factor)
            self.apply_points_function_about_point(mapped, C.ORIGIN)
            self.scale_handle_to_anchor_distances(1.0 / factor)
        else:  # the paths' own points here, the outlines' by the warp at the scene's start
            if factor != 0.01:
                raise NotImplementedError(f"apply_function: {self!r} pulls its handles to {factor} of their distance "
                                          "before the map, and the warp at the scene's start carries the outlines' "
                                          "at Manim's 0.01")
            entries = [m._base_warp_entry(function, "apply_function") for m in warped]
            points = [m._function_mapped(mapped, factor) for m in paths]  # all refused before any is written
            for m, p in zip(paths, points, strict=True):
                m._set_function_mapped(p)
            for m, e in zip(warped, entries, strict=True):
                m._add_base_warp(e)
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
