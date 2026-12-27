"""Ropes (`P.Rope`): how one hangs as it begins, what holds it, and what the package then has."""

import numpy as np
import pytest

import palladion as P
from palladion.core import bakes
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d.rope import _along, _hangs, _quaternions
from palladion.three_d.tests.test_cloth import Package


@pytest.fixture(autouse=True)
def own_store(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    monkeypatch.setattr(bakes, "made", False)


def even(knots):
    d = np.linalg.norm(np.diff(knots, axis=0), axis=1)
    return np.ptp(d) < 1e-9 * d.mean()


def test_it_begins_as_a_rope_of_its_length_hangs():
    a, b = np.array([0, 1, 2.]), np.array([.8, 1.6, 2.2])
    k = _hangs(a, b, 1.5, 40)
    assert np.allclose(k[[0, -1]], [a, b]) and even(k) and np.linalg.norm(np.diff(k, axis=0), axis=1).sum() == pytest.approx(1.5)
    d = np.diff(k, axis=0)
    slope = d[:, 2] / np.hypot(d[:, 0], d[:, 1])
    assert np.allclose(np.diff(slope), np.diff(slope).mean())  # what each link pulls sideways is one, and each bears one link more
    assert np.allclose(d[:, 0] * (b[1] - a[1]), d[:, 1] * (b[0] - a[0]))


def test_it_goes_through_places_in_even_steps():
    t = np.linspace(0, np.pi, 300)
    k = _along(np.stack([np.cos(t), np.sin(t), 0 * t], 1), 17)
    assert len(k) == 18 and even(k) and np.allclose(k[-1], (-1, 0, 0)) and np.allclose(np.linalg.norm(k, axis=1), 1, atol=1e-3)


def test_quaternions_of_any_turn():
    from palladion.mobject.frame import quaternion_matrix
    q = np.random.default_rng(1).standard_normal((40, 4))
    q /= np.linalg.norm(q, axis=1, keepdims=True)
    got = _quaternions(np.stack([quaternion_matrix(list(v)) for v in q]))
    assert np.allclose(np.abs((got * q).sum(1)), 1)


def test_what_holds_it_and_what_the_package_has():
    scene = P.Scene(fps=30)
    beam, bucket, lamp = P.Box(2, .1, .1).shift((0, 0, 2.05)), P.Box(.2, .2, .2).shift((0, 0, .9)), P.Sphere(radius=.05).shift((.05, 0, 1.5))
    rope = P.Rope((0, 0, 2), (0, 0, 1), ties=(beam, bucket), radius=.01)
    loose = P.Loose(rope, bucket, lamp, touches=beam, joints=P.Hinge(lamp, rope, at=(0, 0, 1.5)))
    scene.add(beam, loose)
    scene.play(P.Wait(1))
    joints, n = loose._run.joints, len(rope.rods)
    assert n == 20 and rope.length == pytest.approx(1)
    between = [q for q in joints if q.a_row is not None and q.b_row is not None]
    assert [(q.a_row, q.b_row) for q in between] == [(i, i + 1) for i in range(n - 1)]
    top, bottom, whole, hangs = [q for q in joints if q not in between]
    assert (top.a_row, bottom.a_row) == (0, n - 1) and top.b is beam.node and bottom.b is bucket.node
    assert np.allclose(bottom.places, [[0, 0, .025, 0, 0, .5]]) and np.allclose(top.places[0, 2:], [-.025, 0, 0, -.5])  # a box is as large as its node says
    assert whole.a is bucket.node and whole.b is beam.node and whole.slack == pytest.approx(1)
    assert hangs.a is lamp.node and hangs.b is rope.rods.node and hangs.b_row in (9, 10)
    p = Package(scene)
    _, bake = p.of("Bake")
    solver = p.table(fb.StiffSolver, bake.Solver())
    q = solver.Joints(3)
    assert (q.ARow(), q.BRow()) == (3, 4) and p.nodes[q.A()].KindType() == fb.NodeKind.Copies and solver.Joints(n - 1).BRow() == 0xFFFFFFFF
    _, rig = p.of("Rig")
    assert rig.InputsLength() == 7 * n


@pytest.mark.parametrize("said, says", [
    (dict(kind="wool"), "hemp, cotton"), (dict(length=.5), "apart"), (dict(ties=3), "ties"), (dict(radius=.3), "as long as it is thick"), (dict(length=1.5), "above each other"), (dict(strands=1), "strands")])
def test_what_is_no_rope(said, says):
    with pytest.raises(DiagnosticError, match=says):
        P.Rope((0, 0, 2), (0, 0, 1), **said)


def test_a_tie_to_what_is_not_there_is_refused():
    rope = P.Rope((0, 0, 2), (0, 0, 1), ties=(True, P.Cube(.1)))
    with pytest.raises(DiagnosticError, match="ties="):
        P.Loose(rope)
