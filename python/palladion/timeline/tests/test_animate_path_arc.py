"""`.animate(path_arc=...)`: Manim's builder makes a `Transform` whose path is
`path_along_arc(path_arc, path_arc_axis)` (utils/paths.py of 0.20.1), each point carried along
the arc through it and its image. A move, a turn and an even scale are drawn along those arcs,
frame by frame; what no node transform draws along them is refused by name, with a form that
builds."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear
from palladion.theme import constants as C

from .test_animate import played, square


def _rotation(angle: float, axis) -> np.ndarray:
    k = np.asarray(axis, dtype=float) / np.linalg.norm(axis)
    K = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
    return np.identity(3) + math.sin(angle) * K + (1 - math.cos(angle)) * K @ K


def manim_arc(start, end, alpha, arc_angle, axis=C.OUT):
    """Manim's `path_along_arc(arc_angle, axis)(start, end, alpha)` (utils/paths.py, 0.20.1)."""
    if abs(arc_angle) < 0.01:
        return start + alpha * (end - start)
    unit = np.asarray(axis, dtype=float) / np.linalg.norm(axis)
    vects = end - start
    centers = start + 0.5 * vects
    if arc_angle != np.pi:
        centers = centers + np.cross(unit, vects / 2.0) / np.tan(arc_angle / 2)
    return centers + np.dot(start - centers, _rotation(alpha * arc_angle, unit).T)


@pytest.mark.parametrize("arc", [math.pi / 2, -1.3, math.pi])
def test_a_move_along_an_arc_is_manims_at_every_frame(arc) -> None:
    sq = square(at=(-1.0, 0.25))
    p = sq._pts.copy()
    pl = played([sq], sq.animate(path_arc=arc, rate_func=linear).shift((2.0, 1.0, 0.0)))
    for f in (0, 7.5, 15, 22.5, 30):
        want = manim_arc(p, p + (2.0, 1.0, 0.0), f / 30, arc)
        np.testing.assert_allclose(pl.points(sq, f), want, rtol=0, atol=1e-12)


@pytest.mark.parametrize("axis", [C.OUT, C.IN])
def test_a_turn_and_an_even_scale_along_an_arc_are_manims_at_every_frame(axis) -> None:
    sq = square(at=(0.5, -0.5))
    p, c = sq._pts.copy(), sq.get_center()
    turn = _rotation(math.pi / 3, C.OUT)
    q = c + 1.5 * (p - c) @ turn.T  # the chain's end: turned about its centre, then scaled about it
    pl = played([sq], sq.animate(path_arc=-2.0, path_arc_axis=axis, rate_func=linear).rotate(math.pi / 3).scale(1.5))
    for f in (0, 6, 15, 24, 30):
        np.testing.assert_allclose(pl.points(sq, f), manim_arc(p, q, f / 30, -2.0, axis), rtol=0, atol=1e-12)


def test_an_arc_under_the_threshold_is_manims_straight_path() -> None:
    sq = square()
    p = sq._pts.copy()
    pl = played([sq], sq.animate(path_arc=0.005, rate_func=linear).shift((2.0, 0.0, 0.0)))
    np.testing.assert_allclose(pl.points(sq, 15), p + (1.0, 0.0, 0.0), rtol=0, atol=1e-12)


def test_a_stretch_along_an_arc_is_refused_by_name_and_the_morph_it_names_builds() -> None:
    from palladion import ReplacementTransform

    sq = square()
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = TL.Sequential(sq.animate(path_arc=1.0).stretch(2.0, 0))
    with pytest.raises(DiagnosticError, match=r"MANIM_FORM_UNSUPPORTED.*path_arc.*a stretch or a mirror.*"
                                              r"`ReplacementTransform\(mob, target, path_arc=angle\)`"):
        s.to_wire()
    sq = square()
    target = sq.copy()  # the remedy, as worded
    target.stretch(2.0, 0)
    s = TL.Scene(fps=30)
    s.add(sq)
    s.timeline = TL.Sequential(ReplacementTransform(sq, target, path_arc=1.0))
    s.to_wire()


def test_a_path_func_and_an_axis_out_of_the_plane_are_refused_by_name() -> None:
    sq = square()
    with pytest.raises(DiagnosticError, match=r"MANIM_FORM_UNSUPPORTED.*path_func.*`.animate\(path_arc=angle\)`") as e:
        sq.animate(path_func=lambda a, b, t: a)
    assert e.value.file == __file__
    with pytest.raises(DiagnosticError, match="path_arc_axis=OUT"):
        sq.animate(path_arc=1.0, path_arc_axis=(1.0, 0.0, 0.0))
    with pytest.raises(TypeError, match="belongs to another animation"):
        M.VMobject().animate(colour=1)
