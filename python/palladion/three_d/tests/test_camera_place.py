"""The camera put at a place (`camera.at`), rolled (`camera.roll`) and turned by data (`camera.turn`): where it stands and
how it is turned in the frames the engine evaluates."""

from __future__ import annotations

import json
import math
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import matrix_quaternion, quaternion_matrix
from palladion.three_d.facing import Eye, Facing, beside, seen_way
from palladion.timeline.tests.test_at_distance import _number, frames, pld_ir  # noqa: F401

from .test_solids import now

D = P.DEGREES
ONE = dict(run_time=1, rate_func=P.smooth)


@pytest.fixture
def poses(tmp_path, pld_ir):  # noqa: F811
    """`poses(scene, 0, 10)`: where the camera stands in each of these frames, (n, 3), and its right, up and back as the
    columns of a matrix, (n, 3, 3)."""
    def of(scene, *which):
        wire, package = tmp_path / "s.wire", tmp_path / "s.pldn"
        wire.write_bytes(scene.to_wire())
        built = subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], capture_output=True, text=True)
        assert built.returncode == 0, built.stdout + built.stderr
        eyes, turns = [], []
        for f in which:
            got = subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(f)], capture_output=True, text=True)
            assert got.returncode == 0, got.stdout + got.stderr
            frame = json.loads(got.stdout)
            view = np.array([_number(v) for v in frame["view"]["steps"][0]["view_from_world"]["m"]]).reshape(4, 4)
            ball = np.array([_number(v) for v in frame["tier1"]["draws"][0]["model"][0]["m"]])[12:15]
            turns.append(view[:3, :3])  # stored by columns: this is its transpose, from the camera to the world
            # The ball stands at the world's origin. The frame counts its places from somewhere near the camera, not from
            # the camera itself.
            eyes.append(-turns[-1] @ view[3, :3] - ball)
        return np.array(eyes), np.array(turns)
    return of


def scene(fps=10, **camera):
    s = P.Scene(fps=fps, **(dict(camera=P.Camera(**camera)) if camera else {}))
    s.add(P.Sphere(radius=0.5))
    return s


def looking(eye, at, up=(0, 0, 1)) -> np.ndarray:
    back = np.subtract(eye, at) / np.linalg.norm(np.subtract(eye, at))
    right = np.cross(up, back)
    right = right / np.linalg.norm(right)
    return np.stack([right, np.cross(back, right), back], 1)


def turned_by(turns) -> np.ndarray:
    """How far the picture and the view turn from each frame to the next, in degrees."""
    return np.degrees(np.arccos(np.clip((np.einsum("nij,nij->n", turns[:-1], turns[1:]) - 1) / 2, -1, 1)))


# -- roll ------------------------------------------------------------------------------------------------
def test_a_roll_turns_the_picture_as_manims_gamma_does(poses):
    s = scene(distance=10, azimuth=-90 * D, elevation=0, roll=30 * D)
    s.play(s.camera.animate(**ONE).set(roll=90 * D))
    s.wait(.1)
    _, (first, last) = poses(s, 0, 10)
    # What lies to the right is seen turned counterclockwise: the right end of the horizon has risen.
    assert first.T @ (1, 0, 0) == pytest.approx([math.cos(30 * D), math.sin(30 * D), 0], abs=1e-6)
    assert last.T @ (1, 0, 0) == pytest.approx([0, 1, 0], abs=1e-6)


def test_a_roll_of_0_and_none_leave_every_pose_as_it_was():
    def wire(edit):
        s = scene()
        s.play(s.camera.animate(**ONE).orbit(1.0))
        s.play(s.camera.animate(**ONE).travel(1, 2, 3).set(fov=.5))
        P.Dot().always.next_to(s.camera.project((1, 1, 1)), P.UP)
        edit(s)
        return s.to_wire()
    assert wire(lambda s: None) == wire(lambda s: None)
    plain, rolled = P.Camera(azimuth=.3, elevation=.4), P.Camera(azimuth=.3, elevation=.4, roll=0)
    assert np.array_equal(now(plain.node.rotation), now(rolled.node.rotation))
    assert "roll" not in plain._values and all(np.array_equal(now(a), now(b)) for a, b in zip(plain._axes(), rolled._axes()))


def test_what_reads_the_picture_follows_a_roll_said_after_it(frames):  # noqa: F811
    def seen(roll):
        s = scene(distance=10, azimuth=-90 * D, elevation=0)
        ball = P.Sphere(radius=0.2).move_to((2, 0, 1))
        mark, words, name = (P.Square(side_length=.4) for _ in range(3))
        facing = Facing(name)  # as an axis has its name
        facing._eye = eye = Eye()
        beside(name, eye, (3, 0, 0), seen_way(eye, (0, 0, 0), (3, 0, 0)), .1)
        s.add(ball, mark, words, facing)
        mark.move_to(s.camera.project(ball))
        s.camera.label(words, at=ball, side=P.UP, buff=.1)
        if roll is not None:
            s.camera.roll = roll
        s.wait(1)
        return [m[4:6] for m in frames(s, 0)[0].flat]

    (mark, words, name), rolled = seen(None), seen(90 * D)
    assert mark == pytest.approx([4, 2], abs=1e-4) and rolled[0] == pytest.approx([-2, 4], abs=1e-4)
    assert rolled[1] - rolled[0] == pytest.approx(words - mark, abs=1e-4)  # still above it, as far
    assert name[0] > 6 and rolled[2] == pytest.approx([-name[1], name[0]], abs=1e-4)


def test_a_travel_goes_as_the_rolled_camera_looks(poses):
    s = scene(distance=10, azimuth=-90 * D, elevation=0)
    s.play(s.camera.animate(**ONE).set(roll=90 * D))
    s.play(s.camera.animate(**ONE).travel(1, up=2))
    s.wait(.1)
    eye, _ = poses(s, 10, 20)
    assert eye[1] - eye[0] == pytest.approx([2, 1, 0], abs=1e-5)  # the picture's up is now +x


def test_drawings_at_a_distance_roll_with_the_camera(frames):  # noqa: F811
    s = P.Scene(fps=10)
    far = P.Dot().move_to((2, 1, 0)).at_distance(40)
    s.add(far)
    s.play(s.camera.animate(**ONE).set(roll=90 * D))
    s.wait(.1)
    layer = frames(s, 10)[0].world[0]
    assert layer.at(2, 1) == pytest.approx([-1, 2], abs=1e-5) and layer.at(3, 1) - layer.at(2, 1) == pytest.approx([0, 1], abs=1e-5)


# -- a place -----------------------------------------------------------------------------------------------
def test_it_stands_where_it_is_put_and_looks_where_it_looks(poses):
    s = scene(at=(3, -10, 2), look_at=(0, 0, 1))
    s.wait(1)
    eye, turn = poses(s, 0)
    assert eye[0] == pytest.approx([3, -10, 2], abs=1e-5) and turn[0] == pytest.approx(looking((3, -10, 2), (0, 0, 1)), abs=1e-6)
    camera = s.camera
    assert now(camera.at) == pytest.approx([3, -10, 2]) and float(now(camera.distance)[0]) == pytest.approx(math.sqrt(110))
    by_angles = P.Camera(distance=5, azimuth=.4, elevation=.3, look_at=(1, 2, 3))
    assert now(by_angles.at) == pytest.approx(now(by_angles.node.translation))


def test_it_looks_at_a_thing_as_that_moves(poses):
    ball = P.Dot3D((2, 0, 0))
    s = scene(at=(0, -10, 1), look_at=ball)
    s.add(ball)
    s.play(ball.animate.move_to((4, 0, 3)))
    s.wait(.1)
    eye, turn = poses(s, 0, 10)
    assert eye == pytest.approx(np.array([[0, -10, 1]] * 2), abs=1e-4)
    assert turn[0] == pytest.approx(looking((0, -10, 1), (2, 0, 0)), abs=1e-5) and turn[1] == pytest.approx(looking((0, -10, 1), (4, 0, 3)), abs=1e-5)


def share(s, times):
    """Of a way whose end is `times` as far from what is looked at as its start, how much is gone at `s`."""
    return (times**s - 1) / (times - 1)


def test_places_go_straight_and_angles_round_and_each_goes_on_from_the_other(poses):
    s = scene(at=(0, -10, 0))
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).set(at=(10, 0, 5)))
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).orbit(90 * D))
    s.camera.distance = 5
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).set(at=(0, -10, 0)))
    s.wait(.1)
    eye, turn = poses(s, 5, 10, 15, 19, 20, 30)
    half = share(.5, math.sqrt(125) / 10)
    assert eye[0] == pytest.approx([10 * half, -10 + 10 * half, 5 * half], abs=1e-4) and eye[1] == pytest.approx([10, 0, 5], abs=1e-4)
    r = 10 * math.sqrt(.5)
    assert eye[2] == pytest.approx([r, r, 5], abs=1e-4)
    assert eye[4] == pytest.approx(np.array([0, 10, 5]) * 5 / math.sqrt(125), abs=1e-4)  # nearer, on the same ray
    assert eye[5] == pytest.approx([0, -10, 0], abs=1e-4)
    for e, t in zip(eye, turn):  # the last goes over the top, and comes to it without a stop
        assert t == pytest.approx(looking(e, (0, 0, 0)), abs=5e-3)


def test_where_it_stands_it_stays_as_it_looks_elsewhere(poses):
    s = scene(at=(0, -10, 2))
    s.play(s.camera.animate(**ONE).set(look_at=(4, 0, 0)))
    s.play(s.camera.animate(**ONE).travel(3))
    s.wait(.1)
    eye, turn = poses(s, 5, 10, 20)
    assert eye[:2] == pytest.approx(np.array([[0, -10, 2]] * 2), abs=1e-4)
    assert turn[1] == pytest.approx(looking((0, -10, 2), (4, 0, 0)), abs=1e-5) == turn[2]
    assert eye[2] - eye[1] == pytest.approx(-3 * turn[1][:, 2], abs=1e-4)


def flight(t):
    return np.stack([8 * np.cos(t), 6 * np.sin(1.3 * t) - 7, 2 + np.sin(2 * t)], -1)


def follow(values, seconds, at=None):
    table = X.SampledTable(0, seconds, values)
    return tuple(X.sampled(table, X.time() if at is None else at, k) for k in range(table.dims))


def test_it_follows_a_table_and_leaves_it_without_a_jump(poses):
    path = follow(flight(np.linspace(0, 3, 31)), 3)
    s = scene()
    s.wait(1)
    s.camera.at = path
    s.wait(1)
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).set(elevation=1.2))
    s.wait(.1)
    eye, turn = poses(s, 9, 10, 15, 19, 20, 21, 30)
    assert eye[1:4] == pytest.approx(flight(np.array([1, 1.5, 1.9])), abs=1e-4)
    left = flight(np.array([2.0]))[0]  # from here on it stands still but for the angle
    assert eye[4] == pytest.approx(left, abs=1e-4)
    assert np.linalg.norm(eye[5]) == pytest.approx(np.linalg.norm(left), abs=1e-4)
    assert math.atan2(eye[6][1], eye[6][0]) == pytest.approx(math.atan2(left[1], left[0]), abs=1e-5)
    assert eye[6][2] == pytest.approx(np.linalg.norm(left) * math.sin(1.2), abs=1e-4)


# -- nearer and nearer ----------------------------------------------------------------------------------------
def reads(s, poses, *which):
    """Where the camera stands and how far that is, by its own words, in each of these frames."""
    eye, turn = poses(s, *which)
    return eye, np.linalg.norm(eye, axis=1)


def test_a_distance_goes_by_ratio_and_takes_what_it_looks_at_along(poses):
    s = scene(distance=1000, azimuth=-90 * D, elevation=0)
    s.play(s.camera.animate(rate_func=P.linear, run_time=2).set(distance=.1, look_at=(3, 0, 0)))
    s.wait(.1)
    eye, _ = reads(s, poses, 0, 5, 10, 15, 20)
    far = 1000 * 10.0 ** (-4 * np.arange(5) / 4)  # one power of ten in each quarter
    assert -eye[:, 1] == pytest.approx(far, rel=1e-5)
    assert eye[:, 0] == pytest.approx(3 * share(np.arange(5) / 4, 1e-4), abs=1e-5)  # on one straight line


@pytest.mark.parametrize("end", [2.5, 9.999999, 10.0, 10.02, 400.0])
def test_a_place_on_the_line_of_sight_and_a_distance_are_one_move(poses, end):
    def film(move):
        s = scene(at=(0, -10, 0)) if move == "at" else scene(distance=10, azimuth=-90 * D, elevation=0)
        s.play(s.camera.animate(**ONE).set(**({"at": (0, -end, 0)} if move == "at" else {"distance": end})))
        s.wait(.1)
        return poses(s, 0, 3, 5, 9, 10)[0]
    a, b = film("at"), film("distance")
    assert a == pytest.approx(b, abs=1e-5 * max(end, 10)) and a[-1] == pytest.approx([0, -end, 0], abs=1e-4)
    assert (np.diff(-a[:, 1]) * (end - 10) >= -1e-4).all()


def test_a_deep_flight_to_a_place_keeps_its_aim(poses):
    s = scene(at=(0, -1e6, 2e6))
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).set(at=(1e-3, -2e-3, 1e-3)))
    s.wait(.1)
    eye, far = reads(s, poses, 0, 5, 10)
    assert far[1] == pytest.approx(math.sqrt(far[0] * far[2]), rel=1e-4) and far[2] == pytest.approx(math.sqrt(6) * 1e-3, rel=1e-4)


def test_what_it_looks_at_may_move_meanwhile_and_even_come_to_where_it_goes(poses):
    ball = P.Dot3D((2, 0, 0))
    s = scene(at=(0, -10, 0), look_at=ball)
    s.add(ball)
    s.play(s.camera.animate(**ONE).set(at=(4, 0, 0)), ball.animate.move_to((4, 0, 0)))
    s.wait(.1)
    eye, _ = poses(s, *range(12))
    assert eye[10] == pytest.approx([4, 0, 0], abs=1e-4) and np.isfinite(eye).all()
    ball = P.Dot3D((2, 0, 0))
    s = scene(at=(0, -10, 0), look_at=ball)
    s.add(ball)
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).set(at=(0, -1, 0)), ball.animate(rate_func=P.linear).move_to((0, 9, 0)))
    s.wait(.1)
    eye, _ = poses(s, 5, 10)
    assert eye[1] == pytest.approx([0, -1, 0], abs=1e-4) and -10 < eye[0][1] < -1


def test_a_play_that_moves_what_it_looks_at_goes_its_own_way(poses):
    s = scene(distance=100, azimuth=-90 * D, elevation=0)
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).set(distance=1), s.camera.animate(run_time=1, rate_func=P.linear).set(look_at=(6, 0, 0)))
    s.wait(.1)
    assert poses(s, 5)[0][0] == pytest.approx([3, -10, 0], abs=1e-4)


@pytest.mark.parametrize("placed", [False, True])
def test_what_reads_the_distance_halfway_has_the_new_middle(frames, placed):  # noqa: F811
    s = scene(**(dict(at=(0, -100, 0)) if placed else dict(distance=100, azimuth=-90 * D, elevation=0)))
    counter, mark = P.Dot(), P.Dot()
    s.add(counter, mark)
    counter.move_to(P.expr.log(s.camera.distance) * P.RIGHT)
    mark.move_to(s.camera.project((0, 0, 1)))
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).set(distance=1))
    s.wait(.1)
    (at, _), (_, y) = (m[4:6] for m in frames(s, 5)[0].flat)
    assert at == pytest.approx(math.log(10), abs=1e-5) and y == pytest.approx(20 / 10, abs=1e-5)


def test_the_near_and_the_far_go_with_the_distance_unless_they_are_said():
    def clips(**camera):
        s = scene(**camera)
        s.play(s.camera.animate(**ONE).set(distance=camera.pop("to", 20)))
        s.to_wire()
        return tuple(float(v) for v in now([s.camera.node.near, s.camera.node.far]))
    assert clips() == (.1, P.core.Camera.UNENDING)  # nothing is too far to be seen
    assert clips(near=.5, far=50, distance=1e7) == (.5, 50)
    assert clips(far=50) == (.1, 50)
    assert clips(distance=1e13) == (.1, 4e13)
    s = scene()
    s.play(s.camera.animate(**ONE).set(distance=1e-4))
    s.to_wire()
    assert float(now([s.camera.node.near])[0]) < 1e-5


# -- straight above -------------------------------------------------------------------------------------------
def test_straight_above_the_azimuth_stated_last_says_what_is_up(poses):
    s = scene(at=(0, 0, 10))
    s.wait(1)
    assert poses(s, 0)[1][0] == pytest.approx(np.eye(3), abs=1e-6)  # x to the right, y up
    s = scene(at=(0, 0, 10), azimuth=0)
    s.wait(1)
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).set(elevation=0))
    s.wait(.1)
    eye, turn = poses(s, 0, 11, 20)
    assert turn[0] == pytest.approx(np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]]), abs=1e-6)
    assert turned_by(turn)[0] < 10 and eye[2] == pytest.approx([10, 0, 0], abs=1e-4)


@pytest.mark.parametrize("a, b", [((0, -10, 3), (0, 10, 3)), ((.3, -10, 3), (-.2, 9, 5)), ((0, 10, 3), (0, 0, 10)), ((4, -6, 3), (.1, 0, 9)),
                                  ((0, -10, -4), (.5, 8, -4))])
def test_over_the_top_the_picture_turns_with_the_view_and_not_in_an_instant(poses, a, b):
    s = scene(at=a)
    s.play(s.camera.animate(run_time=3).set(at=b))
    s.wait(.1)
    eye, turn = poses(s, *range(0, 32))
    view = np.degrees(np.arccos(np.clip(np.einsum("ni,ni->n", turn[:-1, :, 2], turn[1:, :, 2]), -1, 1)))
    assert (turned_by(turn) < 5 * view + .5).all(), (turned_by(turn), view)
    steps = np.linspace(0, 1, 31)[:, None]
    assert np.linalg.norm(np.cross(eye[:31] - a, np.subtract(b, a)), axis=1).max() < 1e-3, steps
    for i in (0, 30):  # it begins and ends upright, unless that is above
        if abs(eye[i][2]) < 5 * np.hypot(*eye[i][:2]):
            assert turn[i] == pytest.approx(looking(eye[i], (0, 0, 0)), abs=1e-4)


def test_a_table_over_the_pole_does_not_spin_the_picture(poses):
    t = np.linspace(0, 4, 97)
    k = t / 4
    path = np.stack([.6 * np.cos(3 * k) * (1 - k) ** 2, -6 * (1 - k) ** 2, 1 + 7 * k], 1) + (.05, .02, 0)
    s = scene(fps=24, at=follow(path, 4), look_at=(.08, 0, 0))
    s.wait(4)
    _, turn = poses(s, *range(0, 96, 1))
    assert turned_by(turn).max() < 4


def test_round_the_top_it_goes_as_it_is_told(poses):
    """A circle high above stays upright all round, though the picture turns with it."""
    t = np.linspace(0, 2, 49)
    s = scene(fps=24, at=follow(np.stack([2 * np.cos(math.pi * t), 2 * np.sin(math.pi * t), 9 + 0 * t], 1), 2))
    s.wait(2)
    eye, turn = poses(s, 0, 12, 24, 40)
    for e, r in zip(eye, turn):
        assert r == pytest.approx(looking(e, (0, 0, 0)), abs=1e-5)


@pytest.mark.parametrize("moves", [
    # Over the top by an angle, and from there, upside down, to a place; by data; onto a table and off it again.
    lambda c: [c.animate.orbit(.5, 1.3), c.animate.set(distance=6), c.animate.set(at=(-8, 6, 5))],
    lambda c: [c.animate.orbit(.6, -.95), c.animate.set(turn=(.574, .662, -.481, -.021)), c.animate.travel(0, -2, -1)],
    lambda c: [c.animate.set(at=follow(flight(np.linspace(0, 4, 41)), 4)), c.animate.set(roll=.4),
               c.animate.set(at=(5, 1, 3), look_at=(1, 0, 1)), c.animate.orbit(.7)],
    lambda c: [P.Parallel(c.animate(run_time=1).set(at=(6, -4, 3)), c.animate(run_time=1.6).orbit(.5, .2)), c.animate.set(at=(0, -9, 1))],
])
def test_no_move_begins_or_ends_with_a_jump(poses, moves):
    s = scene(fps=20, at=(-3, -7, 4))
    for move in moves(s.camera):
        s.play(move)
    s.wait(.1)
    eye, turn = poses(s, *range(20 * len(moves(s.camera)) + 1))
    for step, least in ((np.linalg.norm(np.diff(eye, axis=0), axis=1), .1), (turned_by(turn), 1.5)):
        beside = np.maximum(np.r_[0, step[:-1]], np.r_[step[1:], 0])
        assert (step < least + 2.2 * beside).all(), step.round(2)


# -- data --------------------------------------------------------------------------------------------------------
def turns(n) -> np.ndarray:
    rng = np.random.default_rng(4)
    q = np.cumsum(rng.normal(size=(n, 4)) * .15, axis=0) + rng.normal(size=4)
    return q / np.linalg.norm(q, axis=1)[:, None]


def test_a_camera_that_was_tracked_is_as_its_data_has_it(poses):
    q, path = turns(21), flight(np.linspace(0, 2, 21))
    s = scene(at=follow(path, 2), turn=follow(q, 2))
    s.wait(2)
    eye, turn = poses(s, 0, 4, 11, 19)
    for i, f in enumerate((0, 4, 11, 19)):
        assert eye[i] == pytest.approx(path[f], abs=1e-4) and turn[i] == pytest.approx(quaternion_matrix(q[f]), abs=1e-5)


def test_a_turn_is_let_go_of_where_the_camera_is_told_what_to_look_at(poses):
    q = matrix_quaternion(looking((0, -10, 0), (3, 0, 0), up=(.3, 0, 1)))
    s = scene(at=(0, -10, 0))
    s.play(s.camera.animate(**ONE).set(turn=q))
    s.play(s.camera.animate(**ONE).set(look_at=(0, 0, 0), roll=0))
    s.wait(.1)
    eye, turn = poses(s, 0, 10, 20)
    assert eye == pytest.approx(np.array([[0, -10, 0]] * 3), abs=1e-4)
    assert turn[1] == pytest.approx(quaternion_matrix(q), abs=1e-5) and turn[2] == pytest.approx(looking((0, -10, 0), (0, 0, 0)), abs=1e-5)


# -- with the rest of the camera ----------------------------------------------------------------------------------
def test_a_distance_is_counted_by_how_far_it_has_come(frames):  # noqa: F811
    s = P.Scene(fps=10)
    tree = P.Dot().at_distance(40)
    s.add(tree)
    s.play(s.camera.animate(**ONE).set(at=(0, -14, 0)))
    s.wait(.1)
    later = P.Dot().at_distance(40)
    s.add(later)
    s.wait(.5)
    assert frames(s, 0)[0].z == pytest.approx([40]) and frames(s, 13)[0].z == pytest.approx([34, 34])


@pytest.mark.parametrize("said, says", [
    (lambda c: c.set(at=(0, -9, 0), distance=4), "distance and elevation follow"),
    (lambda c: c.animate.set(at=(0, -9, 0)).orbit(1), "goes straight to a place, and an angle goes round"),
    (lambda c: c.animate.set(at=(0, -9, 0)).travel(1), "both move the camera"),
    (lambda c: c.set(turn=(0, 0, 0, 1), look_at=(0, 0, 1)), "which way the camera looks"),
    (lambda c: c.set(turn=(0, 0, 0, 1), roll=1), "which way the camera looks"),
    (lambda c: c.set(turn=(0, 0, 1)), "four numbers"),
    (lambda c: c.set(at=(0, 0, 0)), "the point that it looks at"),
    (lambda c: c.animate.set(distance=0), "above 0"),
])
def test_what_says_one_thing_twice_is_refused(said, says):
    with pytest.raises(DiagnosticError, match=says) as e:
        said(scene().camera)
    assert e.value.file.endswith("test_camera_place.py")


def test_a_way_through_what_it_looks_at_is_refused():
    s = scene(at=(0, -10, 0))
    s.play(s.camera.animate(**ONE).set(at=(0, 10, 0)))
    with pytest.raises(DiagnosticError, match="straight through what the camera looks at"):
        s.to_wire()
    s = scene(at=(0, -10, 0))
    s.play(s.camera.animate(**ONE).set(at=(0, 0, 0)))
    with pytest.raises(DiagnosticError, match="Stop before it"):
        s.to_wire()


# -- a statement by what the camera has now ---------------------------------------------------------------------------
@pytest.mark.parametrize("when", ["before", "after", "animated", "joined"])
@pytest.mark.parametrize("said, eye, at", [
    (lambda c: dict(at=c.at + np.array([0, 0, 3])), (0, -10, 5), (0, 0, 0)),
    (lambda c: dict(look_at=c.look_at + (0, 0, 3)), (0, -10, 2), (0, 0, 3)),
    (lambda c: dict(look_at=c.at + (3, 4, 0)), (0, -10, 2), (3, -6, 2)),
    (lambda c: dict(distance=c.distance / 2), (0, -5, 1), (0, 0, 0)),
    (lambda c: dict(azimuth=c.azimuth + math.pi / 2), (10, 0, 2), (0, 0, 0)),
])
@pytest.mark.parametrize("placed", [True, False])
def test_a_thing_may_be_said_by_what_the_camera_has(poses, when, said, eye, at, placed):
    far = math.sqrt(104)
    c = dict(at=(0, -10, 2)) if placed else dict(distance=far, azimuth=-math.pi / 2, elevation=math.asin(2 / far))
    s = scene(**c)
    c = s.camera
    if when == "before":
        c.set(**said(c))
    s.wait(.5)
    if when == "after":
        c.set(**said(c))
    if when == "animated":
        s.play(c.animate(**ONE).set(**said(c)))
    if when == "joined":  # and beside another
        s.play(c.animate(run_time=.5).set(fov=.5), c.animate(run_time=1).set(**said(c)))
    s.wait(1.1)
    if when != "before":
        assert poses(s, 4)[0][0] == pytest.approx((0, -10, 2), abs=1e-4)
    if not placed and "at" not in said(c):  # without a place said, it goes with what it looks at
        eye = np.add(eye, at)
    e, r = poses(s, 16)
    if placed or "at" in said(c):
        assert e[0] == pytest.approx(eye, abs=1e-4) and r[0] == pytest.approx(looking(eye, at), abs=1e-5)
    else:
        assert e[0] == pytest.approx(eye, abs=1e-4)


def test_what_the_lens_and_the_film_have_may_be_said_by_what_they_have(frames):  # noqa: F811
    s = P.Scene(fps=10)
    s.add(P.Dot().at_distance(40))
    c = s.camera
    c.exposure, c.focus, c.aperture = 1, 20, .1
    c.exposure, c.focus = c.exposure + 1, c.focus + 4
    s.wait(.5)
    s.play(c.animate.set(exposure=c.exposure - 3, focus=c.focus * 2, aperture=c.aperture * 2).travel(6))
    s.play(c.animate.set(exposure=c.exposure - 3), c.animate(run_time=.5).set(exposure=5))  # the second ends sooner
    c.focus = c.focus / 2
    s.wait(.1)
    assert s.to_wire()


# -- several at once ----------------------------------------------------------------------------------------------------
@pytest.mark.parametrize("order", [1, -1])
def test_a_word_of_the_picture_beside_a_way_over_the_top_changes_no_turn(poses, order):
    def film(*more):
        s = scene(at=(0, -10, 3))
        c = s.camera
        s.play(*[c.animate(run_time=3).set(at=(.3, 10, 3)), *(c.animate(run_time=3).set(**m) for m in more)][::order])
        s.wait(.1)
        return poses(s, *range(31))[1]
    alone = film()
    for more in (dict(exposure=-1), dict(bloom=.5, exposure=-1)):
        assert film(more) == pytest.approx(alone, abs=1e-5)


def test_a_cut_goes_no_way(poses):
    s = scene(at=(0, -10, 0))
    s.wait(1)
    s.camera.at = (0, 10, 0)
    s.wait(1)
    eye, turn = poses(s, 9, 10, 15)
    assert eye == pytest.approx(np.array([[0, -10, 0], [0, 10, 0], [0, 10, 0]]), abs=1e-4)
    assert turn[1] == pytest.approx(looking((0, 10, 0), (0, 0, 0)), abs=1e-5)


def test_a_turn_by_data_from_a_camera_that_goes_on(poses):
    s = scene(fps=20)
    t = np.linspace(0, 4, 81)
    s.camera.at = follow(np.stack([9 * np.cos(1.6 * t - 1.6), 9 * np.sin(1.6 * t - 1.6), 3 + 0 * t], 1), 4)
    s.wait(.5)
    s.play(s.camera.animate(run_time=3).set(turn=(0, 0, 0, 1)))
    s.wait(.1)
    eye, turn = poses(s, *range(72))
    assert turned_by(turn).max() < 12
    assert eye[40] == pytest.approx((9 * math.cos(1.6), 9 * math.sin(1.6), 3), abs=1e-3)


def test_a_table_that_passes_overhead_is_left_without_a_spin(poses):
    """It passes there while the camera is half-way to another place, and nowhere near being above."""
    t = np.linspace(0, 4, 97)
    s = scene(fps=24, at=follow(np.stack([-10 + 4 * t, .1 + 0 * t, 8 + 0 * t], 1), 4))
    s.wait(1.5)
    s.play(s.camera.animate(run_time=2).set(at=(0, -9, 3)))
    s.wait(.1)
    _, turn = poses(s, *range(85))
    assert turned_by(turn).max() < 15


def test_far_and_near_are_no_way_through_what_it_looks_at(poses):
    s = scene(at=(0, -4000, 20))
    s.play(s.camera.animate(**ONE).set(at=(0, -3, 0)))
    s.wait(.1)
    assert poses(s, 10)[0][0] == pytest.approx((0, -3, 0), abs=1e-3)


@pytest.mark.parametrize("order", [1, -1])
@pytest.mark.parametrize("glance", [lambda a: a.set(look_at=(3, 0, 1)), lambda a: a.orbit(.4)])
def test_a_glance_beside_a_travel_holds_in_either_order(poses, order, glance):
    def film(order):
        s = scene(fps=20, look_at=(0, 0, 1), distance=12, azimuth=-1.2, elevation=.3)
        c = s.camera
        travel = c.animate(run_time=3).travel(5)
        s.play(*[travel, glance(c.animate(run_time=1)).at(travel.start + 1)][::order])
        s.wait(.2)
        return poses(s, *range(64))
    (eye, turn), (first, as_first) = film(order), film(1)
    assert eye == pytest.approx(first, abs=1e-4) and turn == pytest.approx(as_first, abs=1e-5)
    assert turned_by(turn).max() < 4 and np.linalg.norm(np.diff(eye, axis=0), axis=1).max() < .8


@pytest.mark.parametrize("placed", [True, False])
@pytest.mark.parametrize("live", [True, False])
def test_from_ten_thousand_to_one_it_begins_where_it_was(poses, placed, live):
    s = scene(at=(0, -10000, 0)) if placed else scene(distance=10000, azimuth=-math.pi / 2, elevation=0)
    v = P.ValueTracker(1.0)
    s.wait(.5)
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).set(distance=v.get_value() if live else 1), v.animate.set_value(1.0))
    s.wait(.1)
    eye, _ = poses(s, 4, 5, 10, 15)
    far = np.linalg.norm(eye, axis=1)
    assert far[[0, 1, 3]] == pytest.approx((10000, 10000, 1), rel=1e-5)
    assert (90 < far[2] < 110) if not live else far[2] < 1000
