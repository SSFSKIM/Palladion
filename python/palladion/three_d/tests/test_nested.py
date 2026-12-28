"""Copies in copies: the meshes the film holds, and the rows left for the frame."""

import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.core.tests.test_lights import constants
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.shader.tests.test_materials import Worn, marble
from palladion.theme.colors import srgb_to_linear

from .gltf_maker import png
from .test_model import robot  # noqa: F401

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
    inner = P.Copies(lambda r: leaf(color=r.tint, anisotropy=.5), rows)
    s = wood(inner)
    a, = meshes(s)
    p = a.PositionsAsNumpy().reshape(-1, 3)
    np.testing.assert_allclose(p, [*POINTS, (3, 4, 5), (3, 2, 5), (0, 4, 9)], atol=1e-6)
    tri = p[a.IndicesAsNumpy().reshape(-1, 3)]
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    np.testing.assert_allclose(a.NormalsAsNumpy().reshape(2, 3, 3), np.repeat((n / np.linalg.norm(n, axis=1)[:, None])[:, None], 3, 1), atol=1e-6)
    np.testing.assert_allclose(a.ColorsAsNumpy().reshape(-1, 3), np.repeat(list(map(srgb_to_linear, (P.GREEN, P.RED))), 3, 0), atol=1e-6)
    assert a.UvsAsNumpy().reshape(-1, 2).tolist() == np.tile(UV, (2, 1)).tolist()
    assert s.to_wire() == s.to_wire()
    assert len(inner.node.children[0].mesh[0]) == 9


def test_the_normal_between_corners_is_transformed_as_one_and_a_flat_sheet_is_kept():
    sheet = P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)],
                   normals=[(0, 0, 1), (.6, 0, .8), (0, .8, .6)], uvs=UV, anisotropy=.2)
    a, = meshes(wood(P.Copies(sheet, P.Rows(size=[(4, 1, 1), (1, 1, 0)]))))
    assert a.IndicesLength() == 6
    n, flat = a.NormalsAsNumpy().reshape(2, 3, 3).sum(1)
    np.testing.assert_allclose(n / n[2], np.array([.15, .8, 2.4]) / 2.4)
    np.testing.assert_allclose(flat / flat[2], [0, 0, 1])


def test_a_row_turn_is_a_direction_even_when_it_is_not_unit_length():
    rows = P.Rows(2, turn=[(0, 0, 1, 1), (0, 0, 1, -1)])
    a, = meshes(wood(P.Copies(leaf(), rows)))
    np.testing.assert_allclose(a.PositionsAsNumpy().reshape(-1, 3)[1::3], [(0, 1, 0), (0, -1, 0)], atol=1e-6)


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
        w = Worn(s, **kw)
        assert [constants(w.nodes[i])[fb.PropertyId.Roughness][0] for i in w.surfaces] == [.2, .8]
        table, = [i for i, node in enumerate(w.nodes) if node.KindType() == fb.NodeKind.Table]
        assert [w.comp.ColumnReads(i).Table() for i in range(w.comp.ColumnReadsLength())] == [table] * 3


def test_a_model_keeps_its_images_on_separate_surfaces(robot):  # noqa: F811
    def pictured(m):
        pixels = np.full((2, 2, 4), 255, np.uint8)
        image = m.add("images", bufferView=m.view(png(pixels)), mimeType="image/png")
        tex = m.add("textures", source=image)
        m.doc["materials"][1]["pbrMetallicRoughness"]["baseColorTexture"] = {"index": tex}
        for part in m.doc["meshes"][1]["primitives"]:
            part["attributes"]["TEXCOORD_0"] = m.rows(np.tile([(0., 0.), (1., 1.)], (4, 1)))

    s = wood(P.Copies(robot(pictured), P.Rows(size=[1, 2, 3])))
    w = Worn(s)
    assert [w.table(i, fb.Surface).MapsLength() for i in w.surfaces] == [0, 1, 0, 0, 0]
    parts = meshes(s)
    assert [p.IndicesLength() for p in parts] == [3 * 36] * 5
    uvs = parts[1].UvsAsNumpy().reshape(3, -1, 2)
    assert np.array_equal(uvs[0], uvs[1]) and np.array_equal(uvs[1], uvs[2])


def test_a_material_can_have_its_own_numbers_per_leaf():
    s = wood(P.Copies(lambda r: leaf(material=marble(grain=r.dull)), P.Rows(size=[1, 2], dull=[.2, .8])))
    w = Worn(s)
    assert [w.fields(i)["grain", 0] for i in w.made_of()] == [(.2,), (.8,)]


def test_a_function_cannot_read_the_wrong_row_of_the_same_table():
    t = P.Rows(tint=[P.BLUE, P.GREEN], size=[1, 2])
    with pytest.raises(DiagnosticError, match="same table"):
        P.Copies(lambda tree: P.Copies(lambda r: leaf(color=tree.tint), t), t)


def test_failing_to_merge_a_large_set_names_the_reason_and_the_way_out():
    t = P.Rows(20_000, place=lambda r: (P.expr.time(), r.row, 0))
    with pytest.raises(DiagnosticError, match="formula.*20000.*limit.*Fix:") as e:
        wood(P.Copies(leaf(), t)).to_wire()
    assert e.value.file == __file__ and e.value.line


def test_a_row_that_is_never_present_is_not_asked_for_its_place():
    rows = P.Rows.from_samples(1, {"place": np.zeros((2, 3, 3))}, there=[[True, False, False], [True, True, False]])
    assert len(meshes(wood(P.Copies(leaf(), rows)))) == 2


def test_a_thousand_distinct_materials_count_towards_the_limit():
    rows = P.Rows(1000, size=1, grain=lambda r: .1 + r.row / 1000)
    s = wood(P.Copies(lambda r: leaf(material=marble(grain=r.grain)), rows))
    with pytest.raises(DiagnosticError, match="material.*limit"):
        s.to_wire()


def test_a_leaf_on_a_surface_stretches_with_the_whole_even_when_written_out(pld_ir, tmp_path):  # noqa: F811
    from palladion.animation.tests.golden import Evaluated

    ball = P.Cube(2)
    rows = P.Rows.on(ball, at=[(.25, 0, 1)], up=P.OUT, along=P.RIGHT, dull=[.2])
    leafs = P.Copies(lambda r: leaf(roughness=r.dull, key="blade"), rows)
    trees = P.Copies(P.Group(ball, leafs), P.Rows(size=[1, 2])).stretch(8, 0, about_point=P.ORIGIN)
    s = P.Scene(fps=4)
    s.add(trees)
    s.play(trees.animate.shift(2 * P.UP), run_time=1, rate_func=P.linear)
    ev = Evaluated(pld_ir, s, tmp_path)
    for i in range(4):
        m = np.array([float.fromhex(x) for x in ev.node("blade", i)["world"]]).reshape(4, 4).T
        np.testing.assert_allclose(m[:3, :3], np.diag([8, 1, 1]), atol=1e-6)
        np.testing.assert_allclose(m[:3, 3], [2, .5 * i, 1], atol=1e-6)


def test_the_engine_builds_both_kinds(pld_ir, tmp_path):  # noqa: F811
    for make in (lambda: wood(P.Copies(leaf(), P.Rows(size=[1, 2]))), moving):
        s = make()
        (tmp_path / "f.wire").write_bytes(s.to_wire())
        subprocess.run([pld_ir, "build", tmp_path / "f.wire", "-o", tmp_path / "f.pldn"], check=True)
