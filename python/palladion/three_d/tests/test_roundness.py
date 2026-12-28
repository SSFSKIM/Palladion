"""Round things that the camera comes near are cut finer (`three_d/roundness.py`)."""

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core import Group
from palladion.mobject.owner import Owner
from palladion.three_d import roundness, shapes
from palladion.three_d.closing import closed


def _sides(scene, *things, **at) -> list:
    """How many triangles each of `things` is handed over as, of the film or of the frame `at` a time alone."""
    got, refine = [], roundness.refine

    def look(compiler):
        refine(compiler)
        got[:] = [len(t.node.mesh[1]) // 3 if t.node.mesh is not None else t.node.samples[1] - 1 for t in things]

    roundness.refine = look
    try:
        scene.to_wire(**at)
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


def test_a_clear_one_that_is_cut_finer_is_a_closed_body_still():
    rod = P.Line3D((0, 0, 0), (0, 0, 2), thickness=.03, clear="glass")
    s = P.Scene(camera=P.Camera(at=(0, -.5, 1.6), look_at=(0, 30, 1.6)))
    s.add(rod)
    got, again = [], roundness.closed_again

    def look(node):
        again(node)
        got.append(closed(node.mesh))

    roundness.closed_again = look
    try:
        s.to_wire()
    finally:
        roundness.closed_again = again
    body, = got
    assert not body.open and not body.holes and body.thickness and len(body.mesh[1]) // 3 > _rod(shapes.sides_for(.03))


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


def _seen(*things) -> P.Scene:
    s = P.Scene(camera=P.Camera(distance=5))
    s.add(*things)
    return s


def test_what_grows_is_cut_for_the_largest_that_it_is():
    want, = _sides(_seen(big := P.Sphere(radius=1)), big)
    least = len(shapes.sphere(32)[1])
    assert want > 4 * least
    seed, held, back = (P.Sphere(radius=.01) for _ in range(3))
    s = _seen(seed, group := Owner(Group(), held), back)
    s.play(seed.animate.scale(100), group.animate.scale(100), back.animate(rate_func=P.there_and_back).scale(100))
    film = _sides(s, seed, held, back)
    assert min(film) >= .9 * want
    assert _sides(s, seed, held, back, at=0) == film
    k = P.ValueTracker(1)
    follows = P.Sphere(radius=.01).scale(k.value)
    s = _seen(follows)
    s.play(k.animate.set_value(100))
    assert _sides(s, follows)[0] >= .9 * want


@pytest.mark.parametrize("size", [100, lambda r: 100 * r.number, lambda r: 10 * X.time() * r.s, lambda r: P.stops({0: 1, 10: 100})])
def test_copies_are_cut_for_the_largest_of_them(size):
    want, = _sides(_seen(big := P.Sphere(radius=1)), big)
    seed = P.Sphere(radius=.01)
    s = _seen(P.Copies(seed, P.Rows(place=np.eye(3)[:2], s=[1, 10], size=size)))
    s.wait(10)
    film, = _sides(s, seed)
    assert film >= .9 * want and _sides(s, seed, at=0) == [film]


def test_copies_on_what_grows_grow_with_it():
    want, = _sides(_seen(big := P.Sphere(radius=1)), big)
    stud, ball = P.Sphere(radius=.01), P.Sphere()
    s = _seen(ball, P.Copies(stud, P.Rows.on(ball, 5)))
    assert _sides(s, stud)[0] == len(stud.node.mesh[1]) // 3
    s.play(ball.animate.scale(100))
    assert _sides(s, stud)[0] >= .9 * want


def test_a_curve_keeps_the_points_that_it_was_made_with():
    points = np.array([(0, 0, 0), (.05, .02, 0), (.1, 0, .03)])
    ways = P.Curve3D((tuple(p) for p in points.copy()), thickness=.01), P.Curve3D(points, thickness=.01), P.Curve3D(points.copy(), thickness=.01)
    points += 1
    s = P.Scene(camera=P.Camera(distance=.3))
    s.add(*ways)
    got, refine = [], roundness.refine

    def look(compiler):
        refine(compiler)
        got[:] = [w.node.mesh[0] for w in ways]

    roundness.refine = look
    try:
        s.to_wire()
    finally:
        roundness.refine = refine
    assert len(got[2]) > len(ways[2].node.mesh[0])
    np.testing.assert_array_equal(got[0], got[2])
    np.testing.assert_array_equal(got[1], got[2])
