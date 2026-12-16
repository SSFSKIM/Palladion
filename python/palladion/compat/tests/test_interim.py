"""The 3D names another child builds (`owners.INTERIM`): until they land, each raises
MANIM_FORM_UNSUPPORTED where an author writes it, naming the form that builds today, and each form,
written as the message words it, builds. The camera's form is checked against the pinned
release's projection (manim/camera/three_d_camera.py of Manim CE 0.20.1:
`ThreeDCamera.generate_rotation_matrix` and `project_points`), its light is in the wire, and
the solids' normals face out (a `ParametricSurface` is drawn on the side `d/du x d/dv` points
to). Nothing here renders a frame."""

from __future__ import annotations

import numpy as np
import pytest

import palladion
from palladion import (BLUE_D, DOWN, LEFT, OUT, PI, RIGHT, TAU, WHITE, Axes, Group, Mobject, ParametricSurface, Square,
                       ValueTracker, normalize, rotation_matrix)
from palladion.compat import owners as O
from palladion.compat import regen
from palladion.compat.idioms import InterimError
from palladion.compat.table import ROWS
from palladion.core import Camera, Light
from palladion.ir import container
from palladion.ir import schema_fb as fb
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
    """`_CAMERA`'s words for the camera, as code."""
    p, t = phi.get_value(), theta.get_value()
    a, b = (t + PI / 2) / 2, p / 2
    cam = Camera(); cam.vertical_fov = 2 * np.arctan(4 / 20); cam.translation = (20 * np.sin(p) * np.cos(t), 20 * np.sin(p) * np.sin(t), 20 * np.cos(p)); cam.rotation = (np.cos(a) * np.sin(b), np.sin(a) * np.sin(b), np.sin(a) * np.cos(b), np.cos(a) * np.cos(b))  # noqa: E501,E702
    return cam


def _lit(scene, cam):
    """`_CAMERA`'s words for the scene's camera and light, as code."""
    scene.add(Mobject(cam))
    s = normalize(9 * DOWN + 7 * LEFT + 10 * OUT); sun = Light(kind="directional"); sun.rotation = tuple(normalize(np.array([-s[1], s[0], 0.0, 1 + s[2]]))); sun.illuminance = 1.5; sky = Light(kind="environment"); sky.illuminance = 1.0; scene.add(Mobject(sun), Mobject(sky))  # noqa: E501,E702
    return sun


def _lights(scene) -> list:
    """The kinds of the Light nodes of the scene's wire, as the schema reads them."""
    pkg = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0)
    comp, out = pkg.Composition(), []
    for j in range(comp.NodesLength()):
        n = comp.Nodes(j)
        if n.KindType() == fb.NodeKind.Light:
            t, light = n.Kind(), fb.Light()
            light.Init(t.Bytes, t.Pos)
            out.append(light.Kind())
    return sorted(out)


def test_the_camera_form_as_worded_builds_moves_and_carries_its_light():
    form = _form("Scene", "move_camera")
    for words in ("cam = Camera(); cam.vertical_fov = 2 * np.arctan(4 / 20); cam.translation = (20 * np.sin(p) * "
                  "np.cos(t), 20 * np.sin(p) * np.sin(t), 20 * np.cos(p)); cam.rotation = (np.cos(a) * np.sin(b), "
                  "np.sin(a) * np.sin(b), np.sin(a) * np.cos(b), np.cos(a) * np.cos(b)); scene.add(Mobject(cam))",
                  "a, b = (t + PI / 2) / 2, p / 2", "p, t = phi.get_value(), theta.get_value()",
                  's = normalize(9 * DOWN + 7 * LEFT + 10 * OUT); sun = Light(kind="directional"); sun.rotation = '
                  "tuple(normalize(np.array([-s[1], s[0], 0.0, 1 + s[2]]))); sun.illuminance = 1.5; sky = "
                  'Light(kind="environment"); sky.illuminance = 1.0; scene.add(Mobject(sun), Mobject(sky))',
                  "adds 0.5 (n.l)^3 to a face's sRGB colour"):
        assert words in form, words
    for key in (("top", "ThreeDScene"), ("Scene", "set_camera_orientation"), ("Scene", "move_camera")):
        assert O._CAMERA in _form(*key), key  # one camera and light, shared
    scene = Scene()
    phi, theta = ValueTracker(68 * PI / 180), ValueTracker(-56 * PI / 180)
    sun = _lit(scene, _camera(phi, theta))
    scene.add(ParametricSurface(lambda u, v: (u, v, 0.0), resolution=(2, 2)))
    r, phi1, theta1 = 1.5, 90 * PI / 180, 0.0
    scene.timeline = Sequential(Parallel(phi.animate(run_time=r).set_value(phi1),
                                         theta.animate(run_time=r).set_value(theta1)))
    assert _lights(scene) == [fb.LightKind.Directional, fb.LightKind.Environment]  # the light is in the wire
    # the sun shines from Manim's light source: its local +Z (towards the light) is that direction
    to_light = _quaternion_matrix(sun.rotation) @ (0, 0, 1)
    np.testing.assert_allclose(to_light, np.array([-7.0, -9.0, 10.0]) / np.sqrt(230.0), atol=1e-12)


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
    _lit(scene, _camera(ValueTracker(1.2), ValueTracker(-1.0)))
    scene.add(*mobjects)
    return scene.to_wire()


def _tube(start, end, r, c, across=OUT):
    """`_TUBE`'s words, as code (`across` RIGHT for a line along OUT)."""
    a = normalize(np.cross(end - start, across))
    b = normalize(np.cross(a, end - start))
    return ParametricSurface(lambda u, v: start + u * (end - start) + r * (np.cos(v) * a + np.sin(v) * b), u_range=(0, 1), v_range=(0, TAU), resolution=(1, 24), fill_color=c), (lambda u, v: start + u * (end - start) + r * (np.cos(v) * a + np.sin(v) * b))  # noqa: E501


def _normal(fn, u, v, h=1e-6) -> np.ndarray:
    """d/du x d/dv of `fn` at (u, v), the side a one-sided ParametricSurface is drawn on."""
    du = (np.asarray(fn(u + h, v), float) - np.asarray(fn(u - h, v), float)) / (2 * h)
    dv = (np.asarray(fn(u, v + h), float) - np.asarray(fn(u, v - h), float)) / (2 * h)
    return np.cross(du, dv)


def _outward(fn, axis_point, axis, samples) -> None:
    """Each sampled normal points away from the axis (the near wall faces a viewer outside)."""
    for u, v in samples:
        p = np.asarray(fn(u, v), float)
        radial = (p - axis_point) - np.dot(p - axis_point, axis) * axis
        assert np.dot(_normal(fn, u, v), radial) > 0, (u, v)


_GRID = [(u, v) for u in (0.1, 0.5, 0.9) for v in np.linspace(0.05, TAU - 0.05, 9)]


def test_the_line3d_form_as_worded_builds_with_its_normals_out():
    form = _form("top", "Line3D")
    assert "`ParametricSurface(lambda u, v: start + u * (end - start) + r * (np.cos(v) * a + np.sin(v) * b), " \
           "u_range=(0, 1), v_range=(0, TAU), resolution=(1, 24), fill_color=c)`" in form
    assert "b = normalize(np.cross(a, end - start))" in form and "leaves out Manim's end discs" in form
    start, end = np.array([-1.0, 0.5, 0.0]), np.array([2.0, 1.0, 1.0])
    tube, fn = _tube(start, end, 0.02, BLUE_D)
    _outward(fn, start, (end - start) / np.linalg.norm(end - start), _GRID)
    assert _built(tube)


def test_the_three_d_axes_form_as_worded_builds_white_and_thin():
    form = _form("top", "ThreeDAxes")
    assert "radius `r = 0.01` in `c = WHITE`" in form and "narrow with distance" in form
    x_range, y_range, z_range = (-6, 6, 1), (-5, 5, 1), (-4, 4, 1)
    z0, (z_min, z_max) = 0, z_range[:2]
    ax = Axes(x_range, y_range, x_length=10.5, y_length=10.5)

    def c2p(x, y, z):
        return ax.c2p(x, y) + (z - z0) * 6.5 / (z_max - z_min) * OUT

    np.testing.assert_allclose(c2p(0, 0, 4), (0, 0, 3.25), atol=1e-12)  # Manim's ThreeDAxes: z 6.5 long over 8
    tubes = []
    for lo, hi, across in [((-6, 0, 0), (6, 0, 0), OUT), ((0, -5, 0), (0, 5, 0), OUT), ((0, 0, -4), (0, 0, 4), RIGHT)]:
        start, end = np.asarray(c2p(*lo), float), np.asarray(c2p(*hi), float)
        tube, fn = _tube(start, end, 0.01, WHITE, across)
        _outward(fn, start, (end - start) / np.linalg.norm(end - start), _GRID)
        tubes.append(tube)
    assert _built(*tubes)


def test_the_cylinder_form_as_worded_builds_with_its_wall_and_both_ends_facing_out():
    r, h, c = 1.0, 2.0, BLUE_D
    cylinder = Group(ParametricSurface(lambda u, v: (r * np.cos(u), r * np.sin(u), v), u_range=(0, TAU), v_range=(-h / 2, h / 2), resolution=(24, 24), fill_color=c), ParametricSurface(lambda s, v: (s * r * np.cos(v), s * r * np.sin(v), h / 2), v_range=(0, TAU), resolution=(1, 24), fill_color=c), ParametricSurface(lambda s, v: (s * r * np.cos(v), -s * r * np.sin(v), -h / 2), v_range=(0, TAU), resolution=(1, 24), fill_color=c))  # noqa: E501
    assert "ParametricSurface(lambda s, v: (s * r * np.cos(v), -s * r * np.sin(v), -h / 2), v_range=(0, TAU), " \
           "resolution=(1, 24), fill_color=c))`" in _form("top", "Cylinder")

    def wall(u, v):
        return (r * np.cos(u), r * np.sin(u), v)

    _outward(wall, np.zeros(3), np.array([0.0, 0.0, 1.0]), [(u, v) for u in np.linspace(0.05, TAU - 0.05, 9)
                                                             for v in (-0.9, 0.0, 0.9)])
    for z, facing in ((h / 2, 1.0), (-h / 2, -1.0)):  # each end faces away from the solid
        def end(s, v, z=z):
            return (s * r * np.cos(v), (1 if z > 0 else -1) * s * r * np.sin(v), z)
        for s_, v in [(0.3, 0.4), (0.8, 2.5), (0.5, 5.0)]:
            assert _normal(end, s_, v)[2] * facing > 0, (z, s_, v)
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
