"""A mesh surface: what it refuses where it is written, the normals it carries, and the ones it computes."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion.core import Camera, Scene, Surface
from palladion.core.meshes import smoothed
from palladion.ir import container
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


def test_what_does_not_describe_a_mesh_is_refused_at_the_line_that_wrote_it():
    assert "names vertex -1" in refused(indices=[(0, 1, -1)])
    assert "names vertex 3" in refused(indices=[(0, 1, 3)])
    assert "cut a face of more corners" in refused(indices=[(0, 1, 2, 0)])
    assert "no triangle" in refused(indices=[])
    assert "[1]" in refused(positions=[(0, 0, 0), (1, math.nan, 0), (0, 1, 0)])
    assert "2 normals for 3 positions" in refused(normals=[(0, 0, 1)] * 2)
    assert "is zero" in refused(normals=[(0, 0, 1), (0, 0, 0), (0, 0, 1)])
    assert "[:, ::-1]" in refused(normals=[(0, 0, -1)] * 3)
    assert "no triangle of the mesh has an area" in refused(indices=[(0, 1, 1)], smooth=True)
    for angle in (-1, 4, math.nan):
        assert "in radians" in refused(smooth=angle)


def test_normals_and_smooth_belong_to_a_mesh_and_exclude_each_other():
    with pytest.raises(TypeError, match="give one"):
        Surface(positions=TRIANGLE, indices=[(0, 1, 2)], normals=[(0, 0, 1)] * 3, smooth=True)
    with pytest.raises(TypeError, match="belong to a mesh"):
        Surface(lambda u, v: (u, v, 0.0), smooth=True)


def test_the_package_holds_the_normals_at_length_one_and_a_flat_mesh_holds_none():
    m = mesh_data(Surface(positions=TRIANGLE, indices=[(0, 1, 2)], normals=[(0, 0, 5), (0, 1e-200, 0), (3, 0, 4)]))
    assert m.NormalsAsNumpy().reshape(-1, 3).tolist() == [[0, 0, 1], [0, 1, 0], [0.6, 0, 0.8]]
    assert mesh_data(Surface(positions=TRIANGLE, indices=[(0, 1, 2)])).NormalsIsNone()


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
