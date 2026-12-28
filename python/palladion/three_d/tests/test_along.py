"""Where evenly spaced copies lie and which of their axes go with the line."""

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d.tests.test_strewn import drawn, numbers, of, samples, turn


def test_even_by_length_not_parameter_then_each_keeps_its_place_and_direction():
    cable = P.Curve3D(lambda t: (4 * t**3, 0, X.time() * t**2), thickness=.01)
    rows = P.Rows.along(cable, 5, size=lambda r: .1 + .1 * r.along)
    np.testing.assert_allclose(rows.stood, np.c_[np.arange(5), np.zeros((5, 2))], atol=2e-6)
    cable.stretch(2, 0, about_point=P.ORIGIN).shift(P.UP)
    for i in (4, 1, 2, 0):
        t = (i / 4)**(1 / 3)
        np.testing.assert_allclose(of(rows, "place", i, .75), (2*i, 1, .75*t*t), atol=2e-6)
        assert of(rows, "length", i) == pytest.approx(4)
        assert of(rows, "along", i) == pytest.approx(i / 4)
        assert of(rows, "size", i) == pytest.approx((.1 + .025*i) * 2**(1/3))
        axes = turn(of(rows, "turn", i, .75))
        np.testing.assert_allclose(axes.T @ axes, np.eye(3), atol=1e-6)
        if i:
            np.testing.assert_allclose(axes[:, 0], np.array([16*t, 0, 1]) / np.hypot(16*t, 1), atol=1e-5)


def test_short_and_long_open_lines_and_a_gap():
    a = P.Line3D(P.ORIGIN, (3.1, 0, 0), stroke_width=3)
    b = P.Line3D((3, 0, 0), (3, 0, 4))
    np.testing.assert_allclose(P.Rows.along(a, gap=1).stood[:, 0], np.linspace(0, 3.1, 4))
    np.testing.assert_allclose(P.Rows.along(a, gap=4).stood, [[1.55, 0, 0]], atol=1e-7)
    rows = P.Rows.along(P.Group(a, b), 9)
    assert len(rows) == 9
    assert of(rows, "line", 3) == 0 and of(rows, "line", 4) == 1
    np.testing.assert_allclose(rows.stood[4:], np.c_[np.full(5, 3), np.zeros(5), np.arange(5)], atol=1e-7)
    a.rotate(P.PI/2, P.OUT, about_point=P.ORIGIN)
    np.testing.assert_allclose(of(rows, "place", 3), (0, 3.1, 0), atol=1e-6)
    np.testing.assert_allclose(turn(of(rows, "turn", 3))[:, 0], P.UP, atol=1e-6)
    np.testing.assert_allclose(turn(of(rows, "turn", 6))[:, 0], P.OUT, atol=1e-6)


def test_no_double_join_and_no_twist_even_where_the_tangent_points_up():
    ring = P.Curve3D(lambda t: (X.sin(t), 0, -X.cos(t)), (0, 2*np.pi), stroke_width=3)
    rows = P.Rows.along(ring, gap=.77)
    assert len(rows) == 8
    for k in range(8):
        a = k * np.pi / 4
        np.testing.assert_allclose(of(rows, "place", k), (np.sin(a), 0, -np.cos(a)), atol=1e-6)
        np.testing.assert_allclose(turn(of(rows, "turn", k))[:, 0], (np.cos(a), 0, np.sin(a)), atol=1e-3)
        np.testing.assert_allclose(of(rows, "normal", k), (-np.sin(a), 0, np.cos(a)), atol=1e-3)
    circle = P.Circle(radius=1).shift(P.OUT)
    places = P.Rows.along(circle, 12).stood
    np.testing.assert_allclose(np.linalg.norm(places - P.OUT, axis=1), 1, atol=3e-4)
    np.testing.assert_allclose(np.linalg.norm(places - np.roll(places, 1, 0), axis=1), 2*np.sin(np.pi/12), atol=3e-4)


def test_corners_pin_the_bends_and_a_filter_leaves_holes():
    cable = P.Curve3D([(0, 0, 0), (2, 0, 0), (2, 1, 0)], smooth=False)
    few, many = (P.Rows.along(cable, n, corners=True, seed=17) for n in (5, 13))
    assert np.allclose(few.stood[3], (2, 0, 0)) and np.allclose(few.stood[1], (2/3, 0, 0))
    kept = P.Rows.along(cable, 13, where=lambda r: r.along < .5, offset=lambda r: r.along, seed=17)
    assert len(kept) == 6
    for k in range(5):
        assert of(few, "chance", k) == of(many, "chance", k) == of(kept, "chance", k)
        np.testing.assert_allclose(of(kept, "place", k), (k/4, 0, k/12), atol=1e-6)


def sheet():
    return P.Mesh([(0, 0, 0), (3, 0, 0), (3, 2, 0), (0, 2, 0)], [(0, 1, 2), (0, 2, 3)], uvs=[(0, 0), (1, 0), (1, 1), (0, 1)])


def test_sheet_no_diagonal_inset_onto_the_face_including_at_corners():
    plate = sheet()
    rivets = P.Rows.along(plate, gap=.5, inset=.25, corners=True)
    assert len(rivets) == 16
    d = np.abs(rivets.stood - [1.5, 1, 0])
    assert np.allclose(np.max(d[:, :2] / (1.25, .75), 1), 1)
    assert (np.isclose(d[:, 0], 1.25) & np.isclose(d[:, 1], .75)).sum() == 4
    for i in range(16):
        np.testing.assert_allclose(of(rivets, "uv", i), rivets.stood[i, :2] / (3, 2), atol=1e-6)
        np.testing.assert_allclose(of(rivets, "normal", i), P.OUT)
    plate.rotate(P.PI/2, P.RIGHT, about_point=P.ORIGIN).scale(2, about_point=P.ORIGIN)
    x, y, _ = rivets.stood[3]
    np.testing.assert_allclose(of(rivets, "place", 3), (2*x, 0, 2*y), atol=1e-6)


def test_sharp_edges_are_chained_and_junctions_hold_one_bead():
    box = P.Box(2, 2, 2)
    all_edges = P.Rows.along(box, gap=.9, edges=45 * P.DEGREES)
    assert len(np.unique(all_edges.stood, axis=0)) == len(all_edges) == 8 + 12
    top = P.Rows.along(box, gap=.5, edges=lambda e: e.place[2] > .99 and abs(e.direction[2]) < .1 and e.angle > 1 and len(e.normals) == 2)
    assert len(top) == 16 and np.allclose(top.stood[:, 2], 1)
    for k in range(16):
        assert of(top, "line", k) == 0
        assert of(top, "normal", k)[2] == pytest.approx(np.sqrt(.5), abs=1e-6)
        assert abs(turn(of(top, "turn", k))[2, 0]) < 1e-6


def test_a_row_on_a_sampled_edge_holds_between_samples(tmp_path, monkeypatch):
    cloth = samples(tmp_path, monkeypatch, foam=[[t]*4 for t in range(4)])
    rows = P.Rows.along(cloth, 8, edges="rim")
    beads = P.Copies(P.Sphere(radius=.1), rows)
    for k in (0, 3, 5):
        np.testing.assert_allclose(numbers(rows[k].place, beads, 1.5), rows.stood[k] + (1.5, 0, 0), atol=1e-4)
        assert numbers([rows[k].foam], beads, 1.5) == pytest.approx([1.5], abs=1e-4)
    s = P.Scene()
    s.add(cloth, beads)
    s.wait(2)
    s.to_wire(at=1.5)


def test_a_row_of_a_curve_in_the_film_and_the_lone_frame():
    cable = P.Curve3D(lambda t: (4*t, 0, X.time()*t*t), thickness=.03)
    bulbs = P.Copies(P.Sphere(radius=.1), P.Rows.along(cable, 3))
    s = P.Scene()
    s.add(P.Group(cable, bulbs).shift(P.UP))
    s.wait(1)
    s.play(cable.animate.shift(P.LEFT))
    for f in (drawn(s, bulbs, time=.5), drawn(s, bulbs, at=.5, time=.5)):
        np.testing.assert_allclose([p for p, _ in f], [(0, 1, 0), (2, 1, .125), (4, 1, .5)], atol=1e-6)
    s.to_wire(at=1.5)


def test_an_edge_bends_with_the_sheet(monkeypatch):
    from palladion.three_d.tests.test_bending import At, Copies, written

    plate = sheet()
    beads = P.Copies(P.Sphere(radius=.01), P.Rows.along(plate, 10))
    s = P.Scene()
    s.add(P.Group(plate).bent_by(lambda x, y, z: (x, y, z + x*x)), beads)
    n = next(n for n in written(s, monkeypatch) if isinstance(n, Copies))
    c = next(c for c in n.table.columns if c.name == n.by["place"])
    for i, (x, y, _) in enumerate(beads.rows.stood):
        np.testing.assert_allclose([At(row=i).at_start(e) for e in c.formula], (x, y, x*x), atol=1e-6)


def test_a_rope_has_one_line_not_its_strands():
    rope = P.Rope((0, 0, 2), (2, 0, 2), length=2.5)
    rows = P.Rows.along(rope, 11)
    assert of(rows, "length", 0) == pytest.approx(2.5)
    assert rows.stood[5, 2] < 1.5
    rope.shift(P.UP)
    beads = P.Copies(P.Sphere(radius=.03), rows)
    np.testing.assert_allclose(numbers(rows[5].place, beads), rows.stood[5] + P.UP, atol=2e-5)


@pytest.mark.parametrize("thing,ask", [
    (lambda: P.Box(1, 1, 1), dict(gap=.2, edges="rim")), (sheet, dict(count=3, edges="alligator")),
    (sheet, dict(count=3, corners=True)), (sheet, dict(gap=.1, where=lambda r: False)),
    (lambda: P.Line3D(), dict(gap=.2, inset=.1)), (lambda: P.Line3D(), dict(count=5, gap=1)),
])
def test_what_has_no_line_or_will_not_fit_is_refused(thing, ask):
    with pytest.raises(DiagnosticError, match="Rows.along"):
        P.Rows.along(thing(), **ask)


def test_making_a_rope_loose_after_the_rows_takes_them_with_it(tmp_path, monkeypatch):
    from palladion.core import bakes
    from palladion.core.timing import FLICKS_PER_SECOND

    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    monkeypatch.setattr(bakes, "made", False)
    rope = P.Rope((0, 0, 0), (1, 0, 0), radius=.025, ties=(None, None))
    rows = P.Rows.along(rope, 5)
    beads = P.Copies(P.Sphere(radius=.03), rows)
    rope.scale(2, about_point=P.ORIGIN)
    P.Loose(rope)
    assert numbers([rows[3].grown], beads) == pytest.approx([2])
    # The two moments a solver gives the rods. Every point goes a metre down.
    rods = rope.rods.node
    at = rods.loose.copied.starts
    rods.table.step = FLICKS_PER_SECOND
    rods.table.value = X.time()
    rods.table.sample(dict(zip(rods.loose.copied.columns, [np.array([at[:, :3], at[:, :3] + P.IN]),
                                                           np.array([at[:, 3:]] * 2), np.tile(P.IN, (2, len(at), 1)),
                                                           np.zeros((2, len(at), 3))], strict=True)), count=2)
    np.testing.assert_allclose(numbers(rows[3].place, beads, .75), (1.5, 0, -.75), atol=1e-6)


def test_a_live_curve_carries_an_authors_axis():
    wire = P.Curve3D(lambda t: (t, 0, X.time() * t), thickness=.01)
    rows = P.Rows.along(wire, 3, along=P.UP)
    np.testing.assert_allclose(turn(of(rows, "turn", 1, 1))[:, 0], P.UP, atol=1e-6)


def test_a_sharp_edges_normal_stays_half_way_as_the_thing_stretches():
    box = P.Box(2, 2, 2)
    rows = P.Rows.along(box, 8, edges=lambda e: e.angle > 1 and e.place[2] > .9)
    box.stretch(3, 2)
    for i in range(8):
        assert of(rows, "normal", i)[2] == pytest.approx(np.sqrt(.5), abs=1e-6)


def test_cloth_that_has_not_been_solved_has_no_known_edges(tmp_path, monkeypatch):
    from palladion.core import bakes

    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    monkeypatch.setattr(bakes, "made", False)
    with pytest.raises(DiagnosticError, match="Rows.along"):
        P.Rows.along(P.Cloth(width=1, height=1, spacing=.2), 8)


def test_a_row_on_a_rope_already_stretched_knows_the_rod_it_is_on():
    rope = P.Rope((0, 0, 0), (2, 0, 0), length=3).stretch(4, 0)
    rows = P.Rows.along(rope, 9)
    beads = P.Copies(P.Sphere(radius=.03), rows)
    for i in (1, 2, 3):
        np.testing.assert_allclose(numbers(rows[i].place, beads), rows.stood[i], atol=2e-6)


@pytest.mark.parametrize("sliding", [True, False])
def test_a_sampled_edge_stands_by_the_face_between_moments(sliding, tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    places = np.array([[(0, 0, 0), (1, 0, 0), (-1, 1, 0)], [(0, 0, 0), (0, 3, 0), (-1, 1, 2)]], float)
    mesh = P.Mesh.from_samples(1, places, [(0, 1, 2)], sliding=sliding, exact=True)
    rows = P.Rows.along(mesh, 3, edges=lambda e: e.place[1] == 0)
    beads = P.Copies(P.Sphere(radius=.05), rows)
    for t in (.25, .5, .75):
        a = np.array([1-t, 3*t, 0])
        n = np.cross(a, (-1, 1, 2*t))
        axes = turn(numbers(rows[1].turn, beads, t))
        np.testing.assert_allclose(axes[:, 0], a / np.linalg.norm(a), atol=1e-6)
        np.testing.assert_allclose(axes[:, 2], n / np.linalg.norm(n), atol=1e-6)


def test_stretching_a_sampled_ridge_keeps_the_bisector(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    q = [(0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1)]
    fold = P.Mesh.from_samples(1, np.array([q, q], float), [(0, 1, 2), (1, 0, 3)], exact=True)
    rows = P.Rows.along(fold, 3, edges=.8)
    fold.stretch(3, 2)
    beads = P.Copies(P.Sphere(radius=.05), rows)
    np.testing.assert_allclose(numbers(rows[1].normal, beads, .5), (0, np.sqrt(.5), np.sqrt(.5)), atol=1e-6)


def test_a_fork_where_a_loop_meets_a_straight_line_has_one_row():
    for corners in (False, True):
        rows = P.Rows.along(P.Box(2, 2, 2), gap=.9, corners=corners,
                            edges=lambda e: e.angle > 1 and (e.place[2] > .9 or min(e.place[:2]) > .9))
        assert len(np.unique(rows.stood, axis=0)) == len(rows) == 10


def test_a_light_can_follow_one_row_on_a_loose_rope(tmp_path, monkeypatch):
    from palladion.core import bakes

    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    monkeypatch.setattr(bakes, "made", False)
    s = P.Scene()
    rope = P.Rope((0, 0, 2), (1, 0, 2), radius=.025)
    loose = P.Loose(rope)
    rows = P.Rows.along(rope, 5)
    s.add(loose, P.Copies(P.Sphere(radius=.03), rows), P.Sphere(rows[3].place, radius=.05))
    s.wait(1)
    s.to_wire()


def test_closed_loop_too_small_for_two_gets_a_single_row():
    loop = P.Curve3D([(0, 0, 0), (1, 0, 0), (0, 1, 0)], closed=True)
    assert len(P.Rows.along(loop, gap=4)) == 1


def test_closed_curve_fits_a_whole_number_of_gaps():
    ring = P.Curve3D(lambda t: (X.cos(t), X.sin(t), 0), (0, 2*np.pi))
    assert len(P.Rows.along(ring, gap=np.pi/4)) == 8


def test_bad_station_questions_name_the_line_words():
    for ask in ({}, {"count": 4, "where": lambda r: r.missing}, {"count": 4, "where": lambda r: r.place}):
        with pytest.raises(DiagnosticError, match="Rows.along"):
            P.Rows.along(P.Line3D(), **ask)


def test_a_formulas_rim_uses_its_length_not_the_pace_of_its_u():
    hill = P.ParametricSurface(lambda u, v: (.1*u + .9*u**3, v, P.time()*u), u_range=(0, 1), v_range=(0, 1), resolution=2)
    rows = P.Rows.along(hill, 5, edges=lambda e: len(e.normals) == 1 and e.place[1] == 0)
    for i in range(5):
        np.testing.assert_allclose(of(rows, "place", i), (i/4, 0, 0), atol=1e-6)
        u = of(rows, "uv", i)[0]
        np.testing.assert_allclose(of(rows, "place", i, 2), (i/4, 0, 2*u), atol=1e-6)


def test_a_round_ridge_is_measured_on_both_lips_not_on_the_facets():
    for r in (.01, 1.):
        rows = P.Rows.along(P.Cylinder(r, .3), gap=2*np.pi*r/10)
        assert len(rows) == 20
        np.testing.assert_allclose(np.hypot(*rows.stood[:, :2].T), r, rtol=5e-6)
        assert of(rows, "length", 0) == pytest.approx(2*np.pi*r, rel=5e-6)
        for i in (0, 3, 12):
            x, y, z = rows.stood[i]
            np.testing.assert_allclose(of(rows, "normal", i), np.array([x/r, y/r, np.sign(z)]) / np.sqrt(2), atol=5e-4)
            assert abs(turn(of(rows, "turn", i))[2, 0]) < 5e-4
