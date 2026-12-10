"""An arrow's own `scale` answered by parts (`Arrow._scaled_copy`, `Arrow._scale_parts`):
each part of the copy (the copy itself is a golden, `v4_line`'s "copy scaled" cases) is
one similarity of the plane of the screen of the same part of the arrow, for the copies
Manim's GrowFromCenter, GrowFromEdge and Indicate take."""

from __future__ import annotations

import numpy as np
import pytest

import palladion.geometry as G
from palladion import expr as X
from palladion.geometry.tests.test_expression_goldens import V, _At

A, B = (-1.5, -0.5, 0.0), (2.0, 1.0, 0.0)
EDITS = [(0.0, {}), (0.5, {}), (1.2, {}), (2.5, {"about_point": (1.0, -1.0, 0.0)}),
         (0.0, {"about_edge": (-1.0, 0.0, 0.0)}), (1.2, {"scale_tips": True})]
ARROWS = [lambda: G.Arrow(A, B), lambda: G.DoubleArrow(A, B), lambda: G.Arrow((0, 0, 0), (0.9, 0.3, 0)),
          lambda: G.Arrow(A, B, path_arc=1.5), lambda: G.Vector((-2.0, 1.0, 0.0)),
          lambda: G.Arrow((0, 0, 1.0), (2.0, 1.0, 1.0))]


def _num(x, at=None) -> float:
    return float(_At(at).value(x, None)) if isinstance(x, X.Expr) else float(x)


def _mapped(points, a, c, at=None) -> np.ndarray:
    re, im = _num(a[0], at), _num(a[1], at)
    cx, cy, cz = (_num(v, at) for v in c)
    pts = np.array([[_num(v, at) for v in p] for p in points])
    return np.stack([re * pts[:, 0] - im * pts[:, 1] + cx, im * pts[:, 0] + re * pts[:, 1] + cy, pts[:, 2] + cz], 1)


@pytest.mark.parametrize("make", ARROWS, ids=["arrow", "double", "short", "curved", "vector", "raised"])
@pytest.mark.parametrize("k,kw", EDITS, ids=[f"{k}{'-' + '-'.join(kw) if kw else ''}" for k, kw in EDITS])
def test_each_part_of_the_scaled_copy_is_one_similarity_of_the_arrows(make, k, kw) -> None:
    arrow = make()
    copy = arrow._scaled_copy(k, **kw)
    expect = make().scale(k, **kw)  # the copy is the arrow's own `scale`, as Manim's animations take it
    np.testing.assert_allclose(np.asarray(copy.get_all_points(), dtype=float),
                               np.asarray(expect.get_all_points(), dtype=float), atol=1e-12)
    parts = arrow._scale_parts(copy)
    assert len(parts) == 1 + arrow.has_tip() + arrow.has_start_tip()
    for part, other, a, c in parts:
        np.testing.assert_allclose(_mapped(part.points, a, c), np.asarray(other.points, dtype=float), atol=1e-9)
        assert other.get_stroke_width() == pytest.approx(
            expect.get_stroke_width() if part is arrow else part.get_stroke_width())


def test_a_grows_start_moved_to_the_centre_is_still_one_similarity_per_part() -> None:
    arrow = G.Arrow(A, B)
    start = arrow._scaled_copy(0.0).move_to(arrow.get_center())
    for part, other, a, c in arrow._scale_parts(start):
        np.testing.assert_allclose(_mapped(part.points, a, c), np.asarray(other.points, dtype=float), atol=1e-9)
    (_, _, line_a, _), (_, _, tip_a, _) = arrow._scale_parts(start)
    assert line_a == (0.0, 0.0)  # the line shrinks to a point; the tip keeps its size, turned
    assert np.hypot(*tip_a) == pytest.approx(1.0)


def test_the_parts_of_an_arrow_whose_end_varies_are_expressions_with_its_values() -> None:
    at = 2.0
    moving, still = G.Arrow(A, (V, 1.0, 0.0)), G.Arrow(A, (at, 1.0, 0.0))
    for k in (0.0, 1.2):
        got = moving._scale_parts(moving._scaled_copy(k))
        want = still._scale_parts(still._scaled_copy(k))
        assert len(got) == len(want) == 2
        for (_, _, a, c), (_, _, a0, c0) in zip(got, want, strict=True):
            np.testing.assert_allclose([_num(v, at) for v in (*a, *c)], [*a0, *c0], atol=1e-9)


def test_an_arrow_out_of_the_plane_of_the_screen_is_refused() -> None:
    arrow = G.Arrow((0, 0, 0), (1, 1, 1))
    with pytest.raises(NotImplementedError, match="leaves the plane of the screen"):
        arrow._scale_parts(arrow._scaled_copy(1.2))


def test_the_arrows_scale_carries_the_mark_and_an_override_does_not() -> None:
    assert G.Arrow.scale.scales_by_parts and G.DoubleArrow.scale.scales_by_parts

    class Mine(G.Arrow):
        def scale(self, factor, **kwargs):
            return super().scale(factor, **kwargs)

    assert not getattr(Mine.scale, "scales_by_parts", False)


def test_a_part_that_is_not_one_similarity_of_the_copys_has_no_map() -> None:
    arrow = G.DoubleArrow((-1.5, -0.5, 0.0), (3.0, 1.0, 0.0))
    for copy in (arrow._scaled_copy(1.2).stretch(2, 1), arrow._scaled_copy(1.2).stretch(2, 1).shift((1e9, 0, 0))):
        line, *tips = arrow._scale_parts(copy)
        np.testing.assert_allclose(_mapped(arrow.points, *line[2:]), np.asarray(copy.points, dtype=float), atol=1e-6)
        assert all(a is None and c is None for _, _, a, c in tips)  # a stretched triangle (far off, too)


def test_a_double_arrow_whose_ends_vary_is_refused_at_scale_0() -> None:
    with pytest.raises(NotImplementedError, match="rounding"):
        G.DoubleArrow(A, (V, 1.0, 0.0))._scaled_copy(0.0)
    single = G.Arrow(A, (V, 1.0, 0.0))
    assert len(single._scale_parts(single._scaled_copy(X.const(0.0)))) == 2  # a constant 0 folds


@pytest.mark.parametrize("make", [lambda: G.Arrow((-1, -0.5, 0.2), (2, 1, 0.2)), lambda: G.Arrow(A, B).flip(),
                                  lambda: G.Arrow(A, B, tip_length=0)], ids=["height", "flipped", "no-tip-length"])
def test_rounding_and_points_are_parts_too(make) -> None:
    arrow = make()
    for part, other, a, c in arrow._scale_parts(arrow._scaled_copy(1.2)):
        np.testing.assert_allclose(_mapped(part.points, a, c), np.asarray(other.points, dtype=float), atol=1e-9)


def test_a_point_made_a_segment_has_no_map_and_a_still_arrow_moves() -> None:
    short = G.Arrow((0, 0, 0), (2, 0, 0), buff=0, tip_length=0.5).scale(0.25)  # its line a point
    copy = short._scaled_copy(1.2)
    line, _ = short._scale_parts(copy)
    if np.ptp(np.asarray(copy.points, dtype=float), axis=0).max() > 1e-6:
        assert line[2] is None
    still = G.Arrow(A, B).scale(0)
    start = still._scaled_copy(0).move_to(still.get_corner((-1, 0, 0)))
    for part, other, a, c in still._scale_parts(start):
        np.testing.assert_allclose(_mapped(part.points, a, c), np.asarray(other.points, dtype=float), atol=1e-9)


def test_a_tip_of_no_length_is_fitted_from_its_width() -> None:
    from palladion.geometry.tips import ArrowTriangleTip

    arrow = G.Arrow(A, B, tip_shape=ArrowTriangleTip, tip_length=0)
    for part, other, a, c in arrow._scale_parts(arrow._scaled_copy(1.2)):
        assert a is not None
        np.testing.assert_allclose(_mapped(part.points, a, c), np.asarray(other.points, dtype=float), atol=1e-9)


def test_a_varying_double_arrow_refuses_scale_0_about_a_point_before_any_edit() -> None:
    arrow = G.DoubleArrow(A, (V, 1.0, 0.0))
    with pytest.raises(NotImplementedError, match="rounding"):
        arrow.scale(0, about_point=(0, 0, 0))
    assert arrow.has_tip() and arrow.has_start_tip()
