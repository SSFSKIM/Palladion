"""A camera that is directed by the picture: where in the frame a thing is seen (`Camera.seen_at`)."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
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
