"""Copies on a drawing follow its frame; a replacement outline is not the same line."""

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d.tests.test_strewn import drawn


@pytest.mark.parametrize("light", [False, True])
def test_a_new_outline_does_not_leave_the_copies_on_the_old_line(light):
    path = P.Line(P.LEFT, P.RIGHT, key="road")
    rows = P.Rows.along(path, 3)
    path.set_points_as_corners([P.LEFT, P.UP, P.RIGHT])
    beads = P.Copies(P.PointSource() if light else P.Sphere(radius=.1), rows)
    s = P.Scene()
    s.add(path, beads)
    with pytest.raises(DiagnosticError, match="Rows.along.*road.*set_points_as_corners.*Curve3D"):
        s.to_wire()


def test_a_warp_is_refused_when_the_copies_reach_it():
    path = P.Line(P.LEFT, P.RIGHT)
    beads = P.Copies(P.Sphere(radius=.1), P.Rows.along(path, 3))
    s = P.Scene()
    s.add(path, beads)
    s.wait(1)
    s.play(P.Homotopy(lambda x, y, z, t: (x, y + x*x*t, z), path))
    s.to_wire(at=.5)
    with pytest.raises(DiagnosticError, match="Rows.along.*Line.*Homotopy.*Curve3D"):
        s.to_wire()


def test_placing_a_drawing_after_choosing_the_rows_moves_its_copies_too():
    path = P.Line(P.LEFT, P.RIGHT)
    beads = P.Copies(P.Sphere(radius=.1), P.Rows.along(path, 3))
    path.rotate(P.PI / 2).scale(2).shift(P.RIGHT)
    s = P.Scene()
    s.add(path, beads)
    s.wait(1)
    s.play(path.animate.shift(P.LEFT))
    for film in (drawn(s, beads), drawn(s, beads, at=0)):
        np.testing.assert_allclose([p for p, _ in film], [(1, -2, 0), (1, 0, 0), (1, 2, 0)], atol=1e-6)
        np.testing.assert_allclose(film[1][1][:, 0], 2 * P.UP, atol=1e-6)


def test_a_drawing_already_above_the_plane_can_turn_in_space():
    path = P.Line(P.LEFT, P.RIGHT).shift(P.OUT)
    beads = P.Copies(P.Sphere(radius=.1), P.Rows.along(path, 3))
    path.rotate(P.PI / 2, P.UP, about_point=P.ORIGIN)
    s = P.Scene()
    s.add(path, beads)
    np.testing.assert_allclose([p for p, _ in drawn(s, beads)], [(1, 0, 1), (1, 0, 0), (1, 0, -1)], atol=1e-6)


@pytest.mark.parametrize("change", [P.Transform, P.ReplacementTransform])
def test_a_morph_changes_the_line_only_once_it_starts(change):
    path = P.Circle()
    beads = P.Copies(P.Sphere(radius=.1), P.Rows.along(path, 5))
    s = P.Scene()
    s.add(path, beads)
    s.wait(1)
    s.play(change(path, P.Square()))
    s.to_wire(at=.5)
    for frame in ({}, {"at": 1.5}):
        with pytest.raises(DiagnosticError, match="Rows.along.*Circle.*Transform.*Curve3D"):
            s.to_wire(**frame)


def test_a_copy_of_both_depends_on_its_own_drawing():
    path = P.Line(P.LEFT, P.RIGHT)
    beads = P.Copies(P.Sphere(radius=.1), P.Rows.along(path, 3))
    other = P.Group(path, beads).copy()
    path.set_points_as_corners([P.LEFT, P.UP, P.RIGHT])
    s = P.Scene()
    s.add(other)
    s.to_wire()
    other[0].set_points_as_corners([P.LEFT, P.DOWN, P.RIGHT])
    with pytest.raises(DiagnosticError, match="Rows.along.*Line.*Curve3D"):
        s.to_wire()


def test_a_drawing_may_change_after_its_copies_are_gone():
    path = P.Line(P.LEFT, P.RIGHT)
    beads = P.Copies(P.Sphere(radius=.1), P.Rows.along(path, 3))
    s = P.Scene()
    s.add(path, beads)
    s.wait(1)
    s.remove(beads)
    s.play(P.ReplacementTransform(path, P.Circle()))
    s.to_wire()
