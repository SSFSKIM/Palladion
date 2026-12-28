"""Rows that lie on a thing and stay on it (`three_d/strewn.py`), against the thing's own points."""

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.core.bodies import Skin
from palladion.core.lighting import _Start
from palladion.expr import Op
from palladion.ir import builder
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import bending
from palladion.mobject.owner import Owner

compiled_depth = pytest.mark.skipif(builder.compiled("body_depth") is None, reason="no compiled depth queries built")


class _Now(_Start):
    """A row's formula by numbers: one moment, and where each node stands then."""

    def __init__(self, table, row: int, time: float = 0.0):
        super().__init__()
        self.table, self.row, self.time = table, row, time

    def value(self, e, frame):
        if e.op == Op.Time:
            return np.float64(self.time)
        if e.op == Op.Column:
            c = self.table.columns[e.owner.column]
            return np.float64(c.values[self.row, e.owner.component]) if c.values is not None else self.at_start(c.formula[e.owner.component])
        if e.op == Op.Read and e.owner.channel == "world":
            j, i = divmod(e.owner.component, 4)
            return self.stands(e.owner.node)[i, j]
        return super().value(e, frame)

    def stands(self, n):
        M = np.eye(4)
        while n is not None:
            M, n = self.placed(n) @ M, n.parent
        return M


def of(rows, name, row, time=0.0):
    now = _Now(rows.table, row, time)
    asked = [X.lift(rows.table.cell(name, k)) for k in range(rows._column(name)[1])]  # held: an evaluator knows them by identity
    return np.array([float(now.at_start(e)) for e in asked])


def turn(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def test_they_lie_on_a_ball_and_stay_there():
    ball = P.Sphere((1, 0, 0), 2)
    rows = P.Rows.on(ball, 40)
    ball.scale(.5).rotate(1, P.UP).shift((0, 3, 0))
    for k in range(5):
        at, n = of(rows, "place", k) - (1, 3, 0), of(rows, "normal", k)
        assert np.linalg.norm(at) == pytest.approx(1, abs=2e-3)
        assert n @ at == pytest.approx(1, abs=2e-3)
        np.testing.assert_allclose(turn(of(rows, "turn", k)) @ (0, 0, 1), n, atol=1e-6)
        assert of(rows, "size", k) == pytest.approx(.5)


def test_they_lie_on_a_formula_as_it_moves():
    hill = P.ParametricSurface(lambda u, v: (u, v, u * X.time() + .1 * v * v), u_range=(-1, 1), v_range=(-1, 1)).shift(P.OUT)
    rows = P.Rows.on(hill, 20)
    for k in range(5):
        for t in (0.0, 1.5):
            x, y, z = of(rows, "place", k, t)
            assert z == pytest.approx(1 + x * t + .1 * y * y, abs=1e-9)
            n = np.array([-t, -.2 * y, 1])
            np.testing.assert_allclose(of(rows, "normal", k, t), n / np.linalg.norm(n), atol=1e-9)


def test_a_larger_count_begins_with_the_same_ones():
    ball = P.Sphere()
    few, many = (P.Rows.on(ball, n, gap=.05, where=lambda r: r.normal[2] > 0) for n in (30, 300))
    assert (few.stood == many.stood[:30]).all()
    assert (many.stood[:, 2] > 0).all()
    assert not (P.Rows.on(ball, 30, seed=1).stood == few.stood).any()


def test_no_two_come_nearer_than_the_gap():
    at = P.Rows.on(P.Box(2, 2, .1), gap=.1).stood
    top = at[at[:, 2] > .049]
    apart = np.linalg.norm(top[:, None] - top[None], axis=2) + 9 * np.eye(len(top))
    assert apart.min() >= .1
    assert len(top) > .9 * .547 * 4 / (np.pi * .05 ** 2)  # as thick as places dealt by chance come
    with pytest.raises(DiagnosticError, match="fit the gap of 0.5"):
        P.Rows.on(P.Box(1, 1, 1), 1000, gap=.5)


def test_by_area_over_all_of_a_group():
    parts = P.Group(P.Box(1, 1, 1), P.Box(1, 1, 1).scale(3).shift(9 * P.RIGHT))
    at = P.Rows.on(parts, 4000).stood
    assert (at[:, 0] > 4).mean() == pytest.approx(.9, abs=.03)


def test_up_and_along():
    slope = P.Box(1, 1, .1).rotate(.5, P.RIGHT)
    rows = P.Rows.on(slope, 5, up=P.OUT, along=lambda r: (X.cos(X.time()), X.sin(X.time()), 0))
    for k in range(5):
        T = turn(of(rows, "turn", k, 1.0))
        np.testing.assert_allclose(T[:, 2], (0, 0, 1), atol=1e-9)
        np.testing.assert_allclose(T[:, 0], (np.cos(1), np.sin(1), 0), atol=1e-9)


def test_what_is_combed_goes_with_the_thing():
    ball = P.Sphere()
    combed, live = P.Rows.on(ball, 5, along=P.IN), P.Rows.on(ball, 5, along=lambda r: (0 * X.time(), 0, -1))
    T = [turn(of(combed, "turn", k)) for k in range(5)]
    np.testing.assert_allclose(T, [turn(of(live, "turn", k)) for k in range(5)], atol=1e-6)
    ball.rotate(np.pi / 2, P.RIGHT)
    for k in range(5):
        np.testing.assert_allclose(turn(of(combed, "turn", k)), [[1, 0, 0], [0, 0, -1], [0, 1, 0]] @ T[k], atol=1e-6)
        x, n = turn(of(live, "turn", k))[:, 0], of(live, "normal", k)
        assert x[2] == pytest.approx(-np.sqrt(1 - n[2] ** 2), abs=1e-6)


@pytest.mark.parametrize("mirrored", [1, -1])
def test_along_its_own_u_and_v(mirrored):
    # On a sheared sheet u and v don't cross at right angles.
    sheet = P.Mesh([(0, 0, 0), (2, 0, 0), (1, 1, 0)], [(0, 1, 2)], uvs=[(0, 0), (mirrored, 0), (0, 1)])
    hill = P.ParametricSurface(lambda u, v: (2 * u + v, v, 0 * u), u_range=(0, 1), v_range=(0, 1), resolution=4)
    for thing, u in (sheet, (mirrored, 0, 0)), (hill, (1, 0, 0)):
        for name, way in ("u", u), ("v", (np.sqrt(.5), np.sqrt(.5), 0)):
            rows = P.Rows.on(thing, 4, along=name)
            for k in range(4):
                np.testing.assert_allclose(turn(of(rows, "turn", k))[:, 0], way, atol=1e-6)
    with pytest.raises(DiagnosticError, match="has no u and v"):
        P.Rows.on(P.Mesh([(0, 0, 0), (2, 0, 0), (1, 1, 0)], [(0, 1, 2)]), 5, along="u")
    with pytest.raises(DiagnosticError, match="'u' or 'v'"):
        P.Rows.on(sheet, 5, along="w")


def test_a_comb_by_the_row_is_told_once():
    ball = P.Sphere()
    of_place = lambda r: r.place[2] * P.RIGHT + r.lean * P.UP + .2 * r.random("stray") * P.OUT  # noqa: E731
    rows = P.Rows.on(ball, 5, lean=lambda r: r.own[0], along=of_place)
    listed = P.Rows.on(ball, 5, along=np.stack([rows.stood[:, 2], rows.stood[:, 0], .2 * rows_random(rows)], 1))
    T = [turn(of(rows, "turn", k)) for k in range(5)]
    np.testing.assert_allclose(T, [turn(of(listed, "turn", k)) for k in range(5)], atol=1e-6)
    ball.rotate(np.pi / 2, P.RIGHT)
    np.testing.assert_allclose([turn(of(rows, "turn", k)) for k in range(5)], np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]]) @ T, atol=1e-6)


def rows_random(rows, name="stray"):
    from palladion.rows import chances

    return chances(len(rows), 0, name)


def test_a_row_knows_its_part_and_its_own_place_and_numbers():
    near, far = P.Sphere(), P.Group(P.Box(1, 1, 1), P.Sphere()).shift(5 * P.RIGHT)
    rows = P.Rows.on(P.Group(near, far), 40, which=lambda r: r.part, a=lambda r: r.random("a"), b=lambda r: r.random("b") + 2 * r.random("a"))
    for k in range(6):
        there = rows.stood[k, 0] > 3
        assert of(rows, "which", k) == there
        np.testing.assert_allclose(of(rows, "own", k), rows.stood[k] - (5 * there, 0, 0), atol=1e-6)
        assert of(rows, "b", k) != 3 * of(rows, "a", k)
    assert of(P.Rows(3, a=lambda r: r.random("a")), "a", 2) == of(P.Rows(9, a=lambda r: r.random("a")), "a", 2)
    assert (P.Rows.on(P.Group(near, far), 40, where=lambda r: r.part < .5).stood[:, 0] < 2).all()


def test_none_grows_within_another_of_the_things():
    a, b = P.Sphere(), P.Cylinder(radius=.6, height=3)
    hidden = P.Rows.on(P.Group(a, b), 4000, where=lambda r: r.inside)
    seen = P.Rows.on(P.Group(a, b), 4000, where=lambda r: ~r.inside)
    for rows, inside in (hidden, True), (seen, False):
        p, part = rows.stood, np.concatenate([of(rows, "part", k) for k in range(400)])
        r, z = np.hypot(p[:400, 0], p[:400, 1]), abs(p[:400, 2])
        within = np.where(part == 0, (r < .6) & (z < 1.5), np.hypot(r, z) < 1)
        sure = np.where(part == 0, abs(r - .6) > .01, abs(np.hypot(r, z) - 1) > .01)
        assert sure.sum() > 300 and (within == inside)[sure].all()


@compiled_depth
def test_how_far_within_another_one_begins():
    a, b = P.Sphere(), P.Sphere((1.5, 0, 0))
    shallow = P.Rows.on(P.Group(a, b), 4000, where=lambda r: (r.inside_by > 0) & (r.inside_by < .1))
    p = shallow.stood
    within = 1 - np.minimum(np.linalg.norm(p, axis=1), np.linalg.norm(p - (1.5, 0, 0), axis=1))  # of the one that it isn't on
    assert within.min() > -.002 and .08 < within.max() < .102
    assert (P.Rows.on(P.Group(a, b), 400, where=lambda r: ~(r.inside_by > 0)).stood == P.Rows.on(P.Group(a, b), 400, where=lambda r: ~r.inside).stood).all()


@compiled_depth
def test_how_deep_is_said_of_a_skin_that_faces_inwards_or_has_a_hole():
    ball = P.Sphere().node.mesh
    v, f = ball[0].reshape(-1, 3) + (1.5, 0, 0), ball[1].reshape(-1, 3)
    said = [P.Rows.on(P.Group(P.Sphere(), P.Mesh(v, g)), 900, where=lambda r: r.inside_by > .3).stood for g in (f, f[:, ::-1], np.delete(f, 700, 0))]
    for one in said:
        assert np.minimum(np.linalg.norm(one, axis=1), np.linalg.norm(one - (1.5, 0, 0), axis=1)).max() < .705
    tube = P.Curve3D(lambda t: (X.cos(t), X.sin(t), t / 4), t_range=(0, 6), thickness=.2)
    assert P.Rows.on(P.Group(tube, P.Box(.2, .2, 3).shift(P.RIGHT)), 50, where=lambda r: r.inside_by > .01).count == 50


def test_what_says_too_much_or_too_little_names_the_word_for_it():
    ball = P.Sphere()
    with pytest.raises(DiagnosticError, match=r'r.random\("chance2"\)'):
        P.Rows.on(ball, 10, size=lambda r: r.chance2)
    with pytest.raises(DiagnosticError, match=r'lean=lambda r: r.random\("lean"\)'):
        P.Rows.on(ball, gap=.5, lean=np.zeros(90))


def test_what_a_part_lacks_is_said():
    square = [(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)], [(0, 1, 2), (0, 2, 3)]
    pair = P.Group(P.Mesh(*square, uvs=[(.5, .5)] * 4, values=[3, 3, 3, 3], color=P.RED), P.Mesh(*square).shift(3 * P.RIGHT))
    with pytest.raises(DiagnosticError, match="its part 1, a Mesh, has no u and v"):
        P.Rows.on(pair, 5, long=lambda r: r.uv[0])
    assert of(P.Rows.on(pair[0], 5, long=lambda r: r.value), "long", 1) == pytest.approx(3)
    bright = P.Rows.on(P.Mesh(*square, vertex_colors=np.full((4, 3), 2.5)), 5, mine=lambda r: tuple(r.color)[0])
    assert of(bright, "mine", 0) > 1.4
    with pytest.raises(DiagnosticError, match="one size along x, y and z"):
        P.Rows.on(P.Mesh(*square), 3, size=(1, .1, 1))


def test_places_that_the_author_has():
    globe = P.Sphere((0, 0, 1), 2)
    lon, lat = np.radians([0, 90, -120, 45]), np.radians([0, 45, -60, 90])
    way = np.stack([np.cos(lat) * np.cos(lon), np.cos(lat) * np.sin(lon), np.sin(lat)], 1)
    cities = P.Rows.on(globe, uv=np.stack([lon / (2 * np.pi) % 1, lat / np.pi + .5], 1), name=[1, 2, 3, 4])
    near = P.Rows.on(globe, at=(0, 0, 1) + 5 * way)
    for k in range(4):
        np.testing.assert_allclose(of(cities, "place", k), (0, 0, 1) + 2 * way[k], atol=5e-3)
        np.testing.assert_allclose(of(near, "place", k), (0, 0, 1) + 2 * way[k], atol=5e-3)
    np.testing.assert_allclose(of(cities, "uv", 1), (.25, .75))
    dome = P.ParametricSurface(lambda u, v: (X.cos(u) * v, X.sin(u) * v, 1 - v * v), u_range=(0, 6), v_range=(0, 1), resolution=9)
    np.testing.assert_allclose(of(P.Rows.on(dome, uv=[(1.1, .013)]), "place", 0), (np.cos(1.1) * .013, np.sin(1.1) * .013, 1 - .013 ** 2), atol=1e-9)
    for ask in (lambda: P.Rows.on(globe, uv=[(1.2, .5)]), lambda: P.Rows.on(globe, 3, at=way), lambda: P.Rows.on(globe, at=way, gap=1),
                lambda: P.Rows.on(P.Group(globe, P.Sphere()), uv=[(0, 0)]), lambda: P.Rows.on(globe, at=(0, 0, 1))):
        with pytest.raises(DiagnosticError):
            ask()


def test_thenearest_place_of_a_triangle():
    from palladion.three_d.strewn import nearest

    g = np.random.default_rng(3)
    corners, points = g.normal(size=(40, 3, 3)), 2 * g.normal(size=(60, 3))
    corners[7] = corners[7, :1]  # one without an area
    s = np.stack(np.meshgrid(np.linspace(0, 1, 60), np.linspace(0, 1, 60)), -1).reshape(-1, 2)
    s = s[s.sum(1) <= 1]
    s = np.column_stack([1 - s.sum(1), s])
    t, shares, far = nearest(points, corners)
    np.testing.assert_allclose(np.linalg.norm(np.einsum("ni,nij->nj", shares, corners[t]) - points, axis=1), far, atol=1e-9)
    tried = np.linalg.norm(np.einsum("si,tij->stj", s, corners)[None] - points[:, None, None], axis=3).min((1, 2))
    assert (far <= tried + 1e-9).all() and (far > tried - .08).all()


def test_the_side_that_is_seen_and_an_offset_by_the_place():
    s = P.Scene()
    leaf = P.Mesh([(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0)], [(0, 1, 2), (0, 2, 3)], double_sided=True)
    s.camera.set(look_at=(0, 0, 0), distance=5, azimuth=0, elevation=-.5)
    for side in (s.camera, (0, 0, -3)):
        rows = P.Rows.on(leaf, 4, side=side, offset=.1, along=P.RIGHT)
        for k in range(4):
            np.testing.assert_allclose(of(rows, "normal", k), (0, 0, -1), atol=1e-9)
            assert of(rows, "place", k)[2] == pytest.approx(-.1)
            np.testing.assert_allclose(turn(of(rows, "turn", k)), np.diag([1., -1, -1]), atol=1e-9)
    s.add(leaf, eye := P.Dot3D((1, 0, -2)), P.Copies(P.Cone(.1, .2), P.Rows.on(leaf, 4, side=eye)), P.Copies(P.Cone(.1, .2), rows))
    s.play(eye.animate.shift(4 * P.OUT))
    s.to_wire()
    rows = P.Rows.on(leaf, 4, offset=lambda r: .1 * r.place[0] * r.normal[2])
    assert of(rows, "place", 2)[2] == pytest.approx(.1 * rows.stood[2, 0], abs=1e-6)


def test_one_size_of_three_for_all():
    assert of(P.Rows.on(P.Sphere(), 5, size=(.5, .06, 1)), "size", 3) == pytest.approx((.5, .06, 1))
    rows = P.Rows(place=np.zeros((4, 3)), size=(.5, .06, 1))
    assert of(rows, "size", 3) == pytest.approx((.5, .06, 1))
    assert P.Rows(size=(1, 2, 3)).table.columns[0].width == 1  # three rows
    with pytest.raises(DiagnosticError, match="its count 5,.* size 4"):
        P.Rows.on(P.Sphere(), 5, size=[1, 2, 3, 4])


def test_a_stated_column_may_read_ours():
    rows = P.Rows.on(P.Sphere(), 5, place=lambda r: r.place + .5 * r.normal, size=lambda r: 2 + 0 * r.chance, far=lambda r: r.place[0])
    assert np.linalg.norm(of(rows, "place", 0)) == pytest.approx(1.5, abs=2e-3)
    assert of(rows, "size", 0) == pytest.approx(2)
    assert of(rows, "far", 0) == pytest.approx(of(rows, "place", 0)[0])


def test_their_size_and_their_offset_grow_with_it():
    ball = P.Sphere()
    rows = P.Rows.on(ball, 5, size=lambda r: .5 + r.chance, offset=.1)
    fixed = P.Rows.on(ball, 5, size=lambda r: 1 / r.grown)
    before = of(rows, "size", 1)
    ball.scale(3)
    assert of(rows, "size", 1) == pytest.approx(3 * before)
    assert np.linalg.norm(of(rows, "place", 1)) == pytest.approx(3.3, abs=6e-3)
    assert of(fixed, "size", 1) == pytest.approx(1)


def test_what_lies_there_comes_along():
    sheet = P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)], uvs=[(0, 0), (1, 0), (0, 1)])
    rows = P.Rows.on(sheet, 5)
    np.testing.assert_allclose(of(rows, "uv", 2), rows.stood[2, :2], atol=1e-6)
    assert set(rows.columns()) >= {"place", "turn", "normal", "uv", "chance", "size", "color"}


def drawn(scene, *copies, time=0.0, **at) -> list:
    """Where the film has the first rows of each of `copies`: the place, and the three axes of what is copied, as columns."""
    got, place = [], bending.place

    def look(compiler):
        for c in copies:
            by, table = c.node.by, c.node.table
            for k in range(3):
                now = _Now(table, k, time)
                M = now.stands(c.node)
                p, q, size = ([float(now.at_start(e)) for e in [table.cell(by[w], i) for i in range(n)]] for w, n in (("place", 3), ("turn", 4), ("size", 1)))
                got.append((M[:3, :3] @ p + M[:3, 3], M[:3, :3] @ turn(q) * size[0]))

        place(compiler)

    bending.place = look
    try:
        scene.to_wire(**at)
    finally:
        bending.place = place
    return got


@pytest.mark.parametrize("held", [
    lambda *m: P.Group(*m).shift(P.UP).scale(2), lambda *m: P.Group(*m).stretch(-1, 0), lambda *m: P.Group(*m).rotate(.4, P.UP).stretch(3, 0).rotate(1, P.RIGHT),
    lambda *m: Owner(GroupNode(), *m).stretch(-1, 0).shift(P.UP), lambda *m: Owner(GroupNode(), Owner(GroupNode(), *m).stretch(.2, 1).rotate(1, P.UP), P.Cube()).stretch(-3, 0)])
def test_copies_go_by_the_thing_alone_whatever_holds_them(held):
    ball = P.Sphere()
    fur = P.Copies(P.Cone(.1, .2), P.Rows.on(ball, 10))
    s = P.Scene()
    s.add(held(ball, fur))
    film = drawn(s, fur)
    for (at, axes), (alone, turned) in zip(film, drawn(s, fur, at=0), strict=True):
        assert (at == alone).all() and (axes == turned).all()
    for k, (at, axes) in enumerate(film):
        np.testing.assert_allclose(at, of(fur.rows, "place", k), atol=1e-6)
        np.testing.assert_allclose(axes, turn(of(fur.rows, "turn", k)) * of(fur.rows, "size", k), atol=1e-6)
        np.testing.assert_allclose(np.array(numbers(fur[k].get_center(), fur)), at, atol=1e-6)  # and there it is read
    s.play(fur.animate.shift(P.LEFT), ball.animate.shift(P.OUT))
    s.to_wire()


def numbers(values, copies, time=0.0):
    now, held = _Now(copies.node.table, 0, time), [X.lift(v) for v in values]
    return [float(now.at_start(v)) for v in held]


def test_a_copy_of_both_lies_on_the_copy():
    ball = P.Sphere()
    fur = P.Copies(lambda r: P.Cone(.1, .2, color=r.tint), P.Rows.on(ball, 10, tint=lambda r: P.interpolate_color(P.RED, P.BLUE, r.chance)))
    other = P.Group(ball, fur).copy().shift(5 * P.RIGHT)
    s = P.Scene()
    s.add(ball, fur, other)
    at = drawn(s, fur, other[1])
    for k in range(3):
        np.testing.assert_allclose(at[3 + k][0] - at[k][0], (5, 0, 0), atol=1e-6)
        np.testing.assert_allclose(numbers(other[1][k].get_center(), other[1]), at[3 + k][0], atol=1e-6)
    s.play(other[0].animate.shift(P.OUT))
    s.to_wire()


def test_they_are_dealt_as_things_stand_at_that_line():
    s, k = P.Scene(), P.ValueTracker(0.0)
    sheet = P.ParametricSurface(lambda u, v: (u + X.time(), v, 0 * u), u_range=(0, 1), v_range=(0, 1))
    slope = P.ParametricSurface(lambda u, v: (u, v, k.value * u), u_range=(0, 1), v_range=(0, 1))
    s.add(sheet, slope, k)
    s.wait(1)
    rows = P.Rows.on(sheet, at=[(1, .5, 0)])
    np.testing.assert_allclose(of(rows, "place", 0, 1.0), (1, .5, 0), atol=1e-6)
    np.testing.assert_allclose(of(rows, "place", 0, 1.5), (1.5, .5, 0), atol=1e-6)  # and then go with it
    s.play(k.animate.set_value(3))
    assert (P.Rows.on(slope, 5, where=lambda r: r.normal[2] < .5).stood[:, 2] > 0).all()
    with pytest.raises(DiagnosticError, match="0 fit"):
        P.Rows.on(slope, 5, where=lambda r: r.normal[2] > .5)


def samples(tmp_path, monkeypatch, *, sliding=False, time=None, **more):
    """A sheet from -1 to 1 that goes a metre a moment along x, a moment a second."""
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    square = np.array([(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0)], float)
    more = {k: np.array(v, float) for k, v in more.items()}
    return P.Mesh.from_samples(1, dict(place=np.array([square + (t, 0, 0) for t in range(4)]), **more), [(0, 1, 2), (0, 2, 3)], sliding=sliding, time=time)


def test_they_are_dealt_on_the_moment_that_samples_are_at(tmp_path, monkeypatch):
    for sliding in False, True:
        sheet = samples(tmp_path, monkeypatch, time=1.5, sliding=sliding, foam=[[t] * 4 for t in range(4)])
        assert P.Rows.on(sheet, at=[(2.4, .5, 0)]).stood[0] == pytest.approx((2.4, .5, 0), abs=1e-4)
        assert len(P.Rows.on(sheet, 5, where=lambda r: r.foam > 1.4)) == 5


def test_where_asks_the_normals_that_the_rows_have(tmp_path, monkeypatch):
    lean = np.tile((.6, 0, .8), (4, 4, 1))
    rows = P.Rows.on(samples(tmp_path, monkeypatch, normal=lean), 5, where=lambda r: r.normal[2] < .9)
    assert rows.stood.shape == (5, 3)


def test_what_slides_goes_straight_beside_what_is_carried(tmp_path, monkeypatch):
    slides, goes = (samples(tmp_path, monkeypatch, sliding=k) for k in (True, False))
    rows = P.Rows.on(P.Group(slides, goes.shift(4 * P.UP)), 12)
    for k in range(12):
        x = [numbers(rows[k].place, P.Copies(P.Cube(.1), rows), t)[0] for t in (0, .25, 1)]
        assert x[1] - x[0] == pytest.approx(.25, abs=2e-3) and x[2] - x[0] == pytest.approx(1, abs=2e-3)


def test_those_of_a_round_thing_lie_on_it_however_finely_it_is_cut():
    rod = P.Cylinder(.01, .5)
    rows = P.Rows.on(rod, 400)
    side = abs(rows.stood[:, 2]) < .2499
    assert abs(np.hypot(*rows.stood[side, :2].T) - .01).max() < 1.2e-6 < .1 * .01 * (1 - np.cos(np.pi / 24))
    np.testing.assert_allclose(of(rows, "place", 3), rows.stood[3], atol=1e-7)
    assert (P.Rows.on(rod, 40).stood == rows.stood[:40]).all()
    six = P.Rows.on(P.Cylinder(1, 2, resolution=6), 400).stood  # which is a prism, and stays one
    assert np.hypot(*six[abs(six[:, 2]) < .999, :2].T).min() < .9


def test_the_normals_of_what_is_very_small():
    grain = P.Sphere(radius=.0005)
    rows = P.Rows.on(grain, 20)
    away = [of(rows, "normal", k) @ of(rows, "place", k) / .0005 for k in range(20)]
    assert min(away) > .99
    pin = P.Sphere()
    rows = P.Rows.on(pin, 20)
    before = [turn(of(rows, "turn", k)) for k in range(20)]
    pin.scale(1e-6)
    np.testing.assert_allclose([turn(of(rows, "turn", k)) for k in range(20)], before, atol=1e-6)


def test_along_u_of_a_formula_is_its_own_slope():
    sheet = P.ParametricSurface(lambda u, v: (u, v + u * u, 0 * u), u_range=(0, 1), v_range=(0, 1), resolution=2)
    rows = P.Rows.on(sheet, uv=[(.1, .5), (.8, .2)], along="u")
    for k, u in enumerate((.1, .8)):
        np.testing.assert_allclose(turn(of(rows, "turn", k))[:, 0], np.array([1, 2 * u, 0]) / np.hypot(1, 2 * u), atol=1e-9)


@pytest.mark.parametrize("ask", [lambda: P.Rows.on(P.Circle(), 5), lambda: P.Rows.on(P.Sphere(), 5, where=lambda r: r.tint),
                                 lambda: P.Rows.on(P.Sphere(), 5, where=lambda r: r.place)])
def test_what_has_no_meaning_is_refused(ask):
    with pytest.raises(DiagnosticError):
        ask()
    with pytest.raises(TypeError):
        P.Rows.on(P.Sphere())


@pytest.mark.parametrize("sliding", [False, True])
def test_they_lie_on_a_mesh_by_samples(sliding, tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    x, y = (a.ravel() for a in np.meshgrid(np.linspace(-1, 1, 20), np.linspace(-1, 1, 20)))
    at = lambda t: np.stack([x + .3 * t, y, .2 * np.sin(3 * x + 5 * t)], 1)  # noqa: E731
    k = np.arange(19 * 20).reshape(19, 20)[:, :-1].ravel()
    faces = np.concatenate([np.stack([k, k + 1, k + 21], 1), np.stack([k, k + 21, k + 20], 1)])
    cloth = P.Mesh.from_samples(10, dict(place=np.array([at(t / 10) for t in range(8)]), foam=np.array([3 * y + t for t in range(8)])), faces, sliding=sliding).shift(P.OUT)
    rows = P.Rows.on(cloth, 50)
    c = {c.name: k for k, c in enumerate(rows.table.columns)}
    got = rows.table.samples[0].values
    assert ("its speed" in c) == (not sliding)
    places = got["its place"].reshape(8, 50, 3)
    for t in (0, 5):
        s = places[t]
        np.testing.assert_allclose(s[:, 2], .2 * np.sin(3 * (s[:, 0] - .03 * t) + .5 * t), atol=4e-3)
    assert (got["foam"].reshape(8, 50) == pytest.approx(3 * places[..., 1] + np.arange(8)[:, None], abs=1e-3))
    np.testing.assert_allclose(places[:, :, 1], np.broadcast_to(places[0, :, 1], (8, 50)), atol=1e-4)  # each stays on its triangle
    assert (P.Rows.on(cloth, 50, where=lambda r: r.foam > 0).stood[:, 1] > 0).all()
    s = P.Scene()
    s.add(cloth, P.Copies(P.Cone(.02, .1), rows))
    s.wait(1)
    s.to_wire()


def test_a_joint_of_the_cores_nodes():
    from palladion.core import Group

    joint = Group(P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]).node)
    joint.translation = (4, 0, 0)
    assert (P.Rows.on(P.Mobject(joint), 9).stood[:, 0] >= 4).all()


def test_eighty_thousand_hairs_are_dealt_in_a_moment():
    import time

    body = P.Group(P.Sphere(radius=1), P.Sphere(radius=.6).shift(P.RIGHT))
    before = time.process_time()
    P.Rows.on(body, 80_000, where=lambda r: ~r.inside, along=lambda r: r.place - 3 * P.OUT)
    assert time.process_time() - before < 5


def test_they_fill_a_ball_evenly_and_go_with_it():
    ball = P.Sphere((1, 0, 0), 2)
    rows = P.Rows.inside(ball, 4000)
    r = np.linalg.norm(rows.stood - (1, 0, 0), axis=1)
    assert r.max() <= 2 and np.mean(r < 1) == pytest.approx(1 / 8, abs=.03)  # by volume
    assert np.abs(rows.stood.mean(0) - (1, 0, 0)).max() < .06
    more = P.Rows.inside(ball, 9000)
    np.testing.assert_allclose(more.stood[:4000], rows.stood)
    ball.scale(.5).rotate(P.PI / 2, P.OUT).shift((0, 3, 0))
    for k in range(3):
        x, y, z = rows.stood[k] - (1, 0, 0)
        np.testing.assert_allclose(of(rows, "place", k), (1 - y / 2, 3 + x / 2, z / 2), atol=1e-5)
        q = turn(of(rows, "turn", k))
        np.testing.assert_allclose(q @ q.T, np.eye(3), atol=1e-6)
        assert of(rows, "size", k) == pytest.approx(.5)


def test_what_lies_within_two_things_is_filled_once():
    pair = P.Group(P.Box(2, 2, 2), P.Box(2, 2, 2).shift(P.RIGHT))
    rows = P.Rows.inside(pair, 6000, up=P.OUT)
    x = rows.stood[:, 0]
    assert np.histogram(x, 3, (-1, 2))[0] / 6000 == pytest.approx([1 / 3] * 3, abs=.03)
    part = np.array([of(rows, "part", k)[0] for k in range(60)])
    np.testing.assert_array_equal(part, x[:60] > 1)
    np.testing.assert_allclose(turn(of(rows, "turn", 7)) @ (0, 0, 1), (0, 0, 1), atol=1e-6)


def test_inside_by_a_gap_a_condition_and_places_of_ones_own():
    box = P.Box(2, 1, 1)
    rows = P.Rows.inside(box, gap=.2, where=lambda r: r.own[0] > 0)
    d = np.linalg.norm(rows.stood[:, None] - rows.stood[None], axis=2)
    assert d[~np.eye(len(d), dtype=bool)].min() >= .2 and rows.stood[:, 0].min() > 0 and rows.count > 60
    np.testing.assert_allclose(P.Rows.inside(box, at=[(.5, .2, .1)]).stood, [(.5, .2, .1)])


@pytest.mark.parametrize("ask, says", [
    (lambda: P.Rows.inside(P.ParametricSurface(lambda u, v: (u, v, u * v)), 9), "not closed"),
    (lambda: P.Rows.inside(P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]), 9), "no inside"),
    (lambda: P.Rows.inside(P.Box(1, 1, 1), at=[(3, 0, 0)]), "not within it"),
    (lambda: P.Rows.inside(P.Sphere(), 9, tint=lambda r: r.uv[0]), "inside it"),
    (lambda: P.Rows.inside(P.Sphere(), 9, where=lambda r: r.normal[2] > 0), "depth"),
])
def test_what_has_no_inside_is_refused(ask, says):
    with pytest.raises(DiagnosticError, match=says):
        ask()


@compiled_depth
def test_how_deep_each_is():
    ball = P.Sphere(radius=2)
    rows = P.Rows.inside(ball, 300, where=lambda r: r.depth > .5)
    r = np.linalg.norm(rows.stood, axis=1)
    assert r.max() < 1.5
    assert [of(rows, "depth", k)[0] for k in range(5)] == pytest.approx(2 - r[:5], abs=.02)


def _halves():
    """Red on the left, green on the right half and clear there; 8 by 4 pixels."""
    a = np.zeros((4, 8, 4), np.uint8)
    a[:, :4], a[:, 4:] = (255, 0, 0, 255), (0, 255, 0, 0)
    a[0] = (0, 0, 255, 255)  # its top row
    return a


@pytest.mark.parametrize("thing", [
    lambda c: P.ParametricSurface(lambda u, v: (u, v, 0), u_range=(-2, 2), v_range=(1, 3), color=c),
    lambda c: P.Mesh([(-2, 1, 0), (2, 1, 0), (2, 3, 0), (-2, 3, 0)], [(0, 1, 2), (0, 2, 3)], uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], color=c),
])
def test_a_picture_and_the_things_own_colour_at_the_rows(thing):
    picture, paint = _halves(), P.ImagePaint(_halves(), pixelated=True)
    rows = P.Rows.on(thing(paint), 60, tint=lambda r: r.image(paint), clear=lambda r: r.image(paint, alpha=True))
    for k in range(60):
        x, y, _ = rows.stood[k]
        want = (0, 0, 1) if y > 2.5 else (1, 0, 0) if x < 0 else (0, 1, 0)
        np.testing.assert_allclose(of(rows, "tint", k), want, atol=1e-6)
        np.testing.assert_allclose(of(rows, "color", k), want, atol=1e-6)
        assert of(rows, "clear", k)[0] == (1 if y > 2.5 or x < 0 else 0)
    left = P.Rows.on(thing(P.RED), 80, where=lambda r: r.image(picture)[0] > .9)
    assert left.stood[:, 0].max() < .05 and left.stood[:, 1].max() < 2.55
    twice = P.Rows.on(thing(P.RED), 80, where=lambda r: r.image(P.ImagePaint(picture, repeat=(2, 1), pixelated=True))[0] > .9).stood[:, 0]
    assert ((twice < -1) | (twice > 0) & (twice < 1)).all() and (twice > 0).any()


def test_a_picture_needs_a_thing_with_u_and_v():
    bare = P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)])
    for ask in (lambda: P.Rows.on(bare, 3, tint=lambda r: r.image(_halves())), lambda: P.Rows(3, tint=lambda r: r.image(_halves()))):
        with pytest.raises(DiagnosticError, match="u and v"):
            ask()


def _cube(at=(0, 0, 0), size=1, turned=False):
    """Its corners and its triangles, which face outwards, or turned inwards."""
    corners = np.array([(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)], float) * size + at
    sides = (0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)
    faces = np.array([t for a, b, c, d in sides for t in ((a, b, c), (a, c, d))])
    return corners, faces[:, ::-1] if turned else faces


def _one_mesh(*of):
    first = np.cumsum([0] + [len(v) for v, _ in of])
    return P.Mesh(np.vstack([v for v, _ in of]), np.vstack([f + n for (_, f), n in zip(of, first)]))


def _six_sheets(x=0.0):
    """A room of one unit, its walls divided each in its own way."""
    s = [((1, 0, x), (0, 1, 0), (0, 0, z)) for z in (0, 1)] + [((1, 0, x), (0, 0, y), (0, 1, 0)) for y in (0, 1)] + [((0, 0, x + z), (1, 0, 0), (0, 1, 0)) for z in (0, 1)]
    return P.Group(*(P.ParametricSurface(lambda u, v, M=M: tuple(a * u + b * v + c for a, b, c in M), u_range=(0, 1), v_range=(0, 1), resolution=n)
                     for M, n in zip(s, (1, 7, (3, 5), 4, 2, 9))))


@pytest.mark.parametrize("two", [
    lambda: P.Group(P.Group(P.Box(2, 2, 2), P.Box(2, 2, 2).shift(P.RIGHT))),
    lambda: P.Group(P.Group(P.Group(P.Box(2, 2, 2)), P.Group(P.Box(2, 2, 2).shift(P.RIGHT)))),
    lambda: _one_mesh(_cube((-1, -1, -1), 2), _cube((0, -1, -1), 2)),
    lambda: P.Group(P.Group(_six_sheets(-.5), _six_sheets(0))).scale(2, about_point=P.ORIGIN),
])
def test_two_bodies_that_overlap_are_filled_alike_however_they_are_held(two):
    x = P.Rows.inside(two(), 6000).stood[:, 0]
    assert np.histogram(x, 3, (-1, 2))[0] / 6000 == pytest.approx([1 / 3] * 3, abs=.03)
    if two().submobjects:
        np.testing.assert_allclose(P.Rows.inside(two(), at=[(.5, .1, .2)]).stood, [(.5, .1, .2)])


def test_one_goes_along_with_the_body_that_it_is_in():
    a, b = P.Box(2, 2, 2), P.Box(2, 2, 2).shift(P.RIGHT)
    rows = P.Rows.inside(P.Group(P.Group(a, b)), at=[(-.05, 0, 0), (.95, 0, 0), (1.05, 0, 0)])  # each next to a side of the other one
    b.shift(P.UP)
    np.testing.assert_allclose([of(rows, "place", k) for k in range(3)], [(-.05, 0, 0), (.95, 0, 0), (1.05, 1, 0)], atol=1e-9)


def test_a_hollow_in_a_mesh_stays_empty_and_a_solid_in_a_solid_is_one_more():
    middle = lambda rows: ((rows.stood > 1) & (rows.stood < 2)).all(1).mean()  # noqa: E731
    assert middle(P.Rows.inside(_one_mesh(_cube(size=3), _cube((1, 1, 1), 1, turned=True)), 3000)) == 0
    assert middle(P.Rows.inside(P.Group(P.Mesh(*_cube(size=3)), P.Mesh(*_cube((1, 1, 1)))), 6000)) == pytest.approx(1 / 27, abs=.01)


@compiled_depth
def test_how_deep_each_is_in_the_body_that_holds_it():
    pair = P.Group(P.Group(P.Box(2, 2, 2), P.Box(2, 2, 2).shift(P.RIGHT)))
    rows = P.Rows.inside(pair, at=[(.9, 0, 0), (1.3, 0, 0)])
    assert [of(rows, "depth", k)[0] for k in range(2)] == pytest.approx([.1, .7])


@pytest.mark.parametrize("along", ["u", "v"])
def test_what_is_inside_has_no_u_and_v_to_lie_along(along):
    boxes = P.Group(P.Box(1, 1, 1), P.Box(1, 1, 1).shift(3 * P.RIGHT))
    for ask in (lambda: P.Rows.inside(P.Sphere(), 9, along=along), lambda: P.Rows.inside(boxes, at=[(3, 0, 0)], along=along)):
        with pytest.raises(DiagnosticError, match="these are inside it"):
            ask()


def test_a_column_named_image_is_the_authors():
    assert float(P.Rows(image=[1, 2, 3])[1].image) == 2
    assert of(P.Rows(image=[1, 2, 3], twice=lambda r: 2 * r.image), "twice", 2) == 6
    ball, red = P.Sphere(), np.full((2, 2, 3), (255, 0, 0), np.uint8)
    rows = P.Rows.on(ball, 3, image=lambda r: r.image(red), tint=lambda r: r.image)
    np.testing.assert_allclose(of(rows, "tint", 1), (1, 0, 0))
    leans = P.Rows.on(ball, 3, image=[(0, 0, -1)] * 3, along=lambda r: r.image)
    np.testing.assert_allclose([turn(of(leans, "turn", k)) for k in range(3)], [turn(of(P.Rows.on(ball, 3, along=P.IN), "turn", k)) for k in range(3)], atol=1e-6)


def test_what_is_not_closed_has_no_inside_wherever_one_asks():
    corners, faces = _cube()
    ball = P.Sphere().node.mesh
    lacks_one = P.Mesh(ball[0].reshape(-1, 3), np.delete(ball[1].reshape(-1, 3), 500, 0))
    for thing, at in ((P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]), (.25, .25, .1)), (P.Mesh(corners, faces[:-1]), (.5, .5, .5)), (lacks_one, (0, 0, 0)),
                      (P.Group(P.Mesh(corners, faces), P.Mesh(corners + 2, faces[:-1])), (.5, .5, .5)), (P.Group(*_six_sheets().submobjects[:5]), (.5, .5, .5))):
        for ask in ({"count": 9}, {"at": [at]}):
            with pytest.raises(DiagnosticError, match="not closed"):
                P.Rows.inside(thing, **ask)
    said = P.Mesh(corners, faces[:-1])
    said.closed = True
    assert P.Rows.inside(said, 400).stood.mean(0) == pytest.approx([.5] * 3, abs=.08)
    halves = P.Group(P.Mesh(corners, faces[:5]), P.Mesh(corners, faces[5:-1]))  # as a model in two materials has them, `model.closed = True`
    halves[0].node.skin = halves[1].node.skin = Skin(closed=True)
    assert P.Rows.inside(halves, 400).stood.mean(0) == pytest.approx([.5] * 3, abs=.08)


@pytest.mark.parametrize("thing", [
    lambda: P.Curve3D(lambda t: (X.cos(t), X.sin(t), t / 4), t_range=(0, 12), thickness=.05),
    lambda: P.Extrusion(P.Star(), .3), lambda: P.Dodecahedron(), lambda: P.Torus(), lambda: P.Cone(), lambda: P.Cylinder(), _six_sheets,
])
def test_what_the_sdk_makes_closed_is_closed(thing):
    assert P.Rows.inside(thing(), 50).count == 50


@pytest.mark.parametrize("thin", [
    lambda: P.Box(5, .05, .05).rotate(.7, (1, 2, 3)),
    lambda: P.Curve3D(lambda t: (2 * X.cos(t), 2 * X.sin(t), t / 4), t_range=(0, 30), thickness=.01),
    lambda: _one_mesh(*((r * P.Sphere().node.mesh[0].reshape(-1, 3), P.Sphere().node.mesh[1].reshape(-1, 3)[:, ::w]) for r, w in ((1, 1), (.998, -1)))),
])
def test_a_thin_thing_is_filled_as_readily_as_a_thick_one(thin):
    import time

    thing = thin()
    before = time.process_time()
    assert P.Rows.inside(thing, 20_000).count == 20_000
    assert time.process_time() - before < 10


def test_a_thin_things_rows_lie_evenly_and_fill_it_to_the_gap():
    rod = P.Box(5, .05, .05)
    own = lambda rows: rows.stood @ turn(tuple(np.array([1, 2, 3]) / np.sqrt(14) * np.sin(.35)) + (np.cos(.35),))  # noqa: E731
    p = own(P.Rows.inside(rod.rotate(.7, (1, 2, 3)), 8000))
    assert np.histogram(p[:, 0], 5, (-2.5, 2.5))[0] / 8000 == pytest.approx([.2] * 5, abs=.02)
    assert np.histogram(p[:, 1], 5, (-.025, .025))[0] / 8000 == pytest.approx([.2] * 5, abs=.02)
    x = np.sort(own(P.Rows.inside(rod, gap=.1))[:, 0])
    assert len(x) > 30 and np.diff(x).max() < .2  # nowhere is there room for one more


def test_a_picture_goes_round_as_it_does_on_the_thing():
    two = np.array([[(255, 0, 0), (0, 255, 0)]], np.uint8)
    ball = P.Sphere(color=P.ImagePaint(two))
    uv = [(.01, .5), (.3, .5), (.99, .5)]
    rows = P.Rows.on(ball, uv=uv, tint=lambda r: r.image(two), held=lambda r: r.image(P.ImagePaint(two, spread="pad")))
    for k in range(3):
        np.testing.assert_allclose(of(rows, "tint", k), of(rows, "color", k), atol=1e-6)
    assert of(rows, "held", 0)[0] == pytest.approx(1) and of(rows, "tint", 0)[0] < .8
    both = P.Group(ball, P.ParametricSurface(lambda u, v: (u + 3, v, 0)))
    left = lambda r: r.image(two)[0] > .999  # noqa: E731
    near = P.Rows.on(both, 300, where=left, u=lambda r: r.uv[0])
    u, sheet = np.array([(of(near, "u", k)[0], near.stood[k, 0] > 2) for k in range(300)]).T
    assert u[sheet == 0].min() > .2 and u[sheet == 1].min() < .05


def test_a_picture_is_read_where_the_place_is_on_the_mesh():
    wide = np.full((1, 2048, 3), 255, np.uint8)
    wide[:, [0, -1]] = 0
    paint = P.ImagePaint(wide, spread="pad")
    rows = P.Rows.on(P.Sphere(color=paint), uv=[(1, 0), (.4, .6)], tint=lambda r: r.image(paint))
    for k in range(2):
        np.testing.assert_allclose(of(rows, "tint", k), of(rows, "color", k), atol=1e-6)
    np.testing.assert_allclose(of(rows, "uv", 0), (1, 0))


def _sheet(names, **said):
    corners, faces = np.array([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)], float), [(0, 1, 2), (0, 2, 3)]
    fields = {n: np.array([(k + 1) * corners[:, 0] + t for t in range(4)]) for k, n in enumerate(names)}
    return P.Mesh.from_samples(10, dict(place=np.array([corners] * 4), **fields), faces, **said)


def test_one_lies_on_a_mesh_that_is_coloured_by_its_samples(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    sheet = _sheet(("foam", "heat"), color_by="heat")
    rows = P.Rows.on(sheet, 20, where=lambda r: r.value > 1)
    got = rows.table.samples[0].values
    assert rows.stood[:, 0].min() > .5
    np.testing.assert_allclose(got["value"], got["heat"])
    np.testing.assert_allclose(got["value"].reshape(4, 20), 2 * rows.stood[:, 0] + np.arange(4)[:, None], atol=1e-5)
    s = P.Scene()
    s.add(sheet, P.Mark(P.RED, on=sheet, at=(.5, .5, 0), width=.2))
    s.to_wire()
    with pytest.raises(DiagnosticError, match="changes by itself"):
        P.Rows.inside(sheet, 9)


def test_a_simulations_own_depth_is_read_as_any_other_number(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    rows = P.Rows.on(_sheet(("depth", "foam")), 20, where=lambda r: (r.depth > .5) & (r.foam > 1), far=lambda r: 3 * r.depth)
    assert rows.stood[:, 0].min() > .5
    np.testing.assert_allclose(rows.table.samples[0].values["depth"].reshape(4, 20), rows.stood[:, 0] + np.arange(4)[:, None], atol=1e-5)
    assert "far" in rows.columns()


def test_no_uv_is_no_places():
    with pytest.raises(TypeError, match="say how many"):
        P.Rows.on(P.Sphere(), uv=None)
    with pytest.raises(TypeError, match="say how many"):
        P.Rows.on(P.Sphere(), uv=None, where=lambda r: r.normal[2] > 0)
    assert P.Rows.on(P.Sphere(), 7, uv=None).count == 7


def test_a_place_before_an_edge_goes_to_the_side_that_faces_it() -> None:
    asked = {(2.65, -2, .3): (0, -1, 0), (1, -.19, .3): (-1, 0, 0), (2.66, -.19, 5): (0, 0, 1)}
    rows = P.Rows.on(P.Box(.9, .36, 1.6).move_to((3.12, 0, 0)), at=list(asked))
    for k, side in enumerate(asked.values()):
        assert np.allclose(of(rows, "normal", k), side), k


def test_an_open_sheet_holds_nothing_that_is_far_from_it():
    from palladion.three_d.strewn import _WAYS

    sheet = P.ParametricSurface(lambda u, v: (u, v, .1 * u * v), u_range=(-2, 2), v_range=(-2, 2))
    ball = P.Sphere(radius=.3).shift(-6 * np.array(_WAYS[0]))
    rows = P.Rows.on(P.Group(sheet, ball), 2000, where=lambda r: ~r.inside)
    assert (abs(rows.stood[:, 2]) > 1).sum() > 40


@pytest.mark.parametrize("name", ["depth", "inside_by"])
def test_depth_without_the_compiled_part_names_the_question_and_the_remedy(monkeypatch, name):
    from palladion.three_d import strewn

    monkeypatch.setattr(strewn.builder, "compiled", lambda _: None)
    with pytest.raises(DiagnosticError, match=rf"r\.{name}.*release preset"):
        if name == "depth":
            P.Rows.inside(P.Sphere(), 5, where=lambda r: r.depth > .1)
        else:
            P.Rows.on(P.Group(P.Sphere(), P.Sphere((1, 0, 0))), 50, where=lambda r: r.inside_by > .1)


def test_a_second_deal_keeps_clear_as_the_first_stands_now():
    hill = P.Mesh([(0, 0, 0), (4, 0, 0), (4, 3, 0), (0, 3, 0)], [(0, 1, 2), (0, 2, 3)])
    big = P.Rows.on(hill, 16, gap=.35)
    hill.shift(6 * P.RIGHT)
    few, many = (P.Rows.on(hill, n, gap=.26, clear_of=big) for n in (12, 48))
    np.testing.assert_array_equal(few.stood, many.stood[:12])
    assert np.linalg.norm(many.stood[:, None] - (big.stood + 6 * P.RIGHT), axis=2).min() >= .26
    spots = P.Rows(place=np.array([[7., 1., 0.], [8., 1., 0.]]))
    other = P.Rows.on(hill, gap=.4, clear_of=spots)
    assert np.linalg.norm(other.stood[:, None] - [[7, 1, 0], [8, 1, 0]], axis=2).min() >= .4
    with pytest.raises(DiagnosticError, match="gap="):
        P.Rows.on(hill, 5, clear_of=big)
    with pytest.raises(DiagnosticError, match="place"):
        P.Rows.on(hill, 5, gap=.1, clear_of=P.Rows(size=[1., 1.]))


def test_a_second_deal_keeps_clear_between_samples(tmp_path, monkeypatch):
    sheet = samples(tmp_path, monkeypatch, time=.5)
    big = P.Rows.on(sheet, 10)
    sheet.node.sample_time = 1.5
    small = P.Rows.on(sheet, 20, gap=.2, clear_of=big)
    assert np.linalg.norm(small.stood[:, None] - (big.stood + P.RIGHT), axis=2).min() >= .2
