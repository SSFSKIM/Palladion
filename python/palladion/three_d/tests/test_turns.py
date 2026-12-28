"""`P.turn`, and which way of the world is up in a camera's picture (`Camera.up`)."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import quaternion_matrix
from palladion.three_d.camera import _at_start
from palladion.timeline.tests.test_at_distance import _map, _number, pld_ir  # noqa: F401

from .test_camera_place import D, looking, poses, scene  # noqa: F401
from .test_copies import columns, refused, value

RNG = np.random.default_rng(4)


def matrices(turns) -> np.ndarray:
    return np.stack([quaternion_matrix(tuple(map(float, q))) for q in np.reshape(turns, (-1, 4))])


@pytest.mark.parametrize("first, second", [("x", "z"), ("z", "x"), ("y", "z"), ("z", "y"), ("x", "y"), ("y", "x")])
def test_the_first_axis_points_exactly_and_the_second_as_nearly_as_it_can(first, second) -> None:
    a, b = RNG.normal(size=(2, 40, 3))
    b[0], a[1] = -3 * a[0], -np.eye(3)["xyz".index(first)]  # one that says no more than the first, and an opposite
    m = matrices(P.turn(**{first: a, second: b}))
    assert np.allclose(m.transpose(0, 2, 1) @ m, np.eye(3)) and np.allclose(np.linalg.det(m), 1)
    unit = a / np.linalg.norm(a, axis=1, keepdims=True)
    assert np.allclose(m[:, :, "xyz".index(first)], unit)
    nearest = b - (b * unit).sum(1, keepdims=True) * unit
    assert np.allclose(m[1:, :, "xyz".index(second)], (nearest / np.linalg.norm(nearest, axis=1, keepdims=True))[1:])
    # Of values that change, the same.
    for i in range(4):
        live = P.turn(**{first: tuple(c + 0 * X.time() for c in a[i]), second: tuple(b[i])})
        assert np.allclose(matrices([value(q) for q in live])[0], m[i], atol=1e-6)


@pytest.mark.parametrize("axis", "xyz")
def test_one_axis_goes_there_by_the_shortest_way(axis) -> None:
    own, to = np.eye(3)["xyz".index(axis)], RNG.normal(size=(20, 3))
    to[0], to[1] = -own, own
    m = matrices(P.turn(**{axis: to}))
    unit = to / np.linalg.norm(to, axis=1, keepdims=True)
    assert np.allclose(m @ own, unit)
    assert np.allclose(np.trace(m, axis1=1, axis2=2), 1 + 2 * unit @ own)  # by no more than the angle between the two
    assert np.allclose(matrices(P.turn(P.PI / 3, P.RIGHT))[0], P.rotation_matrix(P.PI / 3, P.RIGHT))


@pytest.mark.parametrize("wrong, says", [
    (dict(x=P.RIGHT, y=P.UP, z=P.OUT), "the third follows"), (dict(), "where the thing's own axes point"), (dict(forward=P.UP), "forward"),
    (dict(angle=1, x=P.UP), "not both")])
def test_a_turn_said_wrongly_is_refused(wrong, says) -> None:
    with pytest.raises(TypeError, match=says):
        P.turn(**wrong)
    with pytest.raises(ValueError, match="no length in row 1"):
        P.turn(z=[(0, 0, 1), (0, 0, 0)])


def test_a_turn_by_its_former_name_is_the_same() -> None:
    """Films made before the fifty-second landing say `P.quaternion`."""
    angles = np.linspace(-3, 3, 5)
    assert np.array_equal(P.quaternion(angles, (1, 2, 3)), P.turn(angles, (1, 2, 3)))
    assert np.array_equal(P.quaternion(.4), P.turn(.4))


def test_rows_take_a_rotation_matrix_wherever_they_take_a_turn() -> None:
    q = P.turn(x=RNG.normal(size=(5, 3)), z=RNG.normal(size=(5, 3)))
    m = matrices(q)
    same = lambda rows: np.allclose(matrices(columns(rows)["turn"].values), m)  # noqa: E731
    assert same(P.Rows(5, turn=q)) and same(P.Rows(turn=m)) and same(P.Rows(turn=[a.tolist() for a in m]))
    assert np.allclose(matrices(columns(P.Rows(3, turn=m[0]))["turn"].values), m[0])
    one = P.Rows(2, turn=lambda r: P.rotation_matrix(.4, P.UP))
    assert len(columns(one)["turn"].formula) == 4
    moved = P.Rows.from_samples(2, dict(turn=np.stack([m, m[::-1]])))
    assert np.allclose(matrices([value(v, .5) for v in moved[1].turn])[0], m[3], atol=1e-6)
    for off, says in ((2 * m, "at right angles"), (m * [1, 1, -1], "mirrors")):
        with refused("TABLE_INVALID", says):
            P.Rows(turn=off)


def test_what_is_said_to_be_up_is_up_and_stays_so(poses) -> None:
    lean = np.array((.5, .2, 1.))
    s = scene(at=(0, -10, 0), up=lean)
    s.play(s.camera.animate(run_time=1).set(at=(8, -3, 4)))
    s.play(s.camera.animate(run_time=1).orbit(50 * D, 20 * D))
    eyes, turn = poses(s, 0, 5, 10, 15, 20)
    assert turn == pytest.approx(np.stack([looking(e, (0, 0, 0), up=lean) for e in eyes]), abs=1e-5)
    assert np.allclose([_at_start(v) for v in P.Camera(at=(0, -9, 0), up=(1, 0, 1)).up], (2**-.5, 0, 2**-.5))


def test_it_goes_to_what_is_up_and_leaves_it_without_a_jump(poses) -> None:
    s = scene(fps=20, at=(0, -10, 2))
    s.play(s.camera.animate(run_time=1).set(up=(1, 0, 0)))
    s.play(s.camera.animate(run_time=1).set(at=(6, -6, 5), up=(0, 0, 1)))
    s.play(s.camera.animate(run_time=1).set(roll=.5))
    eyes, turn = poses(s, *range(61))
    assert turn[20] == pytest.approx(looking(eyes[20], (0, 0, 0), up=(1, 0, 0)), abs=1e-5)
    assert turn[40] == pytest.approx(looking(eyes[40], (0, 0, 0)), abs=1e-5)
    step = np.degrees(np.arccos(np.clip((np.einsum("nij,nij->n", turn[:-1], turn[1:]) - 1) / 2, -1, 1)))
    assert step.max() < 15


@pytest.mark.parametrize("before", [False, True])
def test_a_head_that_is_held_as_the_data_has_it_is_held_so_overhead_too(poses, before) -> None:
    """A dive over a thing by rows of place, forward and up; `before` it the camera stands straight above of itself."""
    t = np.linspace(0, np.pi, 41)[:, None]
    place = np.hstack([-9 * np.cos(t), 0 * t, 9 * np.sin(t)])
    up = np.hstack([np.sin(t), .3 + 0 * t, np.cos(t)])
    fly = P.Rows.from_samples(20, dict(place=place[:, None], forward=-place[:, None], up=up[:, None]),
                              time=X.clip(X.time() - (2 if before else 0), 0, 2))[0]
    s = scene(fps=20, at=(0, -4, 9) if before else (0, -9, 1))
    if before:
        s.play(s.camera.animate(run_time=1).set(at=(0, 0, 9)))
        s.wait(1)
    s.camera.set(at=fly.place, look_at=fly.place + fly.forward, up=fly.up)
    s.wait(2)
    first = 40 if before else 0
    eyes, turn = poses(s, *range(first, first + 40))
    assert eyes == pytest.approx(place[:40], abs=1e-3)
    want = np.stack([looking(e, (0, 0, 0), up=u) for e, u in zip(place[:40], up)])
    assert turn == pytest.approx(want, abs=1e-3)


def test_a_camera_takes_a_turn_in_any_of_its_forms(poses) -> None:
    want = looking((0, -10, 3), (0, 0, 0), up=(.3, 0, 1))
    for turn in (P.turn(z=want[:, 2], y=want[:, 1]), want, [list(map(float, r)) for r in want]):
        s = scene(at=(0, -10, 3), turn=turn)
        s.wait(.2)
        assert poses(s, 0)[1][0] == pytest.approx(want, abs=1e-6)


@pytest.mark.parametrize("said, says", [
    (dict(up=(0, 0, 1), roll=1), "State one"), (dict(up=(1, 0, 0), turn=(0, 0, 0, 1)), "which way is up"), (dict(up=(0, 0, 0)), "some length"),
    (dict(turn=np.eye(3) * 2), "no rotation"), (dict(turn=np.zeros((2, 4))), "one turn")])
def test_an_up_said_wrongly_is_refused(said, says) -> None:
    s = scene()
    with pytest.raises(DiagnosticError, match=says):
        s.camera.set(**said)
    with pytest.raises(DiagnosticError, match=says):
        s.camera.animate.set(**said)
