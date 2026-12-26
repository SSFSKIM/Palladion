"""Round things that the camera comes near are cut finer (`three_d/roundness.py`)."""

import numpy as np
import pytest

import palladion as P
from palladion.three_d import roundness, shapes


def _sides(scene, *things) -> list:
    """How many triangles each of `things` is handed over as."""
    got, refine = [], roundness.refine

    def look(compiler):
        refine(compiler)
        got[:] = [len(t.node.mesh[1]) // 3 if t.node.mesh is not None else t.node.samples[1] - 1 for t in things]

    roundness.refine = look
    try:
        scene.to_wire()
    finally:
        roundness.refine = refine
    return got


def _rod(n: int) -> int:
    return 4 * n  # a cylinder's triangles: two of its side, one of each end


def test_what_stands_by_the_camera_is_cut_finer_and_the_rest_is_not():
    near, far = P.Line3D((0, 0, 0), (0, 0, 2), thickness=.03), P.Line3D((0, 30, 0), (0, 30, 2), thickness=.03)
    s = P.Scene(camera=P.Camera(at=(0, -.5, 1.6), look_at=(0, 30, 1.6)))
    s.add(near, far)
    a, b = _sides(s, near, far)
    assert b == _rod(shapes.sides_for(.03))
    assert a == _rod(shapes.sides_for(.03, 2160 / 8 * 20 / .47))  # the fov as made, and the way to its side
    assert len(near.node.mesh[1]) // 3 == b  # and the script's own is as it was


def test_the_camera_comes_near():
    ball = P.Sphere(radius=.05)
    s = P.Scene(camera=P.Camera(distance=12))
    s.add(ball)
    first, = _sides(s, ball)
    s.play(s.camera.animate.set(distance=.4))
    s.play(s.camera.animate.set(distance=12))
    then, = _sides(s, ball)
    assert then > 4 * first == 4 * len(shapes.sphere(32)[1])


def test_what_moves_may_come_as_near_as_what_is_looked_at():
    still, moving = P.Sphere((40, 0, 0), .05), P.Sphere((40, 0, 0), .05)
    s = P.Scene(camera=P.Camera(distance=.5))
    s.add(still, moving)
    s.play(moving.animate.move_to((0, 0, 0)))
    a, b = _sides(s, still, moving)
    assert b > a == len(shapes.sphere(32)[1])


def test_a_group_that_grows_them_counts_and_one_that_is_stated_stays():
    big, stated = P.Sphere(radius=.05), P.Sphere((3, 0, 0), .05, resolution=12)
    s = P.Scene()
    s.add(P.Group(big, stated).scale(20))
    a, b = _sides(s, big, stated)
    assert a >= len(shapes.sphere(64)[1])
    assert b == len(shapes.sphere(12)[1])


@pytest.mark.parametrize("make", [
    lambda: P.Cylinder(.04, .1), lambda: P.Cone(.04, .1), lambda: P.Cylinder(.04, .1, bevel=.01), lambda: P.Cone(.04, .1, bevel=.01), lambda: P.Torus(.05, .01), lambda: P.Box(.1, .1, .1, bevel=.01),
    lambda: P.Extrusion(P.Circle(radius=.05), .02), lambda: P.Extrusion(P.Circle(radius=.05), .02, bevel=.004),
    lambda: P.SolidOfRevolution([(0, 0), (.05, 0), (.03, .1)]), lambda: P.Curve3D([(0, 0, 0), (.05, .02, 0), (.1, 0, .03)], thickness=.01),
    lambda: P.Curve3D(lambda t: (P.expr.cos(t) * .05, P.expr.sin(t) * .05, t * .01), (0, 6), thickness=.01),
    lambda: P.Line3D((0, 0, 0), (.1, 0, 0), thickness=.01)])
def test_each_round_thing(make):
    thing = make()
    far, near = P.Scene(), P.Scene(camera=P.Camera(distance=.3))
    nodes = lambda t: [m for m in t.get_family() if getattr(m.node, "rounder", None) is not None]  # noqa: E731
    far.add(thing)
    before = _sides(far, *nodes(thing))
    other = make()
    near.add(other)
    after = _sides(near, *nodes(other))
    assert before and all(b > a for a, b in zip(before, after, strict=True))
    assert np.isfinite(nodes(other)[0]._points()).all()


def test_an_object_that_a_script_moves_by_a_value():
    t = P.ValueTracker(0.0)
    ball = P.Sphere((t.value, 0, 0), .05)
    s = P.Scene(camera=P.Camera(distance=.4))
    s.add(ball)
    s.play(t.animate.set_value(3))
    assert _sides(s, ball)[0] > len(shapes.sphere(32)[1])
