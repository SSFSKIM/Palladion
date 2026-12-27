"""A mesh as a closed body: welded, its small holes filled, wound one way, its outside out."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.three_d import shapes
from palladion.three_d.closing import closed, thickness

SPHERE = shapes.sphere(64)
USED = np.unique(SPHERE[1])  # a pole stands there for each side, and some of those for no face


def mesh(points, faces, normals=None) -> tuple:
    return (np.ascontiguousarray(points, float).reshape(-1), np.asarray(faces, np.uint32).reshape(-1),
            np.zeros(0) if normals is None else np.ascontiguousarray(normals, float).reshape(-1))


def ball(change=lambda points, faces: (points, faces), smooth=True):
    points, faces = change(SPHERE[0].copy(), SPHERE[1].copy())
    return closed(mesh(points, faces, SPHERE[2] if smooth and len(points) == len(SPHERE[0]) else None))


def is_a_body(found) -> bool:
    """Wound one way with its outside out, by an independent count of its edges at rounded places."""
    points, faces = found.mesh[0].reshape(-1, 3), found.mesh[1].reshape(-1, 3)
    at = np.unique(np.round(points, 6) + 0.0, axis=0, return_inverse=True)[1].reshape(-1)[faces]
    there = {}
    for a, b in np.concatenate([at[:, [0, 1]], at[:, [1, 2]], at[:, [2, 0]]]).tolist():
        if a != b:
            there[a, b] = there.get((a, b), 0) + 1
    a, b, c = (points[faces[:, k]] for k in range(3))
    return all(there.get((q, p), 0) == n for (p, q), n in there.items()) and np.einsum("ij,ij->", a, np.cross(b, c)) > 0


@pytest.mark.parametrize("shape", [SPHERE, shapes.box(), shapes.cylinder(48), shapes.cone(48), shapes.torus(48, 24, .3), shapes.rounded_box(1, 2, 3, .2, 4)])
def test_a_ready_made_solid_is_closed_and_stays_as_it_is(shape):
    found = closed(shape.mesh)
    assert found.mesh is shape.mesh and found.source is None and not found.open and is_a_body(found)
    assert closed(shape.mesh).mesh is shape.mesh  # and is looked at once


def test_the_mean_thickness_is_four_volumes_over_the_area():
    assert closed(SPHERE.mesh).thickness == pytest.approx(4 / 3, rel=.01)  # of a ball, 4/3 of its radius
    assert closed(shapes.box().mesh).thickness == pytest.approx(4 / 6)
    turn = np.linalg.qr(np.random.default_rng(2).normal(size=(3, 3)))[0]
    assert thickness(SPHERE.mesh, 2 * turn) == pytest.approx(8 / 3, rel=.01)
    assert thickness(shapes.box().mesh, np.diag((1, 2, 3))) == pytest.approx(4 * 6 / 22)


def test_what_is_inside_out_is_turned_and_its_normals_look_out():
    for normals in (SPHERE[2], -SPHERE[2]):  # an author's may look either way there
        found = closed(mesh(SPHERE[0], SPHERE[1][:, ::-1], normals))
        assert found.turned and is_a_body(found)
        np.testing.assert_allclose(found.mesh[2].reshape(-1, 3)[USED], SPHERE[2][USED])


def test_faces_wound_either_way_are_wound_one_way():
    turned = np.random.default_rng(1).random(len(SPHERE[1])) < .4
    found = ball(lambda p, f: (p, np.where(turned[:, None], f[:, ::-1], f)))
    assert not found.open and is_a_body(found)
    np.testing.assert_allclose(found.mesh[2].reshape(-1, 3)[USED], SPHERE[2][USED])


def test_places_are_welded_a_seam_and_a_soup_of_triangles():
    soup = lambda p, f: (p[f].reshape(-1, 3), np.arange(f.size).reshape(-1, 3))  # noqa: E731
    assert not ball(soup).open
    noise = 3e-7 * np.random.default_rng(0).random((SPHERE[1].size, 3))
    found = ball(lambda p, f: (soup(p, f)[0] + noise, soup(p, f)[1]))
    assert not found.open and found.source is None and is_a_body(found)


@pytest.mark.parametrize("smooth", [True, False])
def test_small_holes_are_filled_and_the_skin_goes_on_smoothly(smooth):
    middle = SPHERE[0][SPHERE[1]].mean(1)
    holes = np.array([(1, 0, 0), (0, -1, 0), (0, .6, .8)])
    gone = (np.linalg.norm(middle[:, None] - holes, axis=2) < .07).any(1)
    assert gone.sum() > 6
    found = ball(lambda p, f: (p, f[~gone]), smooth)
    assert not found.open and is_a_body(found)
    points = found.mesh[0].reshape(-1, 3)
    np.testing.assert_allclose(points[:len(SPHERE[0])], SPHERE[0])
    if smooth:
        normals = found.mesh[2].reshape(-1, 3)
        np.testing.assert_allclose(normals[:len(SPHERE[0])], SPHERE[2])
        assert (np.einsum("ij,ij->i", normals, points) > .99).all() and len(normals) == len(points)
    else:
        assert not len(found.mesh[2])


def test_a_hole_in_a_flat_side_keeps_its_hard_edges():
    n = 41  # a box with a fine grid on top, out of which a few cells are missing
    x, y = np.meshgrid(np.linspace(-.5, .5, n), np.linspace(-.5, .5, n), indexing="ij")
    top = np.stack([x, y, np.full_like(x, .5)], -1).reshape(-1, 3)
    grid = shapes.lattice(n, n)[:, ::-1]
    grid = np.delete(grid, [2 * (20 * (n - 1) + 20) + k for k in range(2)], 0)
    points, faces, normals = shapes.box()
    side = ~(points[faces][..., 2] == .5).all(1)
    # Its rim is finer than the sides, which end in the same line.
    rim = np.concatenate([np.stack([x, y, x * 0 + .5], -1)[k] for k in (0, -1)])
    assert len(rim)
    found = closed(mesh(np.vstack([points, top]), np.vstack([faces[side], grid + len(points)]), np.vstack([normals, np.tile((0, 0, 1.), (len(top), 1))])))
    assert not found.open and found.thickness == pytest.approx(4 / 6, rel=1e-3)
    new = found.mesh[1].reshape(-1, 3)[side.sum() + len(grid):]
    looks = found.mesh[2].reshape(-1, 3)[new]
    p = found.mesh[0].reshape(-1, 3)[new]
    inner = (np.abs(p[..., :2]) < .4).all((1, 2))
    np.testing.assert_allclose(looks[inner], np.broadcast_to((0, 0, 1.), looks[inner].shape))


def test_an_end_that_is_closed_has_a_face_of_its_own():
    n, r = 24, .015  # a thin tube without ends: its rims are small, and its normals look aside
    c, s = shapes._ring(n)
    points = np.concatenate([np.stack([r * c, r * s, np.full(n + 1, z)], 1) for z in (0., 1.)])
    normals = np.tile(np.stack([c, s, 0 * c], 1), (2, 1))
    found = closed(mesh(points, shapes.lattice(2, n + 1), normals))
    assert not found.open and is_a_body(found) and found.thickness == pytest.approx(2 * r, rel=.05)
    new = found.mesh[1].reshape(-1, 3)[2 * n:]
    up = found.mesh[2].reshape(-1, 3)[new][..., 2]
    assert len(new) == 2 * n and set(np.round(up, 6).ravel()) == {-1, 1}
    np.testing.assert_allclose(found.mesh[2].reshape(-1, 3)[:len(points)], normals)


def test_a_large_hole_stays_open_and_is_counted():
    found = ball(lambda p, f: (p, f[(np.abs(p[f][..., 2]) < .8).all(1)]))
    assert found.open == 128 and found.holes == 2
    alone = closed(mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]))
    assert (alone.open, alone.holes) == (3, 1)
    both = closed(mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2), (0, 2, 1)]))
    assert not both.open and both.thickness == 0


def test_a_hollow_stays_and_a_piece_that_is_inside_out_beside_is_turned():
    def two(second, faces):
        n = len(SPHERE[0])
        return closed(mesh(np.vstack([SPHERE[0], second]), np.vstack([SPHERE[1], faces + n])))

    hollow = two(.5 * SPHERE[0], SPHERE[1][:, ::-1])
    assert hollow.mesh[1].reshape(-1, 3)[len(SPHERE[1])].tolist() == (SPHERE[1][0, ::-1] + len(SPHERE[0])).tolist()
    assert hollow.thickness == pytest.approx(4 / 3 * (1 - .125) / (1 + .25), rel=.01)
    beside = two(.5 * SPHERE[0] + (3, 0, 0), SPHERE[1][:, ::-1])
    assert beside.thickness == pytest.approx(4 / 3 * (1 + .125) / (1 + .25), rel=.01)


def test_two_holes_that_touch_in_a_point_are_two():
    faces = SPHERE[1]
    at = 20 * 65 + 10  # a vertex with six faces about it: the first and the fourth are gone
    about = np.flatnonzero((faces == at).any(1))
    around = about[np.argsort(np.arctan2(*(SPHERE[0][faces[about]].mean(1) - SPHERE[0][at])[:, [2, 1]].T))]
    found = ball(lambda p, f: (p, np.delete(f, around[[0, 3]], 0)))
    assert not found.open and is_a_body(found) and len(found.mesh[1]) == faces.size and found.source is None or len(found.source) >= len(SPHERE[0])
