"""A pair `(x, y)` is a point wherever a point is taken: what is made or moved by pairs is what the points at z = 0 make."""

import numpy as np
import pytest

import palladion as P

A, B, D = (1, 2), (2, 1), (-1, .5)
SQ = lambda: P.Square().shift((.3, .1, 0))  # noqa: E731
LINE = lambda: P.Line((0, 0, 0), (1, .5, 0))  # noqa: E731

TAKEN = {
    "Line": lambda p: P.Line(p(A), p(B)), "Line from an object": lambda p: P.Line(SQ(), p(A)),
    "Arrow": lambda p: P.Arrow(p(A), p(B)), "Dot": lambda p: P.Dot(p(A)), "Polygon": lambda p: P.Polygon(p(A), p(B), p(D)),
    "Arc": lambda p: P.Arc(arc_center=p(A)), "ArcBetweenPoints": lambda p: P.ArcBetweenPoints(p(A), p(B)),
    "of a radius": lambda p: P.ArcBetweenPoints(p(A), p(B), radius=2), "CurvedArrow": lambda p: P.CurvedArrow(p(A), p(B)),
    "ArcPolygon": lambda p: P.ArcPolygon(p(A), p(B), p(D)), "CubicBezier": lambda p: P.CubicBezier(p(A), p(B), p(D), p(A)),
    "three points": lambda p: P.Circle.from_three_points(p(A), p(B), p(D)),
    "BraceBetweenPoints": lambda p: P.BraceBetweenPoints(p(A), p(B)),
    "move_to": lambda p: SQ().move_to(p(A)), "shift": lambda p: SQ().shift(p(A), p(B)), "next_to": lambda p: SQ().next_to(p(A), p((0, 1))),
    "align_to": lambda p: SQ().align_to(p(A), p((0, 1))), "rotate": lambda p: SQ().rotate(1, about_point=p(A)),
    "rotate about an edge": lambda p: SQ().rotate(1, about_edge=p((1, 0))), "scale": lambda p: SQ().scale(2, about_point=p(A)),
    "stretch": lambda p: SQ().stretch(2, 0, about_point=p(A)), "flip": lambda p: SQ().flip(p((1, 0)), about_point=p(A)),
    "to_edge": lambda p: SQ().to_edge(p((1, 0))), "apply_matrix": lambda p: SQ().apply_matrix([[1, 1], [0, 1]], about_point=p(A)),
    "arrange": lambda p: P.VGroup(SQ(), P.Dot()).arrange(p((0, -1))),
    "put_start_and_end_on": lambda p: LINE().put_start_and_end_on(p(A), p(B)), "arc centre": lambda p: P.Arc().move_arc_center_to(p(A)),
    "corners": lambda p: LINE().set_points_as_corners([p(A), p(B), p(D)]), "smoothly": lambda p: LINE().set_points_smoothly([p(A), p(B), p(D)]),
    "set_points": lambda p: LINE().set_points([p(A), p(B), p(D), p(A)]),
    "a path by hand": lambda p: LINE().start_new_path(p(A)).add_line_to(p(B)).add_cubic_bezier_curve_to(p(A), p(B), p(D)).add_smooth_curve_to(p(A)),
    "lines of axes": lambda p: P.Axes().get_lines_to_point(p(A)),
}
READ = {
    "projection": lambda p: LINE().get_projection(p(A)), "interpolate": lambda p: P.interpolate(p(A), (1, 1, 0), .5),
    "line_intersection": lambda p: P.line_intersection((p(A), p(B)), (p(D), p(A))),
    "a number line's number": lambda p: P.NumberLine().point_to_number(p(A)), "axes' coordinates": lambda p: P.Axes().p2c(p(A)),
    "boundary": lambda p: SQ().get_boundary_point(p((1, 0))), "a share": lambda p: LINE().proportion_from_point(p((0, 0))),
}


def three(v) -> tuple:
    return (*v, 0)


@pytest.mark.parametrize("name", TAKEN)
def test_what_a_pair_makes_the_point_makes(name) -> None:
    def rows(x):
        return [np.asarray(m.points, float) for m in x.get_family() if len(getattr(m, "_pts", ()))]

    for got, want in zip(rows(TAKEN[name](tuple)), rows(TAKEN[name](three)), strict=True):
        np.testing.assert_array_equal(got, want)


@pytest.mark.parametrize("name", READ)
def test_what_a_pair_is_answered_the_point_is(name) -> None:
    np.testing.assert_array_equal(np.asarray(READ[name](tuple), float), np.asarray(READ[name](three), float))


def test_a_pair_of_values_is_a_point() -> None:
    k = P.ValueTracker(1.)
    x = P.Square().move_to((k.value, 2))
    assert P.Line((k.value, 0), (1, 1)).get_start()[2] == 0 and x.get_center()[1] == 2


def test_animations_take_pairs(pld_ir) -> None:
    s = P.Scene(fps=10)
    x = P.Square()
    s.add(x)
    s.play(x.animate.move_to(A).rotate(1, about_point=B), P.Flash(A))
    s.play(P.Rotate(x, 1, about_point=A), P.FocusOn(B))
    s.play(P.ApplyWave(x, direction=(1, 0)))
    s.play(P.ApplyMatrix([[1, 1], [0, 1]], x, about_point=A))
    s.play(P.FadeOut(x, shift=(0, 1)))
    s.to_wire()
