"""The solids' meshes against closed forms: closed, outside out, volumes, areas, normals, and round enough at 4K."""

import math

import numpy as np
import pytest

from palladion.three_d import shapes as S

TAU, N = 2 * math.pi, 256
X, Y, Z, R = 2.0, 1.5, 1.0, 0.2
A, B, C = X - 2 * R, Y - 2 * R, Z - 2 * R

SOLIDS = {
    "sphere": (lambda: S.sphere(N), 2 / 3 * TAU, 2 * TAU),
    "cylinder": (lambda: S.cylinder(N), TAU / 2, 2 * TAU),
    "cone": (lambda: S.cone(N), TAU / 6, TAU / 2 * (1 + math.sqrt(2))),
    "torus": (lambda: S.torus(N, N, 0.3), TAU**2 / 2 * 0.09, TAU**2 * 0.3),
    "box": (S.box, 1.0, 6.0),
    "rounded box": (lambda: S.rounded_box(X, Y, Z, R, 32),
                    A * B * C + 2 * R * (A * B + B * C + C * A) + TAU / 2 * R * R * (A + B + C) + 2 / 3 * TAU * R**3,
                    2 * (A * B + B * C + C * A) + TAU * R * (A + B + C) + 2 * TAU * R * R),
}


@pytest.mark.parametrize("name", SOLIDS)
def test_a_solid_is_closed_and_of_its_size(name):
    make, volume, area = SOLIDS[name]
    points, triangles, normals = make()
    a, b, c = (points[triangles[:, k]] for k in range(3))
    face = np.cross(b - a, c - a)
    size = np.linalg.norm(face, axis=1)
    assert np.einsum("ij,ij->i", a, face).sum() / 6 == pytest.approx(volume, rel=1e-3)
    assert size.sum() / 2 == pytest.approx(area, rel=1e-3)
    place = np.unique(np.round(points, 9), axis=0, return_inverse=True)[1].reshape(-1)[triangles]
    edges = np.vstack([place[:, [0, 1]], place[:, [1, 2]], place[:, [2, 0]]])
    each = {tuple(e) for e in edges.tolist()}
    assert len(each) == len(edges) and all((j, i) in each for i, j in each)  # every edge once each way: no hole, no fold
    assert np.abs(np.linalg.norm(normals, axis=1) - 1).max() < 1e-12
    turn = 1.01 * (TAU / 32 / 4 if name == "rounded box" else TAU / N) * math.sqrt(2)  # a face and its corners
    assert (np.einsum("ij,ikj->ik", face, normals[triangles]) / size[:, None]).min() > math.cos(turn)


def test_normals_are_the_formulas():
    p, _, n = S.sphere(64)
    assert np.abs(p - n).max() < 1e-15
    p, _, n = S.torus(64, 48, 0.25)
    ring = p * (1, 1, 0)
    assert np.abs((p - ring / np.linalg.norm(ring, axis=1)[:, None]) / 0.25 - n).max() < 1e-12
    p, _, n = S.cone(48, base=False)
    assert np.abs(n[:, 2] - math.sqrt(0.5)).max() < 1e-15  # one slope everywhere, at the tip too


def test_an_outline_is_within_a_tenth_of_a_pixel_at_4k():
    for radius in (0.02, 0.08, 0.3, 1.0, 2.0, 4.0):
        n = S.sides_for(radius)
        assert radius * 270 * (1 - math.cos(math.pi / n)) <= 0.1
        assert n in S.SIDES
