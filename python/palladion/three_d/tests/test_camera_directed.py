"""A camera that is directed by the picture: where in the frame a thing is seen (`Camera.seen_at`), the way that it goes
(`MoveAlongPath(camera, way)`), and how fast the picture goes (`picture_speed`)."""

from __future__ import annotations

import json
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d.pace import picture_speed
from palladion.timeline.tests.test_at_distance import _map, _number, pld_ir  # noqa: F401

from .test_camera_place import D, looking, poses, scene  # noqa: F401
from .test_camera_upright import rolled, view

HALF = 4 / np.tan(np.arctan(4 / 20))  # how far ahead the frame is


def seen(eye, turn, p, ahead=HALF) -> np.ndarray:
    """Where in the frame a camera at `eye`, `turn` its columns, sees `p`."""
    x, y, z = turn.T @ (np.asarray(p) - eye)
    return np.array([x, y]) * ahead / -z


def off_level(turn) -> float:
    return np.degrees(np.arcsin(abs(turn[2, 0])))


@pytest.mark.parametrize("eye", [(0, -10, 0), (7, -4, 3), (-3, 6, -4), (1, -8, 7), (.5, -1, 9), (0, 0, 9)])
@pytest.mark.parametrize("where", [2 * P.LEFT + P.UP, 5 * P.RIGHT + 3 * P.DOWN, 3 * P.UP])
def test_what_it_looks_at_is_seen_there_and_the_horizon_stays_level(poses, eye, where) -> None:
    s = scene(at=eye, look_at=(1, .5, -.2), seen_at=where)
    s.wait(.2)
    (at,), (turn,) = poses(s, 0)
    assert at == pytest.approx(eye, abs=1e-5)
    assert seen(at, turn, (1, .5, -.2)) == pytest.approx(where[:2], abs=1e-4)
    if abs(eye[2] + .2) < 5:
        assert off_level(turn) < 1e-3


def test_it_stays_there_as_both_move_and_goes_elsewhere_evenly(poses) -> None:
    s = scene(fps=20, at=(0, -10, 2), seen_at=3 * P.LEFT)
    ball = P.Sphere(radius=.3)
    s.add(ball)
    s.camera.look_at = ball
    s.play(s.camera.animate(run_time=1).set(at=(5, -8, 4)), ball.animate(run_time=1).shift((0, 2, 1)))
    s.play(s.camera.animate(run_time=1, rate_func=P.linear).set(seen_at=(3, -2, 0)))
    s.play(s.camera.animate(run_time=1).orbit(40 * D))
    eyes, turn = poses(s, *range(61))
    done = [float(P.smooth(k / 20)) for k in range(21)]
    for k in range(21):
        assert seen(eyes[k], turn[k], (0, 2 * done[k], done[k])) == pytest.approx((-3, 0), abs=1e-3)
        assert seen(eyes[20 + k], turn[20 + k], (0, 2, 1)) == pytest.approx((-3 + .3 * k, -.1 * k), abs=1e-3)
        assert seen(eyes[40 + k], turn[40 + k], (0, 2, 1)) == pytest.approx((3, -2), abs=1e-3)
    assert max(map(off_level, turn)) < 1e-2


def test_a_lens_that_is_shifted_and_one_that_opens_leave_it_there(poses) -> None:
    s = scene(at=(0, -10, 2), seen_at=(-3, 1, 0), fov=50 * D)
    s.play(s.camera.animate(run_time=1).set(fov=20 * D))
    eyes, turn = poses(s, 0, 5, 10)
    for k, fov in ((0, 50), (2, 20)):
        assert seen(eyes[k], turn[k], (0, 0, 0), 4 / np.tan(fov / 2 * D)) == pytest.approx((-3, 1), abs=1e-3)


def test_past_overhead_it_does_not_spin(poses) -> None:
    s = scene(fps=30, at=(0, -9, 4), seen_at=3 * P.LEFT + P.UP)
    s.play(s.camera.animate(run_time=2, rate_func=P.linear).set(at=(.4, 9, 4)))
    s.wait(.2)
    eyes, turn = poses(s, *range(62))
    for e, t in zip(eyes, turn, strict=True):
        assert seen(e, t, (0, 0, 0)) == pytest.approx((-3, 1), abs=1e-3)
    assert (rolled(turn) < 6 * view(turn) + .5).all()


def test_what_is_up_and_a_roll_go_with_it(poses) -> None:
    up = np.array((.4, .1, 1.))
    s = scene(at=(0, -10, 2), seen_at=(-3, 1, 0), up=up)
    s.play(s.camera.animate(run_time=1).set(roll=.3))
    eyes, turn = poses(s, 0, 10)
    assert abs(turn[0][:, 0] @ up) < 1e-4 and turn[0][:, 1] @ up > 0
    assert all(seen(e, t, (0, 0, 0)) == pytest.approx((-3, 1), abs=1e-3) for e, t in zip(eyes, turn, strict=True))


def test_travel_goes_as_it_looks_and_a_turn_by_data_leaves_it(poses) -> None:
    s = scene(at=(0, -10, 0), seen_at=4 * P.LEFT)
    s.play(s.camera.animate(run_time=1).travel(5))
    want = looking((0, 0, 0), (3, 4, 1))
    s.play(s.camera.animate(run_time=1).set(turn=want))
    eyes, turn = poses(s, 0, 10, 15, 20)
    assert eyes[1] - eyes[0] == pytest.approx(-5 * turn[0][:, 2], abs=1e-4)
    assert turn[3] == pytest.approx(want, abs=1e-5) and np.allclose(turn[1], turn[0], atol=1e-5)


def test_what_reads_the_picture_reads_where_it_is_seen() -> None:
    s = P.Scene(camera=P.Camera(at=(0, -10, 3), look_at=(1, 0, 0)))
    mark = P.Dot().move_to(s.camera.project((1, 0, 0)))
    s.add(P.Sphere(), mark)
    s.camera.seen_at = 2 * P.LEFT + P.UP
    s.wait(.2)
    from palladion.three_d.camera import _at_start

    assert [_at_start(v) for v in s.camera.project((1, 0, 0))] == pytest.approx([-2, 1, 0], abs=1e-6)


def test_a_thing_on_the_frame_says_where(poses) -> None:
    s = scene(at=(0, -10, 0), seen_at=P.Dot().move_to((2, 1, 0)))
    s.wait(.2)
    (eye,), (turn,) = poses(s, 0)
    assert seen(eye, turn, (0, 0, 0)) == pytest.approx((2, 1), abs=1e-4)
    with pytest.raises(DiagnosticError, match="which way is up"):
        s.camera.set(seen_at=P.LEFT, turn=(0, 0, 0, 1))


# -- a way, and how fast the picture goes ----------------------------------------------------------------
def speeds(eyes, turn, target=(0, 0, 0), fov=2 * np.arctan(4 / 20), fps=20) -> np.ndarray:
    return picture_speed(np.arange(len(eyes)) / fps, eyes, target, fov, turn)


def test_the_speed_of_a_picture_is_what_is_seen_of_it() -> None:
    t = np.linspace(0, 1, 501)
    one = 1.40625  # widths of the frame that a unit is, one unit away
    still, zeros = np.zeros((501, 3)), 0 * t
    eye = still + (0, -10, 0)
    beside = np.stack([2 * t, zeros, zeros], 1)
    round_ = 10 * np.stack([np.sin(.2 * t), -np.cos(.2 * t), zeros], 1)
    fov = 2 * np.arctan(4 / 20)
    for name, eyes, target, want in (("past it", eye + beside, beside, .2 * one), ("round it", round_, still, .2 * one),
                                     ("a glance", eye, still + np.stack([10 * np.tan(.2 * t), zeros, zeros], 1), .2 * one),
                                     ("nearer", eye * np.exp(-.5 * t)[:, None], still, .25)):
        assert picture_speed(t, eyes, target, fov) == pytest.approx(want, rel=.01), name
    c, s = np.cos(.3 * t), np.sin(.3 * t)
    roll = np.stack([np.stack([c, zeros, s], 1), np.stack([-s, zeros, c], 1), np.stack([zeros, zeros - 1, zeros], 1)], 2)
    assert picture_speed(t, eye, still, fov, roll) == pytest.approx(.15, rel=.01)
    assert picture_speed(t, eye, still, 2 * np.arctan(np.exp(-t) * 4 / 20)) == pytest.approx(.5, rel=.01)


def test_a_way_is_gone_evenly_for_the_eye(poses) -> None:
    way = [(-12, -3, 1), (-4, -4, 2), (0, -6, 2), (3, -14, 4), (9, -20, 9)]
    s = scene(fps=20, at=way[0], look_at=(1, 0, 0))
    s.play(P.MoveAlongPath(s.camera, way), run_time=3, rate_func=P.linear)
    s.wait(.2)
    eyes, turn = poses(s, *range(61))
    assert eyes[0] == pytest.approx(way[0], abs=1e-4) and eyes[-1] == pytest.approx(way[-1], abs=1e-4)
    curve = P.Curve3D(way)._centre
    assert max(np.linalg.norm(curve - e, axis=1).min() for e in eyes) < .3
    assert seen(eyes[30], turn[30], (1, 0, 0)) == pytest.approx((0, 0), abs=1e-3)
    got = speeds(eyes, None, (1, 0, 0))
    assert np.ptp(got) < .02 * got.mean()
    walked = np.linalg.norm(np.diff(eyes, axis=0), axis=1)
    assert walked.max() > 3 * walked.min()  # far off it goes faster


@pytest.mark.parametrize("way", [lambda: P.Curve3D(lambda t: (6 * X.cos(t), 6 * X.sin(t), 3), t_range=(0, 3)).shift((0, 0, 1)),
                                 lambda: P.Line3D((5, 0, 1), (5, 6, 2)), lambda: P.Circle(radius=6).shift(2 * P.OUT)])
def test_any_curve_is_a_way(poses, way) -> None:
    s = scene(at=(0, -8, 3))
    s.play(P.MoveAlongPath(s.camera, way()), run_time=1)
    s.play(s.camera.animate(run_time=1).set(at=(0, -8, 3)))
    ends = {0: ((6, 0, 4), (6 * np.cos(3), 6 * np.sin(3), 4)), 1: ((5, 0, 1), (5, 6, 2)), 2: ((6, 0, 2), (6, 0, 2))}
    eyes, _ = poses(s, 0, 1, 10, 20)
    assert eyes[0] == pytest.approx((0, -8, 3), abs=1e-4)
    first, last = next(v for v in ends.values() if np.allclose(v[1], eyes[2], atol=1e-3))
    assert np.linalg.norm(eyes[1] - first) < 1 and eyes[3] == pytest.approx((0, -8, 3), abs=1e-4)


def test_a_way_over_the_top_turns_as_the_view_does(poses) -> None:
    s = scene(fps=30, at=(0, -9, 1))
    s.play(P.MoveAlongPath(s.camera, [(0, -9, 1), (.2, -5, 7), (.3, 0, 9), (.2, 5, 7), (0, 9, 1)]), run_time=2)
    s.wait(.2)
    _, turn = poses(s, *range(62))
    assert (rolled(turn) < 6 * view(turn) + .5).all()


def test_a_way_round_a_thing_that_moves_goes_evenly_too(poses) -> None:
    s = scene(fps=20, at=(-9, -9, 2))
    s.camera.look_at = (0, 1.5 * X.time(), 0)
    s.play(P.MoveAlongPath(s.camera, [(-9, -9, 2), (0, -5, 2), (9, -9, 4)], rate_func=P.linear, run_time=2))
    s.wait(.2)
    eyes, turn = poses(s, *range(41))
    got = speeds(eyes, None, np.linspace((0, 0, 0), (0, 3, 0), 41))
    assert np.ptp(got) < .05 * got.mean()


@pytest.mark.parametrize("move", [
    lambda c: c.set(at=(6, -8, 3)), lambda c: c.orbit(1.2), lambda c: c.set(distance=2.5), lambda c: c.set(look_at=(3, 0, 1)), lambda c: c.travel(0, 4),
    lambda c: c.set(roll=1), lambda c: c.set(seen_at=4 * P.LEFT), lambda c: c.set(at=(6, -8, 3), look_at=(1, 1, 1))])
@pytest.mark.parametrize("speed", [.1, .3])
def test_a_picture_goes_as_fast_as_it_is_told_where_it_goes_fastest(poses, move, speed) -> None:
    s = scene(fps=20, at=(0, -10, 2))
    s.play(s.camera.animate(run_time=.5).set(at=(1, -11, 2)))
    s.play(move(s.camera.animate(picture_speed=speed)))
    n = round(20 * s.timeline.items[-1].run_time)
    s.wait(.5)
    eyes, turn = poses(s, *range(10, 13 + n))
    nearer = np.linalg.norm(eyes[-1] - eyes[0]) > 5 and np.allclose(turn[-1], turn[0], atol=1e-3)
    fastest = speeds(eyes, turn, np.zeros(3) if nearer else eyes - turn[:, :, 2] * np.linalg.norm(eyes[0])).max()
    assert fastest == pytest.approx(speed, rel=.06) and np.allclose(eyes[n:], eyes[n], atol=1e-5)


def test_a_picture_speed_goes_with_a_way_and_gives_in_to_a_run_time() -> None:
    s = scene(at=(0, -10, 2))
    slow, fast = (P.MoveAlongPath(s.camera, [(0, -10, 2), (4, -9, 2), (9, 0, 3)], picture_speed=v).run_time for v in (.1, .4))
    assert slow == pytest.approx(4 * fast, abs=.3)
    s.play(s.camera.animate(picture_speed=.1).orbit(1), run_time=2)
    assert s.timeline.items[-1].run_time == 2


@pytest.mark.parametrize("wrong, says", [
    (lambda s: s.camera.animate(run_time=1, picture_speed=.2), "State one"), (lambda s: s.camera.animate(picture_speed=0), "above 0"),
    (lambda s: s.play(s.camera.animate(picture_speed=.2).set(bloom=1)), "moves no picture"),
    (lambda s: s.play(P.Succession(s.camera.animate().orbit(1), s.camera.animate(picture_speed=.2).set(distance=3))) and s.to_wire(), "one after the other"),
    (lambda s: s.play(P.MoveAlongPath(s.camera, [(0, -9, 0), (0, 9, 0)])) and s.to_wire(), "through what the camera looks at")])
def test_a_pace_said_wrongly_is_refused(wrong, says) -> None:
    with pytest.raises(DiagnosticError, match=says):
        wrong(scene(at=(0, -10, 2)))


# -- a move that nobody gave a time ------------------------------------------------------------------------
@pytest.mark.parametrize("move, want", [
    (lambda c: c.set(distance=10 * np.e), 2), (lambda c: c.set(distance=70), 3.9), (lambda c: c.set(distance=1e6), 6), (lambda c: c.set(distance=11), 1),
    (lambda c: c.orbit(60 * D), 3), (lambda c: c.orbit(300 * D), 6), (lambda c: c.set(roll=40 * D), 2), (lambda c: c.travel(0, 10 * np.tan(40 * D)), 2.4), (lambda c: c.travel(20), 4), (lambda c: c.travel(500), 6),
    (lambda c: c.set(fov=2 * np.arctan(.2 / np.e**1.5)), 3), (lambda c: c.set(exposure=-3), 1)])
def test_a_move_takes_as_long_as_it_goes_far(move, want) -> None:
    s = scene(fps=30, at=(0, -10, 0))
    s.play(move(s.camera.animate))
    assert s.timeline.items[-1].run_time == pytest.approx(want, abs=.15)


def test_a_time_that_is_stated_stays_and_what_plays_beside_it_keeps_its_own() -> None:
    s = scene(fps=30, at=(0, -10, 0))
    ball = P.Sphere()
    s.add(ball)
    far = dict(distance=10 * np.e**2)
    s.play(s.camera.animate(run_time=1).set(**far))
    s.play(s.camera.animate.set(distance=10), run_time=2)
    turn, up = s.camera.animate.orbit(80 * D), ball.animate.shift(P.OUT)
    s.play(turn, up)
    assert [a.run_time for a in (turn, up)] == [pytest.approx(4), 1]
    eased = s.camera.animate(rate_func=P.linear).set(**far)
    s.play(eased)
    assert eased.run_time == pytest.approx(4, abs=.05) and eased.rate_func is P.linear
    assert turn.rate_func is P.rate_functions.smootherstep and s.camera.animate.set(bloom=1).rate_func is P.smooth
    s.wait(1)
    assert s.timeline.items[-1].run_time == 1
    s.to_wire()


def test_the_end_that_is_read_of_it_is_the_real_one(poses) -> None:
    s = scene(fps=10, at=(0, -10, 0))
    ball = P.Sphere(radius=.3)
    s.add(ball)
    turn = s.camera.animate.orbit(60 * D)
    s.play(turn, s.camera.animate(run_time=1).set(look_at=(0, 0, 2)).at(turn.end))
    s.wait(.2)
    eyes, frames = poses(s, 0, 30, 40)
    assert frames[1][:, 2] == pytest.approx((np.sin(60 * D), -np.cos(60 * D), 0), abs=1e-4)
    assert eyes[1][2] == pytest.approx(0, abs=1e-4) and eyes[2][2] == pytest.approx(2, abs=1e-4)  # with what it looks at


# -- how near it comes to anything ---------------------------------------------------------------------------
def near_end(s) -> float:
    s.to_wire()
    return s.camera.node.near


def beside(*things, **camera):
    s = P.Scene(fps=30)
    s.add(*things)
    s.camera.set(**{k: v for k, v in {"at": (0, -10, 1), "look_at": (0, 50, 1), **camera}.items() if v is not None})
    return s


def test_the_near_end_goes_by_the_nearest_thing_on_the_way() -> None:
    grain = P.Sphere(radius=1e-6).shift((0, 0, 1))
    s = beside(grain)
    s.play(s.camera.animate.set(at=(0, -1e-5, 1 + 2e-6)))
    assert 1e-7 < near_end(s) < 4e-6
    past = beside(P.Sphere(radius=.01).shift((.04, 0, 1)))
    past.play(past.camera.animate.set(at=(0, 10, 1)))
    assert .003 < near_end(past) < .012, "between two moments that are looked at"
    planet = beside(P.Sphere(radius=6.4e6), look_at=(0, 0, 0), at=(0, -2e7, 0))
    planet.play(planet.camera.animate.set(at=(0, -6.4e6 - .5, 0)))
    planet.play(planet.camera.animate.set(at=(0, -6.4e6 - .02, 0)))
    assert near_end(planet) < .01


def test_what_the_camera_goes_through_and_what_is_far_leave_the_near_end() -> None:
    wall, room = P.Box(4, .2, 4).shift((0, 0, 1)), P.Box(40, 40, 40)
    s = beside(wall, room, P.Sphere().shift((3, 0, 1)))
    s.play(s.camera.animate.set(at=(0, 10, 1)))
    assert near_end(s) == .1
    thin = beside(P.Box(4, 1e-4, 4).shift((0, .1, 1)))
    thin.play(thin.camera.animate.set(at=(0, 10, 1)))
    assert near_end(thin) == .1, "a wall between two of the moments"
    close = P.Sphere(radius=.01).shift((.04, 0, 1))
    going = beside(close)
    going.play(going.camera.animate.set(at=(0, 10, 1)), close.animate.shift(P.OUT))
    assert near_end(going) == .1, "one that moves isn't known where it is"
    told = P.Scene(camera=P.Camera(at=(0, -10, 1), look_at=(0, 50, 1), near=.05))
    told.add(P.Sphere(radius=.01).shift((.04, 0, 1)))
    told.play(told.camera.animate.set(at=(0, 10, 1)))
    assert near_end(told) == .05


def test_a_camera_that_goes_through_one_thing_shows_it_no_closer_for_the_sake_of_another() -> None:
    wall, room = P.Box(4, .2, 4).shift((0, 0, 1)), P.Box(40, 40, 40)

    def of(*things, **camera) -> float:
        s = beside(P.Sphere(radius=.01).shift((.04, -5, 1)), *(x.copy() for x in things), **camera)
        s.play(s.camera.animate.set(at=(0, 10, 1)))
        return near_end(s)

    assert of() < .02 and of(room) < .02, "the room it stands in all the while is no wall"
    assert of(wall) == .1 and of(room, wall) == .1
    assert of(room, at=(0, -30, 1)) == .1, "it comes in through the wall"
    grazed = P.Box(.1, 10, 10).shift((5.0498, 0, 0))
    turn = beside(P.Sphere(radius=.01).shift((3.55, -3.55, 0)), grazed, distance=5, at=None, look_at=(0, 0, 0), azimuth=-45 * D - np.pi / 256)
    turn.play(turn.camera.animate.orbit(90 * D))
    assert near_end(turn) == .1, "just inside its side, between two chords of the arc"
    arch = P.Torus(major_radius=3, minor_radius=.5).rotate(P.PI / 2, axis=P.RIGHT).shift((0, 0, 1))
    assert of(arch) < .02, "through a ring is through nothing"


def test_the_near_end_goes_by_the_way_as_the_camera_goes_it(poses) -> None:
    """Whatever the moves are, each frame's camera lies on the way that was looked at."""
    from palladion.three_d.camera import Camera

    found = []
    s = scene()
    ball = P.Sphere(radius=.3).shift((1, 0, 0))
    s.add(ball)
    c = s.camera
    c.set(distance=9, azimuth=.3, elevation=.4)
    for move in (lambda: c.animate.orbit(2, .3), lambda: c.animate.set(distance=3, azimuth=0), lambda: c.animate.set(look_at=(0, 1, 2), distance=8),
                 lambda: c.animate.travel(2, 1), lambda: c.animate.set(at=(4, -5, 2)), lambda: c.animate.set(look_at=ball),
                 lambda: P.MoveAlongPath(c, [(4, -5, 2), (5, 0, 3), (2, 6, 1), (0, 9, 0)]),
                 lambda: c.animate(rate_func=P.there_and_back).orbit(1), lambda: c.animate.set(distance=.5)):
        s.play(move(), run_time=1)
    s.wait(.1)
    whole = Camera._whole_way

    def looked_at(self, moves) -> list:
        ways = whole(self, moves)
        found.append([w.at(np.linspace(w.shares[0], w.shares[-1], 4097)) for w in ways])
        return ways

    with pytest.MonkeyPatch.context() as m:
        m.setattr(Camera, "_whole_way", looked_at)
        eyes, _ = poses(s, *range(91))
    lies = []
    for eye in eyes:
        off = np.inf
        for p in found[0]:
            a, b = (p[:-1], p[1:]) if (p[1:] != p[:-1]).any() else (p, p)
            t = np.clip(((eye - a) * (b - a)).sum(1) / np.maximum(((b - a) ** 2).sum(1), 1e-300), 0, 1)
            off = min(off, np.linalg.norm(a + (b - a) * t[:, None] - eye, axis=1).min())
        lies.append(off)
    assert max(lies) < 1e-4


@pytest.mark.parametrize("film", [
    lambda c, s: s.play(c.animate.set(at=(0, 10, 1)), c.animate(run_time=.5).travel(0, 1)),
    lambda c, s: c.set(at=(0, -10 + X.time(), 1))])
def test_a_way_that_the_script_does_not_tell_leaves_the_near_end(film) -> None:
    s = beside(P.Sphere(radius=.01).shift((.04, 0, 1)))
    film(s.camera, s)
    s.wait(.1)
    assert near_end(s) == .1


def test_a_camera_at_rest_and_one_from_far_away_are_seen_to_be_near() -> None:
    still = beside(P.Sphere(radius=.01).shift((.04, -9.97, 1)))
    still.wait(1)
    assert .001 < near_end(still) < .012
    turns = beside(P.Sphere(radius=.01).shift((.04, -9.97, 1)))
    turns.play(turns.camera.animate.set(look_at=(50, -10, 1)))
    assert .001 < near_end(turns) < .012
    comes = beside(P.Sphere(radius=1), at=(0, -1e7, 0), look_at=(0, 50, 0))
    comes.play(comes.camera.animate(run_time=2).set(at=(0, -1 - 1e-4, 0)))
    assert 1e-5 < near_end(comes) < 3e-5
    round_it = beside(P.Sphere(radius=.01).shift((5.03, 0, 0)), at=(0, -5, 0), look_at=(0, 0, 0))
    round_it.play(round_it.camera.animate.orbit(350 * D))
    assert .003 < near_end(round_it) < .005, "on the arc, where no chord comes"


def test_a_sheared_solid_is_no_farther_than_it_is() -> None:
    """As an imported model's can be, whose parts are turned under a group that is stretched."""
    from palladion.three_d.nearest import Solid, Way, nearest

    cube, turn = P.Box().node.mesh, np.eye(4)
    turn[:2, :2] = np.array([[1, -1], [1, 1]]) / 2**.5
    points = cube[0].reshape(-1, 3) / np.abs(cube[0]).max()
    solid = Solid(np.diag([100., 1, 1, 1]) @ turn, points, cube[1].reshape(-1, 3), points.min(0).astype(float), points.max(0).astype(float))
    at = np.array([[0, 2**.5 + .02, 0]])
    assert .01 < nearest([Way(lambda s: np.repeat(at, len(s), 0), np.zeros(1))], [solid], 1) < .0201


def test_what_is_every_animations_is_the_cameras_too(monkeypatch) -> None:
    from palladion.timeline.animation import Animation

    monkeypatch.setattr(Animation, "__init__", Animation.__init__)
    Animation.set_default(run_time=4, rate_func=P.linear)
    s = scene(fps=30, at=(0, -10, 0))
    turn = s.camera.animate.orbit(60 * D)
    s.play(turn)
    assert turn.run_time == 4 and turn.rate_func is P.linear


@pytest.mark.parametrize("a, b", [(200, .01), (5, 5), (.01, 200)])
def test_a_camera_that_stays_turns_evenly_however_far_each_thing_is(poses, a, b) -> None:
    """Between two equally far this is the straight way it always went."""
    s = scene(fps=10, at=(0, 0, 0), look_at=(0, a, 0))
    s.play(s.camera.animate(run_time=2, rate_func=P.linear).set(look_at=(b, 0, 0)))
    s.wait(.2)
    _, frames = poses(s, 0, 5, 10, 15, 20)
    turned = np.degrees([np.arctan2(-f[0, 2], -f[1, 2]) for f in frames])
    assert turned == pytest.approx([0, 18.43, 45, 71.57, 90], abs=.1)


@pytest.fixture
def lenses(tmp_path, pld_ir):  # noqa: F811
    """The lens of the camera on frames of a scene: how wide it is, and how far ahead what is sharp."""
    def at(s, *frames):
        (wire := tmp_path / "s.wire").write_bytes(s.to_wire())
        subprocess.run([pld_ir, "build", str(wire), "-o", str(tmp_path / "s.pldn")], check=True, capture_output=True)
        got = [json.loads(subprocess.run([pld_ir, "snapshot", str(tmp_path / "s.pldn"), "--frame", str(k)], check=True, capture_output=True,
                                         text=True).stdout)["view"]["steps"][0] for k in frames]
        return [(_number(c.get("aperture", 0)), _number(c.get("focus", 0))) for c in got]
    return at


def test_what_is_sharp_of_a_solid_is_the_side_that_the_camera_sees(lenses) -> None:
    """As it moves, as another is taken, and of a flat box that stands across."""
    s = scene(fps=10, at=(0, -10, 0), look_at=(0, 0, 0))
    ball, box = P.Sphere(radius=.5), P.Box(4, .2, 3).shift((0, 6, 0))
    s.add(ball, box)
    s.camera.set(aperture=.2, focus=ball)
    s.play(ball.animate(run_time=1, rate_func=P.linear).shift((3, 2, 1)))
    s.play(s.camera.animate(run_time=1).set(focus=box, aperture=.05))
    s.wait(.2)
    s.camera.focus = (0, 4, 0)
    s.wait(.5)
    assert lenses(s, 0, 5, 10, 21, 24) == [pytest.approx(v, abs=1e-5) for v in ((.2, 9.5), (.2, 10.5), (.2, 11.5), (.05, 15.9), (.05, 14))]


def test_it_is_that_side_too_where_what_the_camera_looks_at_is_seen_aside(lenses, poses) -> None:
    """Of a flat box, which is as deep as the camera is turned to it."""
    s = scene(at=(0, -10, 0), look_at=(0, 0, 0), seen_at=6 * P.RIGHT)
    box = P.Box(4, .2, 3)
    s.add(box)
    s.camera.set(aperture=.2, focus=box)
    s.wait(.2)
    ((_, sharp),), (_, (turn,)) = lenses(s, 0), poses(s, 0)
    back = turn[:, 2]
    assert abs(back[0]) > .25
    assert sharp == pytest.approx(-10 * back[1] - np.linalg.norm(back * (2, .1, 1.5)), abs=1e-4)


def test_a_camera_may_say_what_is_sharp_before_it_has_a_scene(tmp_path, pld_ir) -> None:  # noqa: F811
    """A scene's own, whose frame may come nearer over drawings; and a view's."""
    stands = {"at": (0, -10, 0), "look_at": (0, 0, 0)}

    def lens(s, *frames):
        film = Evaluated(pld_ir, s, tmp_path)
        return [film.prop("eye", name, k)[0] for name in ("aperture", "focus_distance") for k in frames]

    def solids(before, after=lambda camera, ball, box: None):
        ball, box = P.Sphere(radius=.5), P.Box(4, .2, 3).shift((0, 6, 0))
        s = P.Scene(fps=10, camera=before(ball, box))
        s.add(ball, box)
        after(s.camera, ball, box)
        s.wait(.2)
        return lens(s, 0)

    def drawings(camera, after=lambda camera: None):
        s = P.Scene(fps=10, camera=camera)
        s.add(P.Square().at_distance(30))
        after(s.camera)
        s.play(s.camera.frame.animate(run_time=1, rate_func=P.linear).scale(.5))
        return lens(s, 0, 5, 9)

    assert solids(lambda ball, box: P.Camera(**stands, aperture=.2, focus=ball, key="eye")) == pytest.approx([.2, 9.5], abs=1e-5)
    between = solids(lambda ball, box: P.Camera(**stands, key="eye").sharp_between(ball, box))
    assert between == pytest.approx(solids(lambda ball, box: P.Camera(**stands, key="eye"), lambda camera, ball, box: camera.sharp_between(ball, box)), rel=1e-6)

    s, ball = P.Scene(fps=10), P.Sphere(radius=.5)
    s.add(ball, P.View(P.Camera(**stands, aperture=.2, focus=ball, key="eye"), width=4, height=4))
    s.play(ball.animate(run_time=1, rate_func=P.linear).shift((0, 2, 0)))
    assert lens(s, 0, 5) == pytest.approx([.2, .2, 9.5, 10.5], abs=1e-5)

    # A camera that says where it stands looks over the same drawings, which stand at a distance by a word of their own.
    assert drawings(P.Camera(**stands, aperture=.2, focus=(0, 8, 0), key="eye"))[:3] == pytest.approx([.2] * 3, abs=1e-6)
    first = drawings(P.Camera(aperture=.2, focus=(0, 8, 0), key="eye"))
    assert first[3] > first[5] + 1
    assert first == pytest.approx(drawings(P.Camera(key="eye"), lambda camera: camera.set(aperture=.2, focus=(0, 8, 0))), abs=1e-6)


def test_two_solids_are_sharp_with_all_between_them(lenses) -> None:
    s = scene(at=(0, -10, 0), look_at=(0, 0, 0))
    near, far = P.Sphere(radius=1).shift((0, -5, 0)), P.Sphere(radius=1).shift((2, 6, 0))
    s.add(near, far)
    s.camera.sharp_between(near, far)
    s.wait(.2)
    ((wide, sharp),) = lenses(s, 0)
    assert sharp == pytest.approx(2 / (1 / 4 + 1 / 15), rel=1e-5)
    px = 540 / np.tan(np.arctan(4 / 20)) * wide  # how wide a disc is, of 1080 lines, for each 1 / distance
    assert [px * abs(1 / z - 1 / sharp) for z in (4, 15)] == pytest.approx([1, 1], rel=.01)


def test_to_a_thing_it_turns_as_long_as_to_the_point_where_that_stands() -> None:
    def takes(look, before=lambda s, thing: None) -> float:
        s = scene(fps=30, at=(0, -9, 0), look_at=(0, 0, 0))
        ball, held = P.Dot3D(point=(9, 0, 0)), P.Sphere(radius=.3).shift((9, 0, 0))
        away = P.Sphere(radius=.3)
        things = dict(point=(9, 0, 0), ball=ball, group=P.Group(held), away=away)
        s.add(ball, things["group"], away)
        if look == "away":
            s.play(away.animate.move_to((9, 0, 0)))
        turn = s.camera.animate.set(look_at=things[look])
        s.play(turn)
        s.wait(.1)
        s.to_wire()
        return turn.run_time

    assert takes("point") == pytest.approx(2.25, abs=.1)
    assert [takes(k) for k in ("ball", "group", "away")] == [takes("point")] * 3


def test_the_near_end_is_found_too_where_things_are_looked_at_and_not_points() -> None:
    """A camera close above a table looks at a far wall, and then at the grain beside it."""
    table, grain = P.Box(1.6, .9, .04).shift((0, 0, .73)), P.Sphere(radius=2e-6).shift((0, 0, .75 + 2e-6))
    far = P.Dot3D(point=(0, 3.9, 1.2), radius=.2)
    s = beside(table, grain, far, at=(0, -1.2, 1.3), look_at=far)
    s.play(s.camera.animate.set(at=(-5e-6, -1.5e-5, .75 + 6e-6)))
    s.play(s.camera.animate.set(look_at=grain))
    assert near_end(s) < 6e-6 / 4


def test_from_a_far_thing_to_a_near_one_the_turn_is_even_too_where_things_are_named(poses) -> None:
    s = P.Scene(fps=10)
    far, near = P.Sphere(radius=5).shift((0, 200, 0)), P.Sphere(radius=.001).shift((.01, 0, 0))
    s.add(far, near)
    s.camera.set(at=(0, 0, 0), look_at=far)
    s.play(s.camera.animate(run_time=2, rate_func=P.linear).set(look_at=near))
    s.wait(.2)
    _, frames = poses(s, 0, 5, 10, 15, 20)
    assert np.degrees([np.arctan2(-f[0, 2], -f[1, 2]) for f in frames]) == pytest.approx([0, 18.43, 45, 71.57, 90], abs=.1)

@pytest.mark.parametrize("over", [(0, 1, .4), (0, .2, 1), (.05, 0, 1)])
def test_a_turn_is_the_same_however_far_the_things_are(poses, over) -> None:
    """From one direction to another only those count, straight overhead too, where the way that is up turns with it."""
    def frames(a, b):
        s = P.Scene(fps=10)
        s.add(P.Sphere(radius=.1).shift((3, 0, 0)))
        s.camera.set(at=(0, 0, 0), look_at=tuple(a * v for v in over))
        s.play(s.camera.animate(run_time=2, rate_func=P.linear).set(look_at=(.03 * b, -b, .9 * b)))
        s.wait(.2)
        return poses(s, 0, 4, 8, 10, 12, 16, 20)[1]

    even = frames(5 / np.linalg.norm(over), 5 / np.hypot(np.hypot(.03, 1), .9))
    assert frames(200, .01) == pytest.approx(even, abs=2e-3)


def test_a_turn_to_the_other_side_goes_through_the_camera_however_near_that_is() -> None:
    s = P.Scene(fps=10)
    s.add(P.Sphere(radius=.1).shift((3, 0, 0)))
    s.camera.set(at=(0, 0, 0), look_at=(0, 200, 0))
    s.play(s.camera.animate.set(look_at=(0, -.01, 0)))
    with pytest.raises(DiagnosticError, match="straight through"):
        s.to_wire()
