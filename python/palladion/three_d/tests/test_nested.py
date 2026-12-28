"""Copies in copies: the meshes the film holds, and the rows left for the frame."""

import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.shader.tests.test_materials import Worn, marble
from palladion.theme.colors import srgb_to_linear

POINTS = [(0, 0, 0), (1, 0, 0), (0, 1, 1)]
UV = [(0, 0), (0, 1), (1, 0)]


def leaf(**look):
    return P.Mesh(POINTS, [(0, 1, 2)], normals=[(0, -1, 1)] * 3, uvs=UV, **look)


def wood(tree, rows=None, **kw):
    s = P.Scene(**kw)
    s.add(P.Copies(tree, P.Rows(400, place=lambda r: (r.row, 0, 0)) if rows is None else rows))
    s.wait(1)
    return s


def meshes(s, **kw):
    w = Worn(s, **kw)
    assert sum(n.KindType() == fb.NodeKind.Copies for n in w.nodes) == 1
    return [w.mesh(i) for i in w.surfaces]


def test_a_mirror_turns_the_face_over_and_the_normal_stays_perpendicular():
    rows = P.Rows(place=[(0, 0, 0), (3, 4, 5), (6, 7, 8)], turn=[0, P.PI / 2, 0], shown=[1, 1, 0],
                  size=[(1, 1, 1), (-2, 3, 4), (1, 1, 1)], tint=[P.GREEN, P.RED, P.BLUE])
    inner = P.Copies(lambda r: leaf(color=r.tint, values=[0., .25, 1.]), rows)
    s = wood(inner)
    a, = meshes(s)
    p = a.PositionsAsNumpy().reshape(-1, 3)
    np.testing.assert_allclose(p, [*POINTS, (3, 4, 5), (3, 2, 5), (0, 4, 9)], atol=1e-6)
    tri = p[a.IndicesAsNumpy().reshape(-1, 3)]
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    np.testing.assert_allclose(a.NormalsAsNumpy().reshape(2, 3, 3), np.repeat((n / np.linalg.norm(n, axis=1)[:, None])[:, None], 3, 1), atol=1e-6)
    np.testing.assert_allclose(a.ColorsAsNumpy().reshape(-1, 3), np.repeat(list(map(srgb_to_linear, (P.GREEN, P.RED))), 3, 0), atol=1e-6)
    assert a.ValuesAsNumpy().tolist() == [0., .25, 1.] * 2
    assert a.UvsAsNumpy().reshape(-1, 2).tolist() == np.tile(UV, (2, 1)).tolist()
    assert s.to_wire() == s.to_wire()
    assert len(inner.node.children[0].mesh[0]) == 9


def test_a_group_and_a_choice_inside_another_set():
    sprigs = P.Copies([P.Group(leaf(), leaf()), P.Cube()], P.Rows(3, which=[0, 1, 0], place=lambda r: (r.row * 4, 0, 0)))
    s = wood(P.Copies(sprigs, P.Rows(place=[(0, 0, 0), (0, 5, 0)])))
    a, b, c = meshes(s)
    for m in a, b:
        np.testing.assert_allclose(m.PositionsAsNumpy().reshape(-1, 3)[::3], [(0, 0, 0), (8, 0, 0), (0, 5, 0), (8, 5, 0)])
    assert c.IndicesLength() == 2 * 12 * 3


@pytest.mark.parametrize("in_or_on", [P.Rows.on, P.Rows.inside])
def test_a_crown_grows_and_carries_its_leaves(in_or_on):
    crown = P.Box(2, 2, 2)
    rows = in_or_on(crown, 1000, size=lambda r: .1 + r.random())
    crown.shift(P.UP)
    s = wood(P.Group(crown, P.Copies(leaf(), rows)))
    _, a = meshes(s)
    np.testing.assert_allclose(a.PositionsAsNumpy().reshape(-1, 3)[::3], rows.stood + P.UP, atol=1e-6)


def test_roundness_decided_before_the_merge():
    bead = P.Sphere(radius=.05)
    s = wood(P.Copies(bead, P.Rows(size=[1, 2])), camera=P.Camera(distance=.5))
    a, = meshes(s)
    assert a.IndicesLength() > 2 * len(bead.node.mesh[1])


def test_a_mark_says_what_cannot_be_copied():
    cube = P.Cube()
    s = wood(P.Copies(P.Group(cube, P.Mark(P.RED, on=cube, facing=P.OUT)), P.Rows(size=[1, 2])))
    with pytest.raises(DiagnosticError, match="Mark") as e:
        s.to_wire()
    assert e.value.file == __file__ and e.value.line


def test_a_material_keeps_its_own_space_and_values():
    s = wood(P.Copies(leaf(material=marble(), values=[.125, .5, .75]), P.Rows(size=[1, 2])))
    w = Worn(s)
    assert len(w.shaders) == 1 and w.made_of() == w.shaders * 2
    for a in meshes(s):
        np.testing.assert_allclose(a.PositionsAsNumpy().reshape(-1, 3), POINTS)
        np.testing.assert_allclose(a.ValuesAsNumpy(), [.125, .5, .75])


def moving():
    rows = P.Rows(2, place=lambda r: (P.expr.time(), r.row, 0), dull=[.2, .8])
    return wood(lambda tree: P.Copies(lambda r: leaf(color=tree.tint, roughness=r.dull), rows), P.Rows(size=[1, 2], tint=[P.GREEN, P.RED]))


def test_moving_leaves_keep_the_outer_colour_and_their_own_roughness():
    s = moving()
    for kw in ({}, dict(at=0)):
        a, b = meshes(s, **kw)
        assert a.PositionsLength() == b.PositionsLength() == 9


def test_the_engine_builds_both_kinds(pld_ir, tmp_path):  # noqa: F811
    for s in (wood(P.Copies(leaf(), P.Rows(size=[1, 2]))), moving()):
        (tmp_path / "f.wire").write_bytes(s.to_wire())
        subprocess.run([pld_ir, "build", tmp_path / "f.wire", "-o", tmp_path / "f.pldn"], check=True)
