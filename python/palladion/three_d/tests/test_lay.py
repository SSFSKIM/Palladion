"""A copy laid along a surface: where the points of the bend actually go after the copy's matrix."""

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.flow.start import starts
from palladion.ir.diagnostics import DiagnosticError
from palladion.rows import Row
from palladion.three_d.copies import _linear
from palladion.three_d.tests.test_bending import At, written
from palladion.three_d.tests.test_strewn import _Now, turn


def points(rows, xyz):
    row = Row(rows)
    local = row.on(*xyz)
    size = row.size
    values = [*row.place, *row.turn, *(size if isinstance(size, np.ndarray) else (size,)), *local]
    got = starts(values, (np.arange(len(rows)),))
    p = np.stack([np.broadcast_to(v, len(rows)) for v in got], 1)
    return p[:, :3] + np.einsum("nij,nj->ni", _linear(p[:, 3:7], p[:, 7:-3]), p[:, -3:])


def test_on_a_formula_through_a_turn_and_a_size():
    # The two directions in which u,v grow aren't even square to one another.
    hill = P.ParametricSurface(lambda u, v: (u + v, v, (u + v)**2), u_range=(-2, 2), v_range=(-1, 1))
    rows = P.Rows.on(hill, uv=[(0, 0)], along=P.UP, size=(2, 3, .5))
    hill.scale(2, about_point=P.ORIGIN).rotate(np.pi/2, P.OUT, about_point=P.ORIGIN).shift(P.OUT)
    np.testing.assert_allclose(points(rows, (0, 0, 0)), [[0, 0, 1]], atol=1e-8)
    # .2 along local y goes -.6 along the original X. The normal there is (1.2, 0, 1) before the turn.
    normal = np.array([0, 1.2, 1]) / np.hypot(1, 1.2)
    np.testing.assert_allclose(points(rows, (.25, .2, .1)), [[-1, -1.2, 1.72] + .1 * normal], atol=1e-7)


def test_formula_at_the_steps_not_the_tangent_plane():
    torus = P.ParametricSurface(lambda u, v: ((3 + X.cos(v))*X.cos(u), (3 + X.cos(v))*X.sin(u), X.sin(v)),
                                u_range=(0, P.TAU), v_range=(0, P.TAU))
    rows = P.Rows.on(torus, 50, size=lambda r: .65 + r.chance, offset=.03)
    for step in ((0, 0, 0), (.35, -.2, .05), (-.8, .45, 0)):
        x, y, z = points(rows, step).T
        size = starts([Row(rows).size], (np.arange(len(rows)),))[0]
        np.testing.assert_allclose(np.hypot(np.hypot(x, y) - 3, z), 1.03 + step[2] * size, atol=1e-7)


def test_ball_and_cylinder_even_a_radius_away():
    for host, dims in [(P.Sphere(radius=2), 3), (P.Cylinder(2, 10), 2)]:
        rows = P.Rows.on(host, 80, where=lambda r: abs(r.normal[2]) < .99, size=(2, .5, .75))
        host.scale(1.5).shift(P.RIGHT)
        for step in ((.9, .6, .1), (.2, -.3, 0), (0, 0, 0)):
            p = points(rows, step) - P.RIGHT
            np.testing.assert_allclose(np.linalg.norm(p[:, :dims], axis=1), 3 + 1.5 * .75 * step[2], atol=.002)


def test_a_sharp_edge_does_not_round_a_face():
    rows = P.Rows.on(P.Cube(), 20)
    xyz = (.4, -.3, .02)
    for i in (0, 3, 8):
        np.testing.assert_allclose(starts(rows[i].on(*xyz)), xyz, atol=1e-7)


def test_a_faceted_mesh_follows_the_sheet_it_was_cut_from():
    u, v = np.meshgrid(np.linspace(-2, 2, 91), np.linspace(-1, 1, 9))
    p = np.stack([np.cos(u), np.sin(u), v], -1).reshape(-1, 3)
    i = np.arange(u.size).reshape(u.shape)[:-1, :-1].ravel()
    faces = np.concatenate([np.c_[i, i+1, i+92], np.c_[i, i+92, i+91]])
    rows = P.Rows.on(P.Mesh(p, faces), 100, where=lambda r: r.place[0] > 0)
    x, y, _ = points(rows, (.5, .25, 0)).T
    np.testing.assert_allclose(np.hypot(x, y), 1, atol=.001)


def test_curvature_follows_a_sampled_sheet(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    u, v = np.meshgrid(np.linspace(-1, 1, 65), np.linspace(-1, 1, 9))
    normal = np.stack([np.cos(u), np.sin(u), 0*u], -1).reshape(-1, 3)
    i = np.arange(u.size).reshape(u.shape)[:-1, :-1].ravel()
    faces = np.concatenate([np.c_[i, i+1, i+66], np.c_[i, i+66, i+65]])
    places = np.stack([r*normal + np.c_[0*v.ravel(), 0*v.ravel(), v.ravel()] for r in (1, 1.5)])
    host = P.Mesh.from_samples(1, dict(place=places, normal=np.stack([normal]*2)), faces, exact=True, time=0.)
    rows = P.Rows.on(host, 15)
    for radius in (1., 1.25, 1.5):
        host.node.sample_time = (radius - 1)*2
        x, y, _ = points(rows, (.8, .25, .03)).T
        # The centres lie on the triangles, and even an exact sample packs normals into two 16-bit numbers.
        np.testing.assert_allclose(np.hypot(x, y), radius + .03, atol=.0007)


def test_host_bends_each_point_not_just_the_origin(monkeypatch):
    host = P.ParametricSurface(lambda u, v: (u, v, u*v), u_range=(-1, 1), v_range=(-1, 1))
    rows = P.Rows.on(host, uv=[(0, 0)], size=(.6, .75, .5), along="u")
    plate = P.Mesh([(0, 0, 0), (.5, 0, 0), (0, .5, 0)], [(0, 1, 2)]).shift(.1*P.RIGHT)
    copies = P.Copies(lambda r: plate.bent_by(r.on), rows)
    host.bent_by(lambda x, y, z: (x, y + .3*x, z + X.time()*X.cos(4*x)))
    scene = P.Scene()
    scene.add(host, copies)
    written(scene, monkeypatch)
    node = copies.node
    for t in (0., .75):
        for p in ((-.1, 0, 0), (.35, .15, 0)):
            now = _Now(node.table, 0, t)

            def value(name, width):
                read = [node.table.cell(node.by[name], k) for k in range(width)]
                return np.array([now.at_start(e) for e in read])

            at = [now.at_start(e) for e in X.substitute(plate.node.bend, dict(enumerate(p)))]
            local = (At(t).world(plate.node, node) @ [*at, 1])[:3]
            drawn = value("place", 3) + turn(value("turn", 4)) @ (local * value("size", 3))
            x, y = (p[0] + .1)*.6, p[1]*.75
            np.testing.assert_allclose(drawn, [x, y + .3*x, x*y + t*np.cos(4*x)], atol=1e-7)


def test_a_changed_place_no_longer_names_a_point_on_the_surface():
    hill = P.ParametricSurface(lambda u, v: (u, v, u*u), u_range=(-2, 2), v_range=(-1, 1))
    rows = P.Rows.on(hill, uv=[(0, 0)], place=lambda r: r.place + P.RIGHT)
    with pytest.raises(DiagnosticError, match="r.on.*place=.*uv=.*at=.*offset="):
        P.Copies(lambda r: P.Box(.2, .2, .01).bent_by(r.on), rows)


@pytest.mark.parametrize("lay", [True, False])
def test_an_inner_set_on_its_own_host_cannot_silently_drop_the_outer_bend(lay):
    scene = P.Scene()
    host, other = P.Sphere(), P.Cube()
    inner = P.Copies(P.Box(.1, .1, .01), P.Rows.on(other, 3))
    outer = P.Copies(lambda r: inner.bent_by(r.on if lay else lambda x, y, z: (x, y, z + r.chance*x*x)), P.Rows.on(host, 2))
    scene.add(host, other, outer)
    with pytest.raises(DiagnosticError, match=r"Copies inside Copies.*" + ("r.on" if lay else "bent_by")):
        scene.to_wire()


def test_one_warning_if_the_pieces_still_cut_across_the_curve():
    host = P.Sphere(radius=.025)
    blank = P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)])
    scene = P.Scene()
    scene.add(host, P.Copies(lambda r: P.Group(blank, blank.copy()).bent_by(r.on), P.Rows.on(host, 2)))
    with pytest.warns(UserWarning, match="r.on.*pieces") as said:
        scene.to_wire()
    assert len(said) == 1


def test_no_steps_at_a_pole_or_through_a_flattened_copy():
    disk = P.ParametricSurface(lambda u, v: (v*X.cos(u), v*X.sin(u), 0), u_range=(0, P.TAU), v_range=(0, 1))
    for rows, word in [(P.Rows.on(disk, uv=[(1, 0)]), "u and v"), (P.Rows.on(P.Sphere(), 1, size=(1, 1, 0)), "size")]:
        with pytest.raises(DiagnosticError, match="r.on.*" + word):
            P.Copies(lambda r: P.Box(1, .5, .01).bent_by(r.on), rows)


def test_cannot_lay_on_a_volume_or_a_line_or_a_plain_table():
    for rows, word in [(P.Rows.inside(P.Cube(), 3), "Rows.inside"), (P.Rows.along(P.Circle(), 3), "Rows.along"), (P.Rows(1, place=P.ORIGIN), "Rows")]:
        with pytest.raises(DiagnosticError, match=r"r.on.*" + word):
            P.Copies(lambda r: P.Cube().bent_by(r.on), rows)
    assert float(P.Rows(on=[2., 3.])[1].on) == 3.  # an existing column keeps its name
