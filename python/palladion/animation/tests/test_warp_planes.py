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

import re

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


def bend(p):
    return np.array([p[0] + 0.05 * p[1] * p[1], p[1] + 0.05 * p[0] * p[0], p[2]])


@pytest.mark.parametrize("arc", [0.0, 1.0])
def test_a_function_that_bends_a_plane_is_refused_naming_the_morph_to_its_smoothed_copy_which_builds(arc) -> None:
    """Manim's target is the plane's copy, every point mapped and every line's handles then
    smoothed from its mapped anchors (`VMobject.apply_function`, make_smooth_after_applying_
    functions); the morph to that copy, built as the refusal words it, draws the same frames."""
    from palladion import ReplacementTransform

    plane = _plane()
    named = f"ReplacementTransform(mob, target, run_time=3{', path_arc=1.0' if arc else ''})"
    with pytest.raises(DiagnosticError, match=r"MANIM_FORM_UNSUPPORTED.*smooths its handles.*`target = mob\.copy\(\)`, "
                                              r"then `VGroup\(\*target\.family_members_with_points\(\)\)\."
                                              r"apply_function\(f\)\.make_smooth\(\)`, then `" + re.escape(named)):
        _build(ApplyPointwiseFunction(bend, plane, path_arc=arc), plane)
    mob = _plane()  # the remedy as worded
    target = mob.copy()
    VGroup(*target.family_members_with_points()).apply_function(bend).make_smooth()
    _build(ReplacementTransform(mob, target, run_time=3, path_arc=arc), mob)
    # Manim's target: each line's ends mapped, its handles the smooth ones of its mapped anchors
    lines = list(zip(mob.family_members_with_points(), target.family_members_with_points(), strict=True))
    assert lines
    for m, t in lines:
        a, b = np.asarray(m.points, dtype=float), np.asarray(t.points, dtype=float)
        np.testing.assert_allclose(b[0], bend(a[0]), atol=1e-9)
        np.testing.assert_allclose(b[-1], bend(a[-1]), atol=1e-9)
        if len(a) == 4:  # one curve: two anchors, whose smooth handles are at the thirds
            np.testing.assert_allclose(b[1], (2 * b[0] + b[3]) / 3, atol=1e-9)


def test_a_prepared_plane_bends_as_written_and_ends_on_manims_smoothed_lines() -> None:
    """`prepare_for_nonlinear_transform` cuts the lines so finely that the map's own handles and
    Manim's smoothed ones draw the same lines, to less than half a pixel at 1080p."""
    plane = _plane().prepare_for_nonlinear_transform()
    _build(ApplyPointwiseFunction(bend, plane), plane)
    sent, smoothed = (plane.copy() for _ in range(2))
    for t in (sent, smoothed):
        VGroup(*t.family_members_with_points()).apply_function(bend)
    VGroup(*smoothed.family_members_with_points()).make_smooth()
    for a, b in zip(sent.family_members_with_points(), smoothed.family_members_with_points(), strict=True):
        np.testing.assert_allclose(np.asarray(a.points, float), np.asarray(b.points, float), atol=0.5 * 8 / 1080)


def test_a_plane_not_prepared_is_told_how_to_be() -> None:
    plane = _plane()
    with pytest.raises(DiagnosticError, match=r"`mob\.prepare_for_nonlinear_transform\(\)`.*"
                                              r"`make_smooth_after_applying_functions=False`"):
        _build(ApplyPointwiseFunction(bend, plane), plane)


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


def test_a_flows_refusal_of_a_group_names_the_flows_own_line() -> None:
    """The flow's receiver is asked as its warp is set up, inside the build: the refusal names
    the line that wrote the flow, not the build's caller."""
    from palladion import PhaseFlow

    mob = Group(Square())
    flow, line = PhaseFlow(lambda p: np.array([1.0, 0.0, 0.0]), mob), _line()
    with pytest.raises(DiagnosticError, match=r"MANIM_FORM_UNSUPPORTED: PhaseFlow: .* is not a VMobject") as info:
        _build(flow, mob)
    assert (info.value.file, info.value.line) == (__file__, line)


def _line() -> int:
    import inspect

    return inspect.currentframe().f_back.f_lineno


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


def test_the_copy_replays_what_the_timeline_did_before_the_warp() -> None:
    """The refusal says the copy is of the plane as authored: after `plane.animate.shift(v)`,
    Manim's target is the shifted plane mapped, so the remedy shifts the copy first; the morph
    then ends at f(p + v), not f(p)."""
    from palladion import RIGHT, ReplacementTransform

    plane = _plane()
    s = Scene(fps=30)
    s.add(plane)
    s.timeline = Sequential(plane.animate.shift(RIGHT), ApplyPointwiseFunction(bend, plane))
    with pytest.raises(DiagnosticError, match=r"The copy is of mob as authored.*after `mob\.animate\.shift\(v\)`, "
                                              r"`target = mob\.copy\(\)\.shift\(v\)`"):
        s.to_wire()
    plane = _plane()  # the remedy as worded, the shift replayed on the copy
    target = plane.copy().shift(RIGHT)
    VGroup(*target.family_members_with_points()).apply_function(bend).make_smooth()
    s = Scene(fps=30)
    s.add(plane)
    s.timeline = Sequential(plane.animate.shift(RIGHT), ReplacementTransform(plane, target, run_time=3))
    s.to_wire()
    for m, t in zip(plane.family_members_with_points(), target.family_members_with_points(), strict=True):
        a = np.asarray(m.points, dtype=float) + RIGHT  # where the line stands when the warp begins
        np.testing.assert_allclose(np.asarray(t.points, dtype=float)[0], bend(a[0]), atol=1e-9)
        np.testing.assert_allclose(np.asarray(t.points, dtype=float)[-1], bend(a[-1]), atol=1e-9)


def test_the_written_forms_of_applymatrix_and_applycomplexfunction_carry_their_arguments_and_build() -> None:
    """The remedy names each class's own map, its run time exactly (2/3 s stays 20 frames on
    Manim's clock), a rate function it cannot name as the same one passed again, and the lag
    and reversal given; each built as worded."""
    from palladion import ApplyComplexFunction, ReplacementTransform

    def ease(a):
        return a * a

    square = Square()
    square.make_smooth_after_applying_functions = True
    with pytest.raises(DiagnosticError) as info:
        _build(ApplyMatrix(MX, square, about_point=ORIGIN_, run_time=2 / 3, rate_func=ease, lag_ratio=0.25,
                           reverse_rate_function=True), square)
    text = str(info.value)
    form = ("`VGroup(*target.family_members_with_points()).apply_function(lambda p: np.dot(p - np.array([1.5, -1.2, "
            "0]), np.array([[3, 1, 0], [1, 2, 0], [0, 0, 1]]).T) + np.array([1.5, -1.2, 0])).make_smooth()`, then "
            "`ReplacementTransform(mob, target, run_time=0.6666666666666666, rate_func=rate_func, lag_ratio=0.25, "
            "reverse_rate_function=True)`")
    assert form in text and "rate_func being the rate function given to ApplyMatrix" in text, text
    square = Square()  # the remedy as worded
    square.make_smooth_after_applying_functions = True
    target = square.copy()
    VGroup(*target.family_members_with_points()).apply_function(
        lambda p: np.dot(p - np.array([1.5, -1.2, 0]), np.array([[3, 1, 0], [1, 2, 0], [0, 0, 1]]).T)
        + np.array([1.5, -1.2, 0])).make_smooth()
    _build(ReplacementTransform(square, target, run_time=0.6666666666666666, rate_func=ease, lag_ratio=0.25,
                                reverse_rate_function=True), square)

    def cube(z):
        return z * z * z / 40

    plane = _plane()
    with pytest.raises(DiagnosticError) as info:
        _build(ApplyComplexFunction(cube, plane, rate_func=linear), plane)
    text = str(info.value)
    assert ("`VGroup(*target.family_members_with_points()).apply_complex_function(f).make_smooth()`, then "
            "`ReplacementTransform(mob, target, run_time=1, rate_func=linear)`") in text, text
    plane = _plane()  # the remedy as worded
    target = plane.copy()
    VGroup(*target.family_members_with_points()).apply_complex_function(cube).make_smooth()
    _build(ReplacementTransform(plane, target, run_time=1, rate_func=linear), plane)
