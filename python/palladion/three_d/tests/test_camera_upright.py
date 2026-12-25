"""Which way is up in the picture of a camera that comes near straight above what it looks at, as the build finds it (cpp/eval
upright.h): in the frames that the engine evaluates."""

from __future__ import annotations

import json
import subprocess
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline.tests.test_at_distance import _map, _number, pld_ir  # noqa: F401

from .test_camera_place import D, follow, looking, poses, scene, turned_by  # noqa: F401

OVER = dict(at=(0.4, 9, 4))


def rolled(turns) -> np.ndarray:
    """How far the picture turns about the way it looks from each frame to the next, in degrees."""
    back, out = turns[:, :, 2], []
    for a, b, p, q in zip(turns[:-1], turns[1:], back[:-1], back[1:]):
        axis = np.cross(p, q)
        moved = (p @ q) * a[:, 0] + np.cross(axis, a[:, 0]) + axis * (axis @ a[:, 0]) / (1 + p @ q)
        out.append(np.degrees(np.arctan2(moved @ b[:, 1], moved @ b[:, 0])))
    return np.abs(out)


def view(turns) -> np.ndarray:
    return np.degrees(np.arccos(np.clip(np.einsum("ni,ni->n", turns[:-1, :, 2], turns[1:, :, 2]), -1, 1)))


def wire_and_package(s, pld_ir, tmp_path, name="s"):  # noqa: F811
    wire, package = tmp_path / f"{name}.wire", tmp_path / f"{name}.pldn"
    wire.write_bytes(s.to_wire())
    built = subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], capture_output=True, text=True)
    return package if built.returncode == 0 else built.stdout + built.stderr


def snapshot(pld_ir, package, f):  # noqa: F811
    got = subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(f)], capture_output=True, text=True)
    assert got.returncode == 0, got.stdout + got.stderr
    return json.loads(got.stdout)


def test_two_moves_at_once_over_the_top_do_not_spin_the_picture(poses):  # noqa: F811
    s = scene(fps=30, at=(0, -9, 4))
    s.play(s.camera.animate(run_time=1).set(at=(0.3, 0.2, 9)), s.camera.animate(run_time=1.6).set(**OVER))
    s.wait(.5)
    _, turn = poses(s, *range(0, 62))
    assert (rolled(turn) < 6 * view(turn) + .5).all()
    assert rolled(turn)[50:] == pytest.approx(0, abs=1e-3)  # it stands as the camera does
    assert turn[-1] == pytest.approx(looking(OVER["at"], (0, 0, 0)), abs=1e-4)


def test_a_thing_that_is_followed_overhead_is_followed_without_a_spin(poses):  # noqa: F811
    s = scene(fps=30, at=(0, -6, 5))
    at = P.ValueTracker(-6)
    s.camera.at = (0.05, at.get_value(), 6)
    s.play(at.animate(run_time=2).set_value(6))
    _, turn = poses(s, *range(0, 60, 2))
    assert (rolled(turn) < 6 * view(turn) + .5).all()


def test_the_picture_stops_as_the_camera_does_and_waits_as_it_would_have_stood_there(poses):  # noqa: F811
    s = scene(fps=20, at=(0, -9, 4))
    s.play(s.camera.animate(run_time=1).set(at=(0.2, 0.3, 8)))
    s.wait(1)
    s.play(s.camera.animate(run_time=1).set(**OVER))
    _, turn = poses(s, *range(20, 40, 3))
    assert turned_by(turn).max() < .02  # the rounding of what is printed
    assert turn[0][:, 0] == pytest.approx([1, 0, 0], abs=.05)  # by the azimuth stated last, -90 degrees: x to the right


def test_the_end_of_a_film_changes_nothing_at_its_beginning(pld_ir, tmp_path):  # noqa: F811
    def film(last):
        s = scene(fps=10, at=(0, -9, 4))
        s.play(s.camera.animate(run_time=2).set(at=(0.2, 3, 8)))
        s.play(s.camera.animate(run_time=12, rate_func=P.linear).set(at=(0.2, 3.1, 8)))
        s.play(s.camera.animate(run_time=1).set(at=last))
        s.wait(.2)
        return wire_and_package(s, pld_ir, tmp_path, str(last[0]))

    def key(package, f):
        return snapshot(pld_ir, package, f)["view"]["steps"][0]["view_from_world"]

    one, other = film((0.1, 0.2, 7)), film((-6, 2, 1))
    for f in (0, 11, 17, 19, 40):
        assert key(one, f) == key(other, f), f


def test_who_never_comes_near_says_nothing_of_it():
    s = scene(at=(0, -9, 4))
    s.play(s.camera.animate.set(at=(7, 3, 5)))
    s.to_wire()
    assert s.camera.node.upright is None


def test_a_label_stays_beside_its_thing_overhead_and_one_frame_is_the_films(poses, pld_ir, tmp_path):  # noqa: F811
    s = scene(fps=20, at=(0, -9, 4))
    ball = P.Sphere(radius=.2).move_to((1, 1, 0))
    dot = P.Dot()
    s.add(ball, dot)
    dot.always.move_to(s.camera.project(ball))
    s.play(s.camera.animate(run_time=1).set(**OVER))
    s.wait(.2)
    whole = wire_and_package(s, pld_ir, tmp_path)
    for f in (6, 11, 15):
        shown = snapshot(pld_ir, whole, f)
        (eye,), (turn,) = poses(s, f)
        p = np.subtract((1, 1, 0), eye) @ turn
        at = _map(shown["overlay"]["steps"][0]["draws"][0])[4:]
        assert at == pytest.approx(p[:2] * 20 / -p[2], abs=1e-4), f  # 20 units of the frame ahead one is one
        wire, package = tmp_path / "one.wire", tmp_path / "one.pldn"
        wire.write_bytes(s.to_wire(at=Fraction(f, 20)))
        assert subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], capture_output=True).returncode == 0
        assert snapshot(pld_ir, package, f)["view"]["steps"] == shown["view"]["steps"], f


def test_where_it_stands_by_how_its_own_picture_is_rolled_is_refused(pld_ir, tmp_path):  # noqa: F811
    s = scene(fps=10, at=(0, -9, 4))
    ball, x = P.Sphere(radius=.2).move_to((1, 1, 0)), P.ValueTracker(0)
    s.camera._leans = P.ValueTracker(0.0)  # as when a first hand-over has found that it needs one
    s.camera._aim()
    x.set_value(s.camera.project(ball)[0] * .1)
    s.camera.look_at = (x.get_value(), 0, 0)
    s.play(s.camera.animate(run_time=1).set(**OVER))
    said = wire_and_package(s, pld_ir, tmp_path)
    assert isinstance(said, str) and "EXPR_READ_CYCLE" in said, said
