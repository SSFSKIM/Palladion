"""Ropes (`P.Rope`): how one hangs as it begins, what holds it, and what the package then has."""

import numpy as np
import pytest

import palladion as P
from palladion.core import bakes
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d.joints import _in_scene, _stands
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


def anchors(joint):
    """The places of a joint in the scene, as each of its two has them: of a rope's rod by the row that it begins with."""
    out = []
    for node, row, at in ((joint.a, joint.a_row, joint.places[:, :3]), (joint.b, joint.b_row, joint.places[:, 3:])):
        if row is not None:
            from palladion.mobject.frame import quaternion_matrix
            place, turn = np.split(node.loose.copied.starts[row].astype(float), [3])
            at, node = at @ quaternion_matrix(list(turn)).T + place, node.parent
        out.append(at if node is None else _in_scene(node, at))
    return out


def moved_ones():
    yield lambda rope, lamp: rope.shift((1, 2, 3)), np.eye(3), (1, 2, 3)
    turn = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1.]])
    yield lambda rope, lamp: rope.rotate(P.PI / 2, about_point=(0, 0, 0)), turn, (0, 0, 0)
    yield lambda rope, lamp: P.Group(rope, lamp).rotate(P.PI / 2, about_point=(0, 0, 0)).shift((1, 0, 0)), turn, (1, 0, 0)
    yield lambda rope, lamp: P.Group(rope, lamp).scale(2, about_point=(0, 0, 0)), 2 * np.eye(3), (0, 0, 0)


@pytest.mark.parametrize("which", range(4))
@pytest.mark.parametrize("tied", [False, True])
def test_a_rope_that_was_moved_is_in_one_place(which, tied):
    move, L, t = list(moved_ones())[which]
    at = lambda *p: np.array(p) @ L.T + t  # noqa: E731
    lamp = P.Sphere(radius=.05).shift((.05, 0, 1.5))
    bucket = P.Box(.2, .2, .2).move_to(at(0, .3, .9))
    rope = P.Rope((0, 0, 2), (0, .3, 1), ties=(True, bucket) if tied else (None, None), radius=.01)
    was, strands = rope._skin.mesh[0].copy(), len(rope.rods)
    move(rope, lamp)
    if which < 2:
        lamp.move_to(at(.05, 0, 1.5))
    loose = P.Loose(rope, bucket, lamp, joints=[P.Hinge(lamp, rope, at=at(0, .15, 1.5)), P.Tether(bucket, rope, to=at(0, .03, 1.9))])
    size = abs(np.linalg.det(L)) ** (1 / 3)
    assert rope.radius == pytest.approx(.01 * size) and rope.length == pytest.approx(size * np.hypot(1, .3)) and len(rope.rods) == strands
    starts = rope.rods.node.loose.copied.starts
    middles = np.array([[0, 0, 2]]) + (np.arange(strands)[:, None] + .5) / strands * np.array([[0, .3, -1]])
    assert np.allclose(starts[:, :3], at(0, 0, 0) + middles @ L.T, atol=1e-6)  # the rows,
    for node in (rope.rods.node, rope.submobjects[1].node):  # and nothing puts them, or the skin that goes by them, anywhere else
        M, by = _stands(node)
        assert np.allclose(M, np.eye(3)) and np.allclose(by, 0)
    assert np.allclose(rope._skin.mesh[0], was * size)
    for q in loose._run.joints:
        if not q.slack:
            a, b = anchors(q)
            assert np.allclose(a, b, atol=1e-6)
    ends = [q for q in loose._run.joints if q.a is rope.rods.node and not q.b_row and q.b is not rope.rods.node]
    assert len(ends) == 2 * tied and (not tied or np.allclose(anchors(ends[0])[0], at(0, 0, 2), atol=1e-6) and np.allclose(anchors(ends[1])[0], at(0, .3, 1), atol=1e-6))
    assert np.allclose(anchors(loose._run.joints[-2])[1], at(0, .15, 1.5), atol=1e-6)


def test_a_rope_that_is_stretched_or_that_a_play_moved_is_refused():
    with pytest.raises(DiagnosticError, match="stretched"):
        P.Loose(P.Rope((0, 0, 2), (0, 0, 1)).stretch(2, 0))
    scene, rope = P.Scene(), P.Rope((0, 0, 2), (0, 0, 1))
    scene.play(rope.animate.shift((1, 0, 0)))
    with pytest.raises(DiagnosticError, match="a play or a value has moved"):
        P.Loose(rope)


def test_a_rope_turns_about_its_middle():
    rope, lamp = P.Rope((0, 0, 2), (1, 0, 2)), P.Sphere(radius=.05).shift((.5, 0, 1.9))
    assert (rope.width, rope.depth, rope.height) == pytest.approx((1.02, .02, .02))
    rope.rotate(P.PI / 2)
    assert np.allclose(rope.get_center(), (.5, 0, 2), atol=1e-6)
    P.Group(rope, lamp).rotate(P.PI / 2, about_point=rope.get_center())
    P.Loose(rope, lamp, joints=P.Hinge(lamp, rope, at=(.5, 0, 2)))
    assert np.allclose(rope._knots[[0, -1]], [(1, 0, 2), (0, 0, 2)], atol=1e-6)


def test_a_rope_and_its_copy_are_two():
    rope = P.Rope((0, 0, 2), (0, 0, 1))
    other = rope.copy().shift((1, 0, 0))
    P.Loose(rope, other)
    assert rope.rods.node.table is not other.rods.node.table and np.allclose(other.rods.node.loose.copied.starts[:, 0], 1) and np.allclose(rope.rods.node.loose.copied.starts[:, 0], 0)


@pytest.mark.parametrize("n", [20, 21, 30, 31])
@pytest.mark.parametrize("to", [(.02, 0, 0), (.03, .02, .021), (.04, 0, -.03), (.01, 0, .4)])
def test_ends_nearer_than_a_link_is_long(n, to):
    a, b = np.array([0, 0, 2.]), np.array([0, 0, 2.]) + to
    k = _hangs(a, b, 1.5, n)
    d = np.linalg.norm(np.diff(k, axis=0), axis=1)
    assert np.allclose(d, 1.5 / n, rtol=1e-6, atol=0) and np.allclose(k[[0, -1]], [a, b], atol=1e-12) and k[:, 2].min() < 1.6
    assert len(P.Rope(a, b, length=1.5, radius=.0101).rods) == 30


def test_a_tether_without_a_place_goes_to_half_way_along_the_rope():
    lamp, rope = P.Sphere(radius=.05).shift((0, 0, .3)), P.Rope((-.4, 0, 2), (.4, 0, 2), length=1.6).shift((1, 0, 0))
    lamp.shift((1, 0, 0))
    q = P.Loose(rope, lamp, joints=P.Tether(lamp, rope))._run.joints[-1]
    at = anchors(q)[1][0]
    assert np.allclose(at, rope._knots[len(rope.rods) // 2], atol=1e-6) and at[2] < 1.4 and q.slack == pytest.approx(at[2] - .3)
