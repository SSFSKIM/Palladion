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
