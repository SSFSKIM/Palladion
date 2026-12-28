"""A mesh surface: what it refuses where it is written, the normals it carries, and the ones it computes."""

from __future__ import annotations

import math
import os

import numpy as np
import pytest

from palladion.core import Camera, Scene, Surface, meshes
from palladion.core.meshes import smoothed
from palladion.ir import builder, container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

TRIANGLE = [(0, 0, 0), (1, 0, 0), (0, 1, 0)]
CUBE = np.array([(x, y, z) for x in (0, 1) for y in (0, 1) for z in (0, 1)], float)
CUBE_FACES = np.array([(0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5), (0, 4, 5), (0, 5, 1),
                       (2, 3, 7), (2, 7, 6), (0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3)])


def ball(n=24):
    """A closed sphere of quads and pole fans, without a doubled vertex."""
    v = [(0, 0, 1.0)]
    v += [(math.sin(p) * math.cos(a), math.sin(p) * math.sin(a), math.cos(p))
          for p in np.linspace(0, math.pi, n // 2 + 1)[1:-1] for a in np.linspace(0, 2 * math.pi, n, False)]
    v += [(0, 0, -1.0)]
    at = lambda ring, j: 1 + ring * n + j % n
    f = [(0, at(0, j), at(0, j + 1)) for j in range(n)]
    for r in range(n // 2 - 2):
        for j in range(n):
            f += [(at(r, j), at(r + 1, j), at(r + 1, j + 1)), (at(r, j), at(r + 1, j + 1), at(r, j + 1))]
    f += [(len(v) - 1, at(n // 2 - 2, j + 1), at(n // 2 - 2, j)) for j in range(n)]
    return np.array(v), np.array(f)


def refused(**kw) -> str:
    with pytest.raises(DiagnosticError) as e:
        Surface(**{"positions": TRIANGLE, "indices": [(0, 1, 2)], **kw})
    assert e.value.code == "SURFACE_MESH_INVALID" and e.value.file == __file__
    return str(e.value)


def mesh_data(surface) -> fb.MeshData:
    scene = Scene()
    scene.add(surface, Camera())
    return fb.MeshData.GetRootAs(container.read(scene.to_wire()).resources[0][1])


def test_a_few_normals_of_no_length_are_the_triangles_own():
    at = np.linspace(0, 1, 21)
    x, y = np.meshgrid(at, at)
    points = np.column_stack([x.ravel(), y.ravel(), np.zeros(441)])
    i = np.arange(441).reshape(21, 21)
    a, b, c, d = i[:-1, :-1].ravel(), i[:-1, 1:].ravel(), i[1:, 1:].ravel(), i[1:, :-1].ravel()
    faces = np.concatenate([np.column_stack([a, b, c]), np.column_stack([a, c, d])])
    normals = np.tile((0.0, 0.6, 0.8), (441, 1))
    normals[[30, 200]] = 0
    got = meshes.author_normals(normals, points, faces.astype(np.uint32))
    assert np.allclose(got[[30, 200]], (0, 0, 1)) and np.allclose(got[31], (0, 0.6, 0.8))


def test_what_does_not_describe_a_mesh_is_refused_at_the_line_that_wrote_it():
    assert "names vertex -1" in refused(indices=[(0, 1, -1)])
    assert "names vertex 3" in refused(indices=[(0, 1, 3)])
    assert "cut a face of more corners" in refused(indices=[(0, 1, 2, 0)])
    assert "no triangle" in refused(indices=[])
    assert "[1]" in refused(positions=[(0, 0, 0), (1, math.nan, 0), (0, 1, 0)])
    assert "2 normals for 3 positions" in refused(normals=[(0, 0, 1)] * 2)
    assert "is zero" in refused(normals=[(0, 0, 1), (0, 0, 0), (0, 0, 1)])
    assert "[:, ::-1]" in refused(normals=[(0, 0, -1)] * 3)
    assert "no triangle of the mesh has an area" in refused(indices=[(0, 1, 1)], normals="smooth")
    for angle in (-1, 4, math.nan):
        assert "in radians" in refused(normals="smooth", crease=angle)


def test_how_a_mesh_is_shaded_is_one_keyword():
    mesh = {"positions": CUBE, "indices": CUBE_FACES}
    whole = mesh_data(Surface(**mesh, normals="smooth", crease=math.pi))
    assert (whole.PositionsLength(), whole.NormalsLength()) == (24, 24)
    assert mesh_data(Surface(**mesh, normals="smooth")).PositionsLength() == 72  # 30 degrees: a cube keeps its edges
    assert mesh_data(Surface(**mesh, normals="flat")).NormalsIsNone()
    for given in ({}, {"normals": "flat"}, {"normals": CUBE - 0.5}):
        with pytest.raises(TypeError, match="write both"):
            Surface(**mesh, **given, crease=1.0)
    with pytest.raises(ValueError, match="one normal for each position"):
        Surface(**mesh, normals="round")
    for given in ({"normals": "smooth"}, {"crease": 1.0}):
        with pytest.raises(TypeError, match="belong to a mesh"):
            Surface(lambda u, v: (u, v, 0.0), **given)


def test_the_package_holds_the_normals_at_length_one_and_a_flat_mesh_holds_none():
    m = mesh_data(Surface(positions=TRIANGLE, indices=[(0, 1, 2)], normals=[(0, 0, 5), (0, 1e-200, 0), (3, 0, 4)]))
    assert m.NormalsAsNumpy().reshape(-1, 3).tolist() == [[0, 0, 1], [0, 1, 0], [0.6, 0, 0.8]]
    assert mesh_data(Surface(positions=TRIANGLE, indices=[(0, 1, 2)])).NormalsIsNone()


def test_the_compiled_normals_are_the_sdks_own_bits():
    """`_against` in the module the build made and in NumPy: the same normals bit for bit, the same first vertex without
    one, and sums that decide alike."""
    unit_normals = builder.compiled("unit_normals")
    if unit_normals is None:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail(str(builder.report()))
        pytest.skip("no compiled writer, or one built before unit_normals")
    rng, wrong = np.random.default_rng(7), 0
    for case in range(60):
        n = int(rng.integers(3, 200))
        positions = rng.normal(size=(n, 3)) * 10.0 ** rng.integers(-3, 4)
        tri = rng.integers(0, n, (int(rng.integers(1, 300)), 3)).astype(np.uint32)
        normals = rng.normal(size=(n, 3)) * 10.0 ** rng.integers(-320, 300, (n, 1)).astype(float)
        if case % 2:
            normals[rng.integers(0, n, 1 + case % 5)] = rng.choice([0.0, -0.0], 3)
        if case % 3 == 0:  # none at a vertex of triangles without area alone
            positions, tri = np.vstack([positions, positions[:1]]), np.vstack([tri, [(n, n, 0)]]).astype(np.uint32)
            normals = np.vstack([normals, [(0.0, 0.0, 0.0)]])
        given = normals.copy()
        zero, agree, whole = unit_normals(given, positions, tri)
        with pytest.MonkeyPatch.context() as m:
            m.setattr(builder, "compiled", lambda name: None)
            unit, first, its, most = meshes._against(normals.copy(), positions, tri)
        assert given.tobytes() == unit.tobytes()
        assert zero == first and (agree, whole) == pytest.approx((its, most), rel=1e-12, abs=1e-12 * most)
        wrong += zero >= 0
    assert 10 < wrong < 50
    with np.errstate(over="ignore"):
        short = normals.astype(np.float32)
    for bad in ((short, positions, tri), (normals, positions, tri.astype(np.int64)), (normals[::2], positions, tri),
                (normals, positions[1:], tri), (normals, positions, tri + np.uint32(len(positions)))):
        with pytest.raises((TypeError, BufferError, ValueError, RuntimeError)):
            unit_normals(*bad)


def test_the_compiled_smooth_normals_are_the_sdks_own():
    """`smoothed` in the module the build made and in NumPy: the same vertices and triangles, and the same normals but for
    their last bits, on soups, seams, slivers, folds and shells with both their sides."""
    if builder.compiled("smooth_normals") is None:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail(str(builder.report()))
        pytest.skip("no compiled writer, or one built before smooth_normals")
    rng, meshes_ = np.random.default_rng(11), []
    v, f = ball(12)
    for case in range(60):
        p, t = [(v, f), (CUBE, CUBE_FACES), (rng.integers(0, 4, (30, 3)).astype(float), rng.integers(0, 30, (80, 3))),
                (rng.normal(size=(40, 3)), rng.integers(0, 40, (60, 3)))][case % 4]
        p, t = p * rng.uniform(0.01, 100, 3), t[rng.permutation(len(t))[: len(t) - case % 7]]
        if case % 3 == 0:  # a seam: each corner its own vertex, moved by less than 32 bits tell apart
            p, t = p[t.reshape(-1)], np.arange(t.size).reshape(-1, 3)
            p = p + rng.uniform(-1, 1, p.shape) * (2.0**-26 * np.abs(p).max())
        if case % 5 == 0:
            t = np.vstack([t, t[:, ::-1]])
        if case % 4 < 2:  # a corner on the middle of an edge: a sliver, and what lies beside it
            a, b, c = t[0]
            p = np.vstack([p, [(p[a] + p[b]) / 2]])
            t = np.vstack([t[1:], [(a, len(p) - 1, c), (len(p) - 1, b, c), (a, b, len(p) - 1)]])
        meshes_.append((p, t.astype(np.uint32), rng.choice([0.2, 0.6, 1.5, math.pi])))
    for p, t, angle in meshes_:
        got = smoothed(p, t, angle)
        with pytest.MonkeyPatch.context() as m:
            m.setattr(builder, "compiled", lambda name: None)
            want = smoothed(p, t, angle)
        for k in (0, 1, 3):
            assert got[k].dtype == want[k].dtype and np.array_equal(got[k], want[k])
        assert np.abs(got[2] - want[2]).max() < 1e-9


def test_a_mesh_may_state_its_numbers_type_in_any_way():
    v, f = ball(8)
    want = [a.tobytes() for a in Surface(positions=v, indices=f, normals=v).mesh]
    types = [(np.dtype(np.float64).newbyteorder(o), np.dtype(np.uint32).newbyteorder(o)) for o in "<>="]
    for reals, whole in (*types, (np.longdouble, np.longlong)):  # "<": FlatBuffers' and many files'
        for shape in (lambda a: a, np.asfortranarray, lambda a: np.repeat(a, 2, 0)[::2]):
            mesh = Surface(positions=shape(v.astype(reals)), indices=shape(f.astype(whole)), normals=shape(v.astype(reals))).mesh
            assert [a.tobytes() for a in mesh] == want


def test_a_ball_is_round_and_a_cube_keeps_its_edges():
    v, f = ball()
    p, t, n, source = smoothed(v, f, math.radians(30))
    assert len(p) == len(v) and np.array_equal(p, v[source])
    assert (n * p).sum(1).min() > math.cos(math.radians(1.5))  # a ball's normal is its point
    p, t, n, _ = smoothed(CUBE, CUBE_FACES, math.radians(30))
    assert len(p) == 24 and np.array_equal(p[t], CUBE[CUBE_FACES])
    assert np.allclose(np.sort(np.abs(n), 1), [0, 0, 1], atol=1e-15)
    p, _, n, _ = smoothed(CUBE, CUBE_FACES, math.pi)  # everything smooth: the corner's diagonal, however a face was cut
    assert len(p) == 8 and np.allclose(n, (2 * p - 1) / math.sqrt(3), atol=1e-15)


def test_a_seam_of_doubled_vertices_stays_smooth():
    v, f = ball()
    p, t, n, source = smoothed(v[f.reshape(-1)], np.arange(f.size).reshape(-1, 3), math.radians(30))
    _, _, whole, at = smoothed(v, f, math.radians(30))
    assert np.allclose(n[t].reshape(-1, 3), whole[np.argsort(at)][f.reshape(-1)], atol=1e-12)


def test_folds_and_faces_shared_by_more_than_two_stay_sharp_and_have_a_normal():
    fin = np.array([(0, 0, 0), (1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1)], float)
    _, _, n, _ = smoothed(fin, np.array([(0, 1, 2), (1, 0, 3), (0, 1, 4)]), math.pi)
    assert np.allclose((n * n).sum(1), 1)
    _, _, n, _ = smoothed(fin, np.array([(0, 1, 2), (2, 1, 0)]), math.pi)  # both sides of one triangle
    assert np.allclose((n * n).sum(1), 1)


def test_a_ball_given_with_both_its_sides_is_round_on_each():
    v, f = ball()
    n = len(v)
    either = np.r_[np.full(len(f), 1.0), np.full(len(f), -1.0)]
    for positions, faces in ((v, np.r_[f, f[:, ::-1]]), (np.r_[v, v], np.r_[f, f[:, ::-1] + n])):
        p, t, normals, _ = smoothed(positions, faces, math.radians(30))
        assert len(p) == 2 * n
        assert (np.einsum("ijk,ijk->ij", normals[t], p[t]) * either[:, None]).min() > math.cos(math.radians(1.5))
    Surface(positions=np.r_[v, v], indices=np.r_[f, f[:, ::-1] + n], normals=np.r_[v, v])  # neither side is most


def test_a_triangle_that_shows_nothing_neither_refuses_nor_bends_the_mesh():
    # a line of vertices along one edge of a square, whose fourth is off it by what 32 bits round
    v = np.array([(0, 0, 100), (1, 0, 100), (1, 1, 100), (0, 1, 100), (0.5, 1e-9, 100 + 1e-6)])
    f = np.array([(0, 4, 1), (0, 1, 2), (0, 2, 3), (2, 2, 3)])
    p, t, n, _ = smoothed(v, f, math.radians(30))
    assert len(t) == 3 and np.allclose(n, (0, 0, 1), atol=1e-12) and len(p) == 5
    normals = [(0, 0, 1)] * 4 + [(0, 0, 0)]
    Surface(positions=np.where(v == 100, 0, v), indices=[(0, 1, 2), (0, 2, 3), (4, 4, 0)], normals=normals)


def test_a_seam_of_nearly_equal_places_stays_smooth():
    # np.linspace with its end: the last column is the first, but for the rounding of sin(2 pi)
    n, m = 48, 25
    a, h = np.meshgrid(np.linspace(0, 2 * np.pi, n), np.linspace(0, np.pi, m))
    at = np.arange(n * m).reshape(m, n)
    a0, b0, c0, d0 = at[:-1, :-1].ravel(), at[1:, :-1].ravel(), at[1:, 1:].ravel(), at[:-1, 1:].ravel()
    faces = np.r_[np.c_[a0, b0, c0], np.c_[a0, c0, d0]]
    for move in (0.0, 1000.0):  # and far from the origin, where less is told apart
        cylinder = np.stack([np.cos(a), np.sin(a), -h], -1).reshape(-1, 3) + move
        p, _, normal, _ = smoothed(cylinder.astype(np.float32) if move else cylinder, faces, math.radians(30))
        out = p - move
        out[:, 2] = 0
        assert (normal * out).sum(1).min() > math.cos(math.radians(0.5 if not move else 1.5))
    ball = np.stack([np.sin(h) * np.cos(a), np.sin(h) * np.sin(a), np.cos(h)], -1).reshape(-1, 3)
    p, t, normal, _ = smoothed(ball, faces, math.radians(30))
    assert (normal * p).sum(1).min() > math.cos(math.radians(0.5))
    assert len(t) == len(faces) - 2 * (n - 1)  # the triangles that the poles leave without a side


def test_the_back_of_a_shell_may_be_cut_the_other_way():
    x, y = np.meshgrid(np.linspace(-1, 1, 13), np.linspace(-1, 1, 13))
    v = np.stack([x, y, 0.3 * (x * x + y * y)], -1).reshape(-1, 3)
    at = np.arange(169).reshape(13, 13)
    a, b, c, d = at[:-1, :-1].ravel(), at[:-1, 1:].ravel(), at[1:, 1:].ravel(), at[1:, :-1].ravel()
    front, back = np.r_[np.c_[a, b, c], np.c_[a, c, d]], np.r_[np.c_[b, a, d], np.c_[b, d, c]]
    p, t, n, _ = smoothed(v, np.r_[front, back], math.radians(40))
    assert len(p) == 2 * len(v)  # each side whole
    up = n[t][:, :, 2]
    assert up[: len(front)].min() > 0.5 and up[len(front) :].max() < -0.5
