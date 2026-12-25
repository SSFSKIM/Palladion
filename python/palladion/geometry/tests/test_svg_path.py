"""Shapes written as SVG path data."""

import numpy as np
import pytest

import palladion as P
from palladion.geometry.svg_path import _cubics


def ends(d: str) -> list:
    p = _cubics(d)[:, :2].reshape(-1, 4, 2)
    return [tuple(np.round(v, 6)) for v in (*p[:, 0], p[-1, 3])]


def test_every_command_and_its_short_forms() -> None:
    assert ends("M0 0L1 0 1 1H0V0z") == [(0, 0), (1, 0), (1, 1), (0, 1), (0, 0)]
    assert ends("m1,1l1 0 0 1h-1z") == [(1, 1), (2, 1), (2, 2), (1, 2), (1, 1)]
    assert ends("M.5.5-1e0-.5") == [(.5, .5), (-1, -.5)]
    whole = _cubics("M0 0C1 1 2 1 3 0C4 -1 5 -1 6 0M0 0Q1 2 2 0Q3 -2 4 0")
    assert np.allclose(whole, _cubics("m0 0c1 1 2 1 3 0s2-1 3 0m-6 0q1 2 2 0t2 0"))


def test_an_arc_lies_on_its_ellipse() -> None:
    for large, positive, middle in ((0, 1, (0, 0)), (1, 1, (1, 1)), (0, 0, (1, 1)), (1, 0, (0, 0))):
        p = _cubics(f"M1 0A1 1 0 {large}{positive}0 1")[:, :2]
        at = np.linspace(0, 1, 9)[:, None]
        for a, b, c, d in p.reshape(-1, 4, 2):
            on = (1 - at) ** 3 * a + 3 * at * (1 - at) ** 2 * b + 3 * at ** 2 * (1 - at) * c + at ** 3 * d
            assert np.abs(np.hypot(*(on - middle).T) - 1).max() < 5e-6, (large, positive)
        assert len(p) == 4 * (6 if large else 2)
    assert np.allclose(_cubics("M0 0A2 1 90 0 1 4 0")[-1], (4, 0, 0))  # radii that reach nowhere near grow
    assert np.allclose(_cubics("M-2 0A2 1 0 01 2 0")[[3, 7], :2], [(-2 ** .5, -(.5 ** .5)), (0, -1)])


def test_it_is_a_shape_as_any_other() -> None:
    leaf = P.SVGPath("M 0 -1 C -.9 -.3 -.6 .7 0 1.2 C .6 .7 .9 -.3 0 -1 Z", fill_color=P.GREEN, stroke_width=0)
    assert leaf.get_fill_opacity() == 1 and np.isclose(leaf.get_top()[1], 1.2) and len(leaf.get_all_points()) == 8
    assert len(P.SVGPath("M0 0h1v1zM3 0h1v1z").get_subpaths()) == 2
    assert np.allclose(P.VMobjectFromSVGPath("M0 0L1 1").get_end(), (1, 1, 0))
    for wrong, match in (("L1 1", "begins with a move"), ("M0 0C1 1 2 2", "takes 6 numbers"), ("M0 0 L1 1 k", "where a command"), ("M0 0z1", "where a command")):
        with pytest.raises(ValueError, match=match):
            P.SVGPath(wrong)
