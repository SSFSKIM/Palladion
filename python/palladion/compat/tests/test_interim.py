"""The 3D names another child builds (`owners.INTERIM`): until they land, each raises
MANIM_FORM_UNSUPPORTED where an author writes it, naming the form that builds today, and each form,
written as the message words it, builds. The camera's form is checked against the pinned
release's projection (manim/camera/three_d_camera.py of Manim CE 0.20.1:
`ThreeDCamera.generate_rotation_matrix` and `project_points`)."""

from __future__ import annotations

import numpy as np
import pytest

import palladion
from palladion import (OUT, PI, RIGHT, TAU, Axes, Group, Mobject, ParametricSurface, Square, ValueTracker, normalize,
                       rotation_matrix)
from palladion.compat import owners as O
from palladion.compat import regen
from palladion.compat.idioms import InterimError
from palladion.compat.table import ROWS
from palladion.core import Camera
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Parallel, Scene, Sequential


def _raises(op, *needles) -> DiagnosticError:
    with pytest.raises(DiagnosticError) as info:
        op()
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and (e.file, e.line) == (__file__, op.__code__.co_firstlineno), str(e)
    for n in needles:
        assert n in str(e), str(e)
    return e


def _form(receiver: str, name: str) -> str:
    return O.INTERIM[(receiver, name)]


_THREE_D = [("top", "ThreeDScene"), ("top", "ThreeDAxes"), ("top", "Line3D"), ("top", "Cylinder"),
             ("Scene", "set_camera_orientation"), ("Scene", "move_camera"), ("Scene", "add_fixed_in_frame_mobjects"),
             ("Scene", "add_fixed_orientation_mobjects")]


def test_each_3d_name_is_an_interim_row_where_it_is_written():
    rows = {(r.receiver, r.name): r for r in ROWS}
    for key in _THREE_D:
        r = rows[key]
        assert r.check == "interim" and r.form == O.INTERIM[key] and r.form.startswith("not built yet; "), r
    assert rows[("top", "ThreeDAxes")].child == "V7"  # a C3 row keeps its child
    assert rows[("top", "Line3D")].child == "C5" and rows[("Scene", "move_camera")].child == "C5"


def test_the_names_raise_and_the_scene_methods_are_absent_to_a_probe():
    _raises(lambda: palladion.ThreeDScene(), "scene = Scene()", "cam = Camera()")
    _raises(lambda: palladion.ThreeDAxes(), "Axes(x_range, y_range, x_length=10.5, y_length=10.5).c2p(x, y)")
    _raises(lambda: palladion.Line3D((0, 0, 0), (1, 0, 0)), "resolution=(1, 24)")
    _raises(lambda: palladion.Cylinder(), "Group(ParametricSurface(")
    s = Scene()
    _raises(lambda: s.set_camera_orientation(phi=1.0, theta=0.5), "cam.rotation = (")
    _raises(lambda: s.move_camera(phi=1.0), "Parallel(phi.animate(run_time=r).set_value(phi1)")
    _raises(lambda: s.add_fixed_in_frame_mobjects(Square()), "`scene.add(*mobjects)`")
    _raises(lambda: s.add_fixed_orientation_mobjects(Square()), "mob.move_to(np.array([q[0], q[1], 0])")
    assert not hasattr(s, "set_camera_orientation") and not hasattr(s, "move_camera")
    with pytest.raises(InterimError):
        s.add_fixed_in_frame_mobjects


def test_deleting_an_entry_restores_the_classifications_row(monkeypatch):
    monkeypatch.setattr(O, "INTERIM", {k: v for k, v in O.INTERIM.items() if k not in _THREE_D})
    rows = {(r.receiver, r.name): r for r in regen.generate()}
    assert rows[("top", "ThreeDAxes")].check == "construct" and rows[("top", "ThreeDAxes")].child == "V7"
    assert ("top", "ThreeDScene") not in rows and ("top", "Line3D") not in rows
    assert ("Scene", "move_camera") not in rows


def test_an_interim_name_the_classification_does_not_place_is_refused(monkeypatch):
    monkeypatch.setattr(O, "INTERIM", {("top", "NoSuchManimName"): "not built yet; x"})
    with pytest.raises(regen.Unplaced, match="NoSuchManimName"):
        regen.generate()


# -- the forms, as worded ---------------------------------------------------------------------

def _camera(phi, theta):
    """`_CAMERA`'s words, as code."""
    p, t = phi.get_value(), theta.get_value()
    a, b = (t + PI / 2) / 2, p / 2
    cam = Camera(); cam.vertical_fov = 2 * np.arctan(4 / 20); cam.translation = (20 * np.sin(p) * np.cos(t), 20 * np.sin(p) * np.sin(t), 20 * np.cos(p)); cam.rotation = (np.cos(a) * np.sin(b), np.sin(a) * np.sin(b), np.sin(a) * np.cos(b), np.cos(a) * np.cos(b))  # noqa: E501,E702
    return cam


def test_the_camera_form_as_worded_builds_and_moves():
    form = _form("Scene", "move_camera")
    for words in ("cam = Camera(); cam.vertical_fov = 2 * np.arctan(4 / 20); cam.translation = (20 * np.sin(p) * "
                  "np.cos(t), 20 * np.sin(p) * np.sin(t), 20 * np.cos(p)); cam.rotation = (np.cos(a) * np.sin(b), "
                  "np.sin(a) * np.sin(b), np.sin(a) * np.cos(b), np.cos(a) * np.cos(b)); scene.add(Mobject(cam))",
                  "a, b = (t + PI / 2) / 2, p / 2", "p, t = phi.get_value(), theta.get_value()"):
        assert words in form, words
    scene = Scene()
    phi, theta = ValueTracker(68 * PI / 180), ValueTracker(-56 * PI / 180)
    cam = _camera(phi, theta)
    scene.add(Mobject(cam), ParametricSurface(lambda u, v: (u, v, 0.0), resolution=(2, 2)))
    r, phi1, theta1 = 1.5, 90 * PI / 180, 0.0
    scene.timeline = Sequential(Parallel(phi.animate(run_time=r).set_value(phi1),
                                         theta.animate(run_time=r).set_value(theta1)))
    assert scene.to_wire()


def _quaternion_matrix(q) -> np.ndarray:
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _manim_rotation(phi, theta, gamma=0.0) -> np.ndarray:
    """`ThreeDCamera.generate_rotation_matrix`: rotation_about_z(gamma) . Rx(-phi) . rotation_about_z(-theta - 90°)."""
    def rz(a):
        return np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]])
    c, s = np.cos(-phi), np.sin(-phi)
    rx = np.array([[1, 0, 0], [0, c, -s], [0, s, c]])
    return rz(gamma) @ rx @ rz(-theta - PI / 2)


@pytest.mark.parametrize("phi, theta", [(68, -56), (88, -90), (90, -16), (90, 0), (30, 120)])
def test_the_camera_form_projects_as_manims_three_d_camera(phi, theta):
    phi, theta = phi * PI / 180, theta * PI / 180
    cam = _camera(ValueTracker(phi), ValueTracker(theta))
    p, t = phi, theta  # the trackers' values before the timeline
    a, b = (t + PI / 2) / 2, p / 2
    q = (np.cos(a) * np.sin(b), np.sin(a) * np.sin(b), np.sin(a) * np.cos(b), np.cos(a) * np.cos(b))
    eye = np.array((20 * np.sin(p) * np.cos(t), 20 * np.sin(p) * np.sin(t), 20 * np.cos(p)))
    assert cam.vertical_fov == pytest.approx(2 * np.arctan(4 / 20))
    M, R = _quaternion_matrix(q), _manim_rotation(phi, theta)
    np.testing.assert_allclose(M, R.T, atol=1e-14)
    np.testing.assert_allclose(eye, R.T @ (0, 0, 20), atol=1e-13)
    # The camera looks down its local -Z: a point's view coordinates, through the lens, land
    # where Manim's `project_points` puts it (frame units, 4 = half the frame's height).
    rng = np.random.default_rng(7)
    for x in rng.uniform(-3, 3, (16, 3)):
        v = M.T @ (x - eye)
        screen = v[:2] / -v[2] * 4 / np.tan(np.arctan(4 / 20))
        rx = R @ x
        np.testing.assert_allclose(screen, rx[:2] * 20 / (20 - rx[2]), atol=1e-12)


def _built(*mobjects) -> bytes:
    scene = Scene()
    scene.add(*mobjects, Mobject(_camera(ValueTracker(1.2), ValueTracker(-1.0))))
    return scene.to_wire()


def _tube(start, end, r=0.02, across=OUT):
    """`_TUBE`'s words, as code (`across` RIGHT for a line along OUT)."""
    a = normalize(np.cross(end - start, across))
    b = normalize(np.cross(end - start, a))
    return ParametricSurface(lambda u, v: start + u * (end - start) + r * (np.cos(v) * a + np.sin(v) * b), u_range=(0, 1), v_range=(0, TAU), resolution=(1, 24))  # noqa: E501


def test_the_line3d_form_as_worded_builds():
    assert "ParametricSurface(lambda u, v: start + u * (end - start) + r * (np.cos(v) * a + np.sin(v) * b), " \
           "u_range=(0, 1), v_range=(0, TAU), resolution=(1, 24))" in _form("top", "Line3D")
    assert _built(_tube(np.array([-1.0, 0.5, 0.0]), np.array([2.0, 1.0, 1.0])))


def test_the_three_d_axes_form_as_worded_builds():
    x_range, y_range, z_range = (-6, 6, 1), (-5, 5, 1), (-4, 4, 1)
    z0, (z_min, z_max) = 0, z_range[:2]
    ax = Axes(x_range, y_range, x_length=10.5, y_length=10.5)

    def c2p(x, y, z):
        return ax.c2p(x, y) + (z - z0) * 6.5 / (z_max - z_min) * OUT

    np.testing.assert_allclose(c2p(0, 0, 4), (0, 0, 3.25), atol=1e-12)  # Manim's ThreeDAxes: z 6.5 long over 8
    tubes = [_tube(np.asarray(c2p(*lo), float), np.asarray(c2p(*hi), float), across=across)
             for lo, hi, across in [((-6, 0, 0), (6, 0, 0), OUT), ((0, -5, 0), (0, 5, 0), OUT),
                                    ((0, 0, -4), (0, 0, 4), RIGHT)]]
    assert _built(*tubes)


def test_the_cylinder_form_as_worded_builds():
    r, h = 1.0, 2.0
    cylinder = Group(ParametricSurface(lambda u, v: (r * np.cos(v), r * np.sin(v), u), u_range=(-h / 2, h / 2), v_range=(0, TAU), resolution=(24, 24)), *[ParametricSurface(lambda s, v, z=z: (s * r * np.cos(v), s * r * np.sin(v), z), v_range=(0, TAU), resolution=(1, 24)) for z in (-h / 2, h / 2)])  # noqa: E501
    assert "v_range=(0, TAU), resolution=(1, 24)) for z in (-h / 2, h / 2)])" in _form("top", "Cylinder")
    assert _built(cylinder)


def test_the_fixed_forms_as_worded_build():
    phi, theta = 68 * PI / 180, -56 * PI / 180
    mob = Square(0.3).move_to((2.0, -1.0, 1.5))
    p = mob.get_center()
    R = rotation_matrix(-phi, RIGHT) @ rotation_matrix(-theta - PI / 2, OUT)
    q = R @ mob.get_center()
    mob.move_to(np.array([q[0], q[1], 0]) * 20 / (20 - q[2]))
    rq = _manim_rotation(phi, theta) @ p  # Manim's projection of its centre
    np.testing.assert_allclose(mob.get_center()[:2], rq[:2] * 20 / (20 - rq[2]), atol=1e-12)
    mobjects = [Square()]
    scene = Scene()
    scene.add(*mobjects)  # add_fixed_in_frame_mobjects' form
    scene.add(mob)
    assert scene.to_wire()
