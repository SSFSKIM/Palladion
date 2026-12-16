"""A NumberPlane carried by a matrix with the shapes on it (the owner's determinant scenes):
every route Manim accepts builds, or is refused by name with a form that builds.

- `VGroup(plane, ...)`: Manim's coordinate systems are VGroups;
- `ApplyMatrix(M, plane)`: the plane's lines are straight, so the smoothing its
  `make_smooth_after_applying_functions` asks for leaves them as they are;
- `ApplyPointwiseFunction(fA, Group(...))` with an affine `fA`: a Group's handles mapped as
  points and carried agree for an affine map;
- `.animate.apply_function(fA)` and `.animate.apply_matrix(M, about_point=...)` (a shear):
  refused by name, each naming the animation it is, with the builder's arguments."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import (ApplyMatrix, ApplyPointwiseFunction, Circle, Group, NumberPlane, Polygon, Square, VGroup)
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear
from palladion.timeline import Scene, Sequential, Wait

ORIGIN_ = np.array([1.5, -1.2, 0.0])
MX = np.array([[3.0, 1.0], [1.0, 2.0]])


def _plane() -> NumberPlane:
    plane = NumberPlane(x_range=[-6, 6, 1], y_range=[-4, 4, 1], x_length=9, y_length=6,
                        background_line_style={"stroke_width": 1, "stroke_opacity": 0.4})
    return plane.shift(ORIGIN_ - plane.c2p(0, 0))


def _shapes(plane):
    c2p = plane.c2p
    sq = Polygon(c2p(0, 0), c2p(1, 0), c2p(1, 1), c2p(0, 1), fill_opacity=0.25)
    circ = Circle(radius=0.75).move_to(c2p(-2, 1.5))
    return sq, circ


def fA(p):
    v = (p - ORIGIN_)[:2]
    w = MX @ v
    return ORIGIN_ + np.array([w[0], w[1], 0.0])


def _build(animation, *mobjects) -> bytes:
    s = Scene(fps=30)
    s.add(*mobjects)
    s.timeline = Sequential(animation, Wait(1 / 30))
    return s.to_wire()


def test_a_vgroup_holds_a_plane_and_carries_it_by_a_matrix() -> None:
    plane = _plane()
    sq, circ = _shapes(plane)
    moving = VGroup(plane, sq, circ)
    assert moving.submobjects[0] is plane
    _build(ApplyMatrix(MX, moving, about_point=ORIGIN_, run_time=4), moving)


def test_applymatrix_of_a_plane_builds_where_smoothing_keeps_its_lines() -> None:
    plane = _plane()
    assert plane.make_smooth_after_applying_functions
    _build(ApplyMatrix(MX, plane, about_point=ORIGIN_), plane)
    # A square that smooths after functions is rounded by Manim's smoothing: still refused, by name.
    smoothed = Square()
    smoothed.make_smooth_after_applying_functions = True
    with pytest.raises(DiagnosticError, match="MANIM_FORM_UNSUPPORTED.*smoothing changes them"):
        _build(ApplyMatrix(MX, smoothed), smoothed)


def test_an_affine_function_carries_a_group_and_one_that_bends_is_refused_by_name() -> None:
    plane = _plane()
    sq, circ = _shapes(plane)
    moving = Group(plane, sq, circ)
    _build(ApplyPointwiseFunction(fA, moving, run_time=4), moving)
    bend = Group(Square())
    with pytest.raises(DiagnosticError, match=r"MANIM_FORM_UNSUPPORTED.*not a VMobject.*`VGroup\(\*mob\.submobjects\)`") \
            as info:
        _build(ApplyPointwiseFunction(lambda p: np.array([p[0], p[1] + 0.1 * p[0] * p[0], p[2]]), bend), bend)
    assert isinstance(info.value, NotImplementedError)
    mob = Group(Square())  # the same subject again (a shape is on one scene)
    vg = VGroup(*mob.submobjects)  # the remedy as worded
    _build(ApplyPointwiseFunction(lambda p: np.array([p[0], p[1] + 0.1 * p[0] * p[0], p[2]]), vg), vg)


@pytest.mark.parametrize("group", [Group, VGroup])
def test_animate_apply_function_is_refused_naming_applypointwisefunction_which_builds(group) -> None:
    plane = _plane()
    sq, circ = _shapes(plane)
    moving = group(plane, sq, circ)
    with pytest.raises(DiagnosticError) as info:
        moving.animate(run_time=4, rate_func=linear).apply_function(fA)
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and e.file == __file__
    assert "Write `ApplyPointwiseFunction(f, mob, run_time=4, rate_func=linear)` in its place" in str(e)
    _build(ApplyPointwiseFunction(fA, moving, run_time=4, rate_func=linear), moving)


def test_animate_apply_matrix_of_a_shear_names_the_method_and_applymatrix_which_builds() -> None:
    plane = _plane()
    sq, circ = _shapes(plane)
    moving = VGroup(plane, sq, circ)
    with pytest.raises(DiagnosticError) as info:
        moving.animate(run_time=4).apply_matrix(MX, about_point=ORIGIN_)
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and e.file == __file__
    text = str(e)
    assert "`.animate.apply_matrix` of" in text and "update" not in text
    assert "Write `ApplyMatrix([[3, 1], [1, 2]], mob, about_point=(1.5, -1.2, 0), run_time=4)` in its place" in text
    _build(ApplyMatrix([[3, 1], [1, 2]], moving, about_point=(1.5, -1.2, 0), run_time=4), moving)
