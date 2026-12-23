"""The 3D camera: where it stands, what it sees, and the words beside a thing."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import quaternion_matrix

from .test_solids import now


def seen(view, p) -> np.ndarray:
    """A point through the core camera's own place, turn and angle, as the renderer takes it: looking along its -z."""
    node = view.node
    x, y, z = quaternion_matrix(now(node.rotation)).T @ (np.asarray(p, float) - now(node.translation))
    k = 4 / math.tan(float(now(node.vertical_fov)[0]) / 2) / -z
    return np.array([x * k, y * k])


def test_where_it_stands():
    front = P.Camera(distance=10, azimuth=-90 * P.DEGREES, elevation=0)
    assert np.allclose(now(front.node.translation), (0, -10, 0))
    assert np.allclose(seen(front, (1, 0, 0)) > (0.1, -0.1), True) and np.allclose(seen(front, (0, 0, 1))[0], 0)
    above = P.Camera(look_at=(1, 2, 3), distance=5, azimuth=0, elevation=90 * P.DEGREES)
    assert np.allclose(now(above.node.translation), (1, 2, 8))


def test_a_thing_it_looks_at_is_as_large_as_in_2d():
    view = P.Camera(look_at=(1, 1, 1))
    _, right, up = view._axes()
    p = np.array((1, 1, 1)) + 1.5 * now(right) + 0.5 * now(up)
    assert np.allclose(now(view.project(p)), (1.5, 0.5, 0))


def test_a_point_is_projected_where_the_core_camera_sees_it():
    rng = np.random.default_rng(3)
    for _ in range(40):
        view = P.Camera(look_at=rng.normal(size=3), distance=rng.uniform(6, 20), azimuth=rng.uniform(-7, 7),
                          elevation=rng.uniform(-1.5, 1.5), fov=rng.uniform(0.2, 1.5))
        p = rng.normal(size=3)
        assert np.allclose(now(view.project(p))[:2], seen(view, p), atol=1e-9)
        assert abs(np.linalg.norm(quaternion_matrix(now(view.node.rotation)).T @ (0, 0, 1)) - 1) < 1e-12


def test_what_it_is_given_follows():
    t = P.ValueTracker(0.5)
    view = P.Camera(look_at=P.Sphere(radius=0.2).move_to((0, 0, 1)), azimuth=t.value)
    view.distance = 3 * t.value
    assert float(now([view.distance])[0]) == 1.5 and float(now([view.azimuth])[0]) == 0.5
    view.orbit(1.0)
    assert float(now([view.azimuth])[0]) == 1.5


@pytest.mark.parametrize("stated, says", [(dict(fov=35), "35\\*P.DEGREES"), (dict(distance=0), "above 0"),
                                          (dict(azimuth=math.nan), "a number")])
def test_what_it_cannot_be_is_named(stated, says):
    with pytest.raises(DiagnosticError, match=says):
        P.Camera(**stated)
    with pytest.raises(TypeError, match="look_at"):
        P.Camera().set(zoom=2)


def manim_sees(phi, theta) -> np.ndarray:
    """Where Manim's camera stands from the origin, its angles from the pole and round from x."""
    return np.array([math.sin(phi) * math.cos(theta), math.sin(phi) * math.sin(theta), math.cos(phi)])


def said(call) -> str:
    with pytest.raises(DiagnosticError, match="MANIM_IDIOM") as e:
        call()
    return str(e.value)


def test_manim_s_camera_calls_are_told_in_their_own_numbers():
    from palladion.compat.tests.remedy import remedy

    scene = P.Scene()
    text = said(lambda: scene.set_camera_orientation(phi=75 * P.DEGREES, theta=-45 * P.DEGREES, zoom=0.8, frame_center=(1, 0, 2)))
    remedy(text, "scene.camera.set", scene=scene)
    back = now(scene.camera.node.translation) - (1, 0, 2)
    assert np.allclose(back, 25 * manim_sees(math.radians(75), math.radians(-45)))
    text = said(lambda: scene.move_camera(phi=0.5, theta=1, run_time=3))
    remedy(text, "scene.play", scene=scene)

    assert "run_time=3" in text and "azimuth=57.2958*DEGREES" in text
    text = said(lambda: scene.begin_ambient_camera_rotation(rate=0.2))
    remedy(text, "scene.play", scene=scene)
    assert "orbit(1)" in text and len(scene.to_wire())
    assert "gamma has no counterpart" in said(lambda: scene.set_camera_orientation(phi=0, gamma=1))
    turned = P.ValueTracker(0)
    assert "azimuth=theta" in said(lambda: scene.set_camera_orientation(theta=turned.get_value()))
    assert "elevation=15*DEGREES" in (text := said(lambda: P.Scene().set_camera_orientation(phi=75 * P.DEGREES))) and "azimuth=-90*" in text
    fresh = P.Scene()
    remedy(said(lambda: fresh.stop_ambient_camera_rotation()), "scene.camera.azimuth", scene=fresh, theta=1, rate=0.1, expr=P.expr)
