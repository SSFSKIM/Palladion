"""Solids made of other solids, reliefs, wear, sweeps and land: the measures that were asked for, on the meshes that come out."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.ir import builder, container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d import forms

pytestmark = pytest.mark.skipif(builder.compiled("skin") is None, reason="forms are worked out by the SDK's compiled part")


def mesh(m) -> tuple:
    points, triangles, normals = m.node.mesh
    size = [float(v) for v in m.node.scale]
    return points.reshape(-1, 3) * size, triangles.reshape(-1, 3).astype(np.int64), normals.reshape(-1, 3)


def volume(m) -> float:
    p, t, _ = mesh(m)
    a, b, c = (p[t[:, k]] for k in range(3))
    return float((a * np.cross(b, c)).sum() / 6)


def open_edges(m) -> int:
    p, t, _ = mesh(m)
    _, same = np.unique(np.round(p, 9), axis=0, return_inverse=True)
    e = np.concatenate([same.ravel()[t[:, k]] for k in ([0, 1], [1, 2], [2, 0])])
    e = np.sort(e[e[:, 0] != e[:, 1]], 1)
    return int((np.unique(e, axis=0, return_counts=True)[1] % 2).sum())


def turned_over(m) -> float:
    """The share of its triangles that face away from their normals."""
    p, t, n = mesh(m)
    a, b, c = (p[t[:, k]] for k in range(3))
    return float(((np.cross(b - a, c - a) * n[t].mean(1)).sum(1) < 0).mean())


BALL = 4 / 3 * math.pi
ONE = {
    "two balls": (lambda: P.Union(P.Sphere(radius=1), P.Sphere((1, 0, 0), 1)), 2 * BALL - math.pi * 5 / 12),
    "a hole": (lambda: P.Difference(P.Box(2, 2, 1), P.Cylinder(.5, 3)), 4 - math.pi / 4),
    "what two have": (lambda: P.Intersection(P.Sphere(radius=1), P.Sphere((1, 0, 0), 1)), math.pi * 5 / 12),
    "a rounded box": (lambda: P.Rounded(P.Box(1, 1, 1), .2), .6**3 + 6 * .36 * .2 + 3 * math.pi * .04 * .6 + BALL * .008),
    "a tube": (lambda: P.Tube([(0, 0, 0), (2, 0, 0)], .3), 2 * math.pi * .09 + BALL * .027),
    "a beam along a way": (lambda: P.Extrusion(P.Square(.2), along=[(0, 0, 0), (1, 0, 0), (1, 2, 0)]), 3 * .04),
    "a ring along a circle": (lambda: P.Extrusion(P.Circle(.1), along=P.Circle(1)), 2 * math.pi**2 * .01),
    "a cone along a way": (lambda: P.Extrusion(P.Circle(.3), along=[(0, 0, 0), (0, 0, 1)], size=lambda s: 1 - s), math.pi * .03),
}


@pytest.mark.parametrize("name", ONE)
def test_it_is_closed_and_as_large_as_it_should_be(name):
    make, right = ONE[name]
    m = make()
    assert volume(m) == pytest.approx(right, rel=5e-3)
    assert open_edges(m) == 0 and turned_over(m) < 1e-3
    assert m.closed


def test_a_seam_has_the_radius_that_was_asked_for():
    corner = P.Union(P.Box(2, 2, 1).move_to((0, 0, -.5)), P.Box(1, 2, 2).move_to((-.5, 0, 0)), inner_radius=.2)
    x = np.linspace(.001, .19, 40)
    # On the diagonal of the corner an arc of .2 lies .2 (sqrt 2 - 1) from it.
    away, _ = corner._form.at(np.stack([x, 0 * x, x], 1), False)
    assert np.interp(0, away, x) * math.sqrt(2) == pytest.approx(.2 * (math.sqrt(2) - 1), rel=.1)


def test_a_sharp_edge_stays_one():
    p, _, _ = mesh(P.Difference(P.Box(2, 2, 2), P.Box(1, 1, 3)))
    corner = np.linalg.norm(p - np.array([.5, .5, 1]), axis=1).min()
    assert corner < 1e-6


def test_what_goes_in_is_taken_as_it_stands():
    ball = P.Sphere(radius=.5).shift((3, 0, 0)).scale(2)
    both = P.Union(ball, P.Sphere((3, 0, 1), .5))
    ball.shift((5, 0, 0))
    assert np.allclose(both.get_center(), (3, 0, .25), atol=.02)
    once_more = P.Difference(both.shift((0, 1, 0)), P.Box(9, 9, 2).move_to((3, 1, -1)))
    assert np.allclose(once_more.get_center(), (3, 1, .75), atol=.02)


def test_a_union_keeps_the_colours_of_its_parts_and_a_cut_shows_the_inside():
    both = P.Union(P.Sphere((-1, 0, 0), .5, color="#ff0000"), P.Sphere((1, 0, 0), .5, color="#0000ff"))
    p, _, _ = mesh(both)
    colour = np.asarray(both.node.colors).reshape(len(p), -1)
    assert np.allclose(colour[p[:, 0] < 0][:, :3], (1, 0, 0), atol=1e-3) and np.allclose(colour[p[:, 0] > 0][:, :3], (0, 0, 1), atol=1e-3)
    melon = P.Difference(P.Sphere(radius=1, color="#00ff00", inside="#ff0000"), P.Box(2, 2, 2).move_to((1, 0, 0)))
    p, _, _ = mesh(melon)
    colour = np.asarray(melon.node.colors).reshape(len(p), -1)
    assert np.allclose(colour[np.linalg.norm(p, axis=1) < .9][:, :3], (1, 0, 0), atol=1e-3)
    assert np.allclose(colour[p[:, 0] < -.1][:, :3], (0, 1, 0), atol=1e-3)


def test_the_words_are_still_those_of_flat_shapes():
    with pytest.raises(TypeError):
        P.Union(P.Sphere(), P.Circle())


def test_nothing_left_says_so():
    with pytest.raises(DiagnosticError, match="nothing is left"):
        P.Intersection(P.Sphere(radius=1), P.Sphere((5, 0, 0), 1))
    with pytest.raises(DiagnosticError, match="thick"):
        P.Rounded(P.Box(1, 1, .1), .2)


def test_a_relief_goes_as_far_as_its_function_says():
    m = P.Relief(P.Sphere(radius=1), lambda r: .1 * (r.normal[:, 2] > 2) + .05)
    assert np.linalg.norm(mesh(m)[0], axis=1) == pytest.approx(1.05, abs=2e-3)
    seen = {}
    P.Relief(P.Sphere(radius=1), lambda r: seen.update(place=r.place.shape, chance=(r.chance.min(), r.chance.max())) or 0 * r.chance)
    assert seen["place"][1] == 3 and 0 <= seen["chance"][0] < .01 and .99 < seen["chance"][1] < 1


@pytest.mark.parametrize("kind", ("rock", "stone", "clay", "plaster", "hammered", "bark", "cracked", "concrete", "wood"))
def test_every_relief_leaves_a_body(kind):
    m = P.Relief(P.Cylinder(.5, 1), kind, finest=.02, seed=4)
    assert open_edges(m) == 0 and turned_over(m) < .01
    assert (mesh(m)[0] != mesh(P.Relief(P.Cylinder(.5, 1), kind, finest=.02, seed=5))[0][:1]).any()
    assert np.array_equal(mesh(m)[0], mesh(P.Relief(P.Cylinder(.5, 1), kind, finest=.02, seed=4))[0])


def test_wear_reads_edges_and_hollows():
    m = P.Weathered(P.Union(P.Box(1, 1, .3, bevel=.02), P.Rounded(P.Cylinder(.2, .5), .02).move_to((0, 0, .3))), "bronze")
    p, _, _ = mesh(m)
    edge, hollow, open_ = np.asarray(m.node.colors).reshape(len(p), -1).T[:3]
    r = np.hypot(p[:, 0], p[:, 1])
    rim = (np.abs(r - .19) < .012) & (p[:, 2] > .53)
    foot, flat = (np.abs(r - .2) < .01) & (np.abs(p[:, 2] - .16) < .01), (r > .33) & (np.abs(p[:, :2]).max(1) < .4) & (p[:, 2] > .149)
    assert edge[rim].mean() > .25 and hollow[foot].mean() > .4
    assert edge[flat].max() < .05 and hollow[flat].max() < .05 and open_[flat].min() > open_[foot].mean()


def test_a_thing_ages_as_the_film_goes():
    crate = P.Weathered(P.Box(1, 1, 1, bevel=.05), "painted metal", wear=.2, finest=.03)
    assert crate.set(dirt=.1) is crate
    scene = P.Scene()
    scene.add(crate)
    scene.play(crate.animate.set(wear=.9), run_time=1)
    scene.wait(.1)
    said = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
    moved = [said.Tracks(i) for i in range(said.TracksLength()) if said.Nodes(said.Tracks(i).Node()).KindType() == fb.NodeKind.ShaderValue]
    assert len(moved) == 1


# -- along a way -----------------------------------------------------------------------------------------------------------------
def test_a_shape_goes_along_a_way_as_one_sees_it_who_goes_there():
    flag = [(0, 0), (.3, 0), (.3, .1), (.1, .1), (.1, .5), (0, .5)]  # an L that stands up, its foot to the right
    p, _, _ = mesh(m := P.Extrusion(flag, along=[(0, 0, 0), (0, 4, 0)]))
    p = p + np.array(m.get_center(), float) - (p.min(0) + p.max(0)) / 2
    assert np.allclose(p.min(0), (0, 0, 0), atol=1e-9) and np.allclose(p.max(0), (.3, 4, .5), atol=1e-9)


def test_a_corner_is_mitred():
    m = P.Extrusion([(-.1, -.1), (.1, -.1), (.1, .1), (-.1, .1)], along=[(0, 0, 0), (2, 0, 0), (2, 2, 0)])
    p, _, _ = mesh(m)
    p = p + np.array(m.get_center(), float) - (p.min(0) + p.max(0)) / 2
    for corner in ((2.1, -.1, .1), (1.9, .1, .1)):
        assert np.linalg.norm(p - corner, axis=1).min() < 1e-9
    assert len(p) == 2 * 4 + 4 * 9  # two ends, and four rings of the four corners' sides


def test_a_turn_a_size_and_an_up():
    m = P.Extrusion(P.Rectangle(width=.4, height=.02), along=[(0, 0, 0), (0, 0, 3)], turn=(0, P.PI / 2), size=(1, .5))
    p, _, _ = mesh(m)
    top = p[p[:, 2] > p[:, 2].max() - 1e-9]
    wide = np.ptp(p[p[:, 2] < p[:, 2].min() + 1e-9], 0)
    assert np.allclose(sorted(np.ptp(top, 0)[:2]), (.01, .2), atol=1e-6) and np.allclose(sorted(wide[:2]), (.02, .4), atol=1e-6)
    assert np.argmax(np.ptp(top, 0)) != np.argmax(wide)
    road = P.Extrusion([(-.4, 0), (.4, 0), (.4, .05), (-.4, .05)], along=[(3 * math.cos(t), 3 * math.sin(t), .3 * t) for t in np.linspace(0, 12, 60)], up=P.OUT)
    _, t, n = mesh(road)
    assert (np.abs(n[:, 2]) > .99).sum() > 100  # its top faces up all the way


def test_what_a_way_refuses():
    with pytest.raises(DiagnosticError, match="more sharply"):
        P.Extrusion(P.Circle(1), along=[(0, 0, 0), (.3, .1, 0), (.4, .4, 0)])
    with pytest.raises(DiagnosticError, match="in place of a depth"):
        P.Extrusion(P.Circle(1), 2, along=[(0, 0, 0), (1, 0, 0)])
    with pytest.raises(DiagnosticError, match="go with along="):
        P.Extrusion(P.Circle(1), 2, size=.5)


# -- noise -----------------------------------------------------------------------------------------------------------------------
def test_noise_is_the_shaders():
    """`rises` of shaders/package/palladion/shader.slang, at one place, by hand."""
    def rises(seed, at, octaves):
        whole, apart = 0xffffffff, (0x9e3779b1, 0x85ebca77, 0xc2b2ae3d)
        at, out, share, start = np.array(at, float), 0.0, .85, seed * 0x85ebca6b + 0x6a09e667
        for k in range(octaves):
            cell = np.floor(at)
            t = at - cell
            w = t**3 * (t * (t * 6 - 15) + 10)
            for c in range(8):
                far = [c >> i & 1 for i in range(3)]
                h = (start + k * 0x9e3779b9) & whole
                for i in range(3):
                    h ^= ((int(cell[i]) + far[i]) * apart[i]) & whole
                h ^= h >> 15
                h = h * 0x2c1b3c6d & whole
                h ^= h >> 15
                leans = [(h >> 10 * i & 1023) * 2 / 1023 - 1 for i in range(3)]
                out += share * math.prod(w[i] if far[i] else 1 - w[i] for i in range(3)) * sum(leans[i] * (t[i] - far[i]) for i in range(3))
            at, share = at * 2, share / 2
        return out

    places = np.random.default_rng(1).normal(size=(50, 3)) * 9
    assert np.allclose(P.noise(places, .7, octaves=5, seed=9) / 2, [rises(9, q / .7, 5) for q in places], atol=1e-12)


# -- land ------------------------------------------------------------------------------------------------------------------------
@pytest.mark.parametrize("kind", ("mountains", "hills", "canyon", "dunes", "island"))
def test_land(kind):
    land = P.Terrain(200, 120, 30, kind, finest=2, seed=2)
    p, t, n = mesh(land)
    assert np.allclose(np.ptp(p, 0)[:2], (200, 120)) and p[:, 2].max() == pytest.approx(30) and (kind == "island" or p[:, 2].min() == pytest.approx(0))
    assert turned_over(land) < 1e-3 and (n[:, 2] > 0).all()
    q = p[len(p) // 3]
    assert land(q[0], q[1]) == pytest.approx(q[2]) and np.allclose(land.point_at(q[0], q[1]), q)
    assert np.array_equal(p, mesh(P.Terrain(200, 120, 30, kind, finest=2, seed=2))[0])


def test_water_finds_its_way_out_of_the_mountains():
    from palladion.three_d.terrain import shaped

    _, made = shaped("mountains", 1, 1, .2, 200, .7, 3)
    h = made["height"][1:-1, 1:-1]
    around = np.stack([np.roll(made["height"], (i, j), (0, 1))[1:-1, 1:-1] for i in (-1, 0, 1) for j in (-1, 0, 1) if i or j])
    assert (h < around.min(0)).mean() < .01  # hardly a hollow


def test_ground_of_ones_own():
    land = P.Terrain(100, 100, ground=lambda x, y: .1 * x + 5, rain=0, finest=1)
    assert land(20, 3) == pytest.approx(7, abs=.05)
    worked = P.Terrain(100, 100, ground=lambda x, y: 20 * np.exp(-(x**2 + y**2) / 600), rain=.6, finest=1)
    assert worked(0, 0) < 20 and np.asarray(worked([0, 5], [0, 5])).shape == (2,)


def test_a_form_from_nothing_but_points():
    ball = P.Sphere(radius=1)
    p, t, n = ball.node.mesh[0].reshape(-1, 3), ball.node.mesh[1].reshape(-1, 3), ball.node.mesh[2].reshape(-1, 3)
    away, out = forms.of_triangles(p, n, t).at(np.array([[2.0, 0, 0], [.5, 0, 0]]))
    assert np.allclose(away, (1, -.5), atol=2e-3) and np.allclose(out, (1, 0, 0), atol=2e-2)


def test_what_bends_or_is_rigged_is_refused_and_what_is_made_bends():
    bent = P.Box(1, 1, 1).bent_by(lambda x, y, z: (x + .1 * z * z, y, z))
    for make in (lambda b: P.Union(b, P.Sphere(radius=.4)), lambda b: P.Weathered(b, "stone"), lambda b: P.Relief(P.Group(b), "rock")):
        with pytest.raises(DiagnosticError, match="bends"):
            make(bent)
    held = P.Box(1, 1, 1)
    P.Group(held).bent_by(lambda x, y, z: (x, y, z + .1 * x))
    with pytest.raises(DiagnosticError, match="bends"):
        P.Rounded(held, .1)
    figure = P.Sphere(radius=1)
    figure.node.bent = object()
    with pytest.raises(DiagnosticError, match="bones"):
        P.Weathered(figure, "stone")
    P.Weathered(P.Box(1, 1, 1), "stone").bent_by(lambda x, y, z: (x + .1 * z * z, y, z))


def test_rows_lie_on_land_and_on_what_is_made():
    land = P.Terrain(40, 40, 6, "hills", finest=.5)
    rows = P.Rows.on(land, 50, up=P.OUT, where=lambda r: r.normal[2] > .5)
    x, y, z = np.asarray(rows.stood, float).reshape(-1, 3).T
    assert len(x) == 50 and np.abs(z - land(x, y)).max() < .1
    rock = P.Relief(P.Sphere(radius=1), "rock", finest=.06)
    assert len(np.asarray(P.Rows.on(rock, 30).stood).reshape(-1, 3)) == 30


@pytest.mark.parametrize("make", (lambda: P.Cylinder(radius=.5, height=1, bevel=.1), lambda: P.Cone(base_radius=.5, height=1, bevel=.1)))
def test_solids_with_rounded_rims_are_forms(make):
    solid = make()
    a = P.Rounded(solid, 0.02, finest=.03)
    assert volume(a) == pytest.approx(volume(solid), rel=.03) and not open_edges(a)


# -- what a review found -----------------------------------------------------------------------------------------------------------
def test_many_seams_in_one_place_stay_within_the_mesh():
    row = P.Union(*(P.Box(1, 1, 1).move_to((.15 * i, 0, 0)) for i in range(4)), inner_radius=.2, finest=.04)
    assert open_edges(row) == 0


def test_a_thing_within_another_is_as_deep_in_either_order():
    small, large, at = P.Box(1, 1, 1), P.Box(2, 2, 2), np.array([[.49, 0, 0]])
    for order in ((small, large), (large, small)):
        assert forms.form_of(P.Group(*order), "").at(at, False)[0][0] == pytest.approx(-.51)


def test_the_side_of_a_tube_that_widens_faces_as_it_should():
    form = forms.tube(np.array([[0, 0, 0], [1.0, 0, 0]]), np.array([.1, .6]))
    at = np.array([[.5, .6, 0], [.4, .3, .4]])
    way = np.stack([(form.at(at + d, False)[0] - form.at(at - d, False)[0]) / 2e-5 for d in np.eye(3) * 1e-5], 1)
    assert np.allclose(form.at(at)[1], way, atol=2e-3)


@pytest.mark.parametrize("make, words", (
    (lambda: P.Extrusion(P.Square(.2), along=[(0, 0, 0), (1, 0, 0), (1, 1, 1)], up=P.OUT), "climbs"),
    (lambda: P.Extrusion(P.Square(.2), along=[(0, 0, 0), (1, 0, 0), (1, .17, 0), (0, .17, 0)]), "fold"),
    (lambda: P.Weathered(P.Terrain(10, 10, finest=.1, color="#ff0000"), "stone"), "sheet"),
    (lambda: P.Union(P.Box(1, 1, 1).cut_by(P.HalfSpace(P.RIGHT)), finest=.08), "cut open"),
    (lambda: P.Relief(P.Box(1, 1, .1), lambda r: -.08 + 0 * r.chance, finest=.04), "inside out"),
    (lambda: P.Union(P.Weathered(P.Box(1, 1, 1), "stone"), P.Sphere(radius=.6)), "lay the look on"),
    (lambda: P.Union(P.Sphere(radius=.6), P.Group(P.Box(1, 1, 1), P.Weathered(P.Box(1, 1, 1), "stone"))), "lay the look on"),
    (lambda: P.Extrusion(P.Square(.2), along=[(0, 0, 0), (1, 0, 0), (.2, 0, 0)]), "fold"),
    (lambda: P.Relief(P.Box(1, 1, .1), lambda r: -.055 * np.exp(-(r.place[:, 0] ** 2 + r.place[:, 1] ** 2) / .03) * (np.abs(r.normal[:, 2]) > .7), finest=.02), "inside out"),
))
def test_what_would_come_out_wrong_is_refused(make, words):
    with pytest.raises(DiagnosticError, match=words):
        make()


def test_a_size_that_changes_through_a_corner():
    m = P.Extrusion(P.Square(.2), along=[(0, 0, 0), (1, 0, 0), (1, 1, 0)], size=(1, .7))
    assert open_edges(m) == 0 and turned_over(m) == 0


def test_a_part_too_thin_for_the_mesh_is_told_and_by_itself_the_mesh_is_fine_enough():
    parts = P.Box(1, 1, 1), P.Box(.02, .02, .02).shift((1, 0, 0))
    with pytest.warns(forms.LostInMeshWarning, match="finest"):
        P.Union(*parts, finest=.1)
    assert mesh(P.Union(P.Box(1, 1, 1), P.Box(.05, .05, .05).shift((.6, 0, 0))))[0][:, 0].max() == pytest.approx(.625, abs=.01)


def test_colours_go_through_groups_and_further_cuts_and_a_stated_one_wins():
    def seen(m):
        p = mesh(m)[0]
        c = np.asarray(m.node.colors).reshape(len(p), -1)[:, :3]
        return c[p[:, 0] < -.2].mean(0), c[p[:, 0] > .2].mean(0)

    a, b = P.Sphere((-1, 0, 0), .5, color="#ff0000"), P.Sphere((1, 0, 0), .5, color="#0000ff")
    for m in (P.Union(P.Group(a, b), P.Box(2, .1, .1, color="#ff0000")), P.Difference(P.Union(a, b), P.Cylinder(.1, 3)), P.Rounded(P.Group(a, b), .1)):
        left, right = seen(m)
        assert np.allclose(left, (1, 0, 0), atol=.1) and right[2] > .8
    cut = P.Difference(P.Box(1, 1, 1, color="#ff0000", inside="#0000ff"), P.Sphere((.5, 0, 0), .4), color="#00ff00")
    assert cut.node.colors is None


def test_land_is_where_it_is_drawn():
    land = P.Terrain(100, 100, ground=lambda x, y: .4 * np.abs(x - y), rain=0, finest=5)
    p, t, _ = mesh(land)
    middle = p[t].mean(1)
    assert np.abs(land(middle[:, 0], middle[:, 1]) - middle[:, 2]).max() < 1e-6
    strip = mesh(P.Terrain(100, 33, 5, "hills", finest=2))[0]
    assert np.allclose(np.ptp(strip, 0)[:2], (100, 33))
    with pytest.raises(ValueError, match="8 cells"):
        P.Terrain(100, 5, finest=5)
    clear = P.Terrain(50, 50, finest=2, casts_shadows=False)
    assert clear.node.casts_shadows is False


def test_a_board_is_fine_at_its_edges_and_large_where_it_is_flat():
    board = P.Weathered(P.Box(2, .34, .028, bevel=.004), "wood")
    p, t, _ = mesh(board)
    assert open_edges(board) == 0 and turned_over(board) < 1e-3 and len(t) < 120_000
    assert volume(board) == pytest.approx(volume(P.Box(2, .34, .028, bevel=.004)), rel=2e-3)
    near = (np.abs(p[:, 1]) > .1665) & (p[:, 2] > .0105) & (np.abs(p[:, 0]) < .9)  # on the rounding
    edge = np.asarray(board.node.colors).reshape(len(p), -1)[near, 0]
    assert near.sum() > 1000 and edge.max() > .2


@pytest.mark.parametrize("make", (
    lambda: P.Difference(P.Box(1, 1, .3), P.Cylinder(.2, 1), P.Box(.02, .8, .1).move_to((.35, 0, .15))),
    lambda: P.Union(P.Box(1, 1, .2, bevel=.02), P.Cone(.3, .6).shift((0, 0, .35)), inner_radius=.03),
))
def test_what_is_worn_stays_closed_as_its_flat_places_are_thinned(make):
    m = P.Weathered(make().rotate(.4, axis=P.RIGHT), "painted metal")
    assert open_edges(m) == 0 and turned_over(m) < 1e-3


def test_a_thing_goes_over_land_on_the_triangles_that_are_drawn():
    from palladion.expr import _f64

    land, way = P.Terrain(100, 60, 20, "hills", finest=2, seed=1), P.ValueTracker(0)
    for x, y in np.random.default_rng(0).uniform((-55, -32), (55, 32), (60, 2)):
        assert isinstance(high := land(_f64(float(x)), _f64(float(y))), X.Expr) and float(high) == pytest.approx(land(x, y), abs=1e-6)
    ball = P.Sphere(radius=1)
    ball.always.move_to(land.point_at(way.value, 0))
    scene = P.Scene()
    scene.add(land, ball)
    scene.play(way.animate.set_value(30))
    scene.to_wire()


def test_a_deep_dent_on_one_side_is_no_hole():
    m = P.Relief(P.Box(1, 1, .1), lambda r: -.075 * np.exp(-(r.place[:, 0] ** 2 + r.place[:, 1] ** 2) / .03) * (r.normal[:, 2] > .7), finest=.02)
    assert open_edges(m) == 0 and turned_over(m) < .01


def test_a_colour_changes_no_form():
    def both(a, b):
        return P.Rounded(P.Group(P.Extrusion(P.Square(1), 1, color=a), P.Extrusion(P.Square(1), 1, color=b).shift((.8, 0, 0))), .16, finest=.04)

    alike, unlike = both("#ff0000", "#ff0000"), both("#ff0000", "#0000ff")
    assert np.allclose(mesh(alike)[0], mesh(unlike)[0]) and volume(alike) > 1.7


def test_each_part_is_cut_open_in_its_own_inside():
    a, b = (P.Box(1, 1, 1, color="#ff0000", inside=c).shift((x, 0, 0)) for x, c in ((-1, "#00ff00"), (1, "#ffff00")))
    for body in (P.Group(a, b), P.Union(a, b), P.Rounded(P.Group(a, b), .05)):
        cut = P.Difference(body, P.Box(4, 1, 1).shift((0, 0, .5)), finest=.05)
        p = mesh(cut)[0]
        colour, floor = np.asarray(cut.node.colors).reshape(len(p), -1)[:, :3], np.abs(p[:, 2] - p[:, 2].max()) < 1e-6
        deep = floor & (np.abs(p[:, 1]) < .3)
        for side, want in ((-1, (0, 1, 0)), (1, (1, 1, 0))):
            assert np.allclose(colour[deep & (np.abs(p[:, 0] - side) < .3)], want, atol=.05)


def test_the_tint_of_a_mesh_goes_along():
    box = P.Box(1, 1, 1)
    p, t, _ = mesh(box)
    m = P.Union(P.Mesh(p, t, vertex_colors=np.ones((len(p), 3)), color="#ff0000", closed=True), finest=.1)
    assert np.allclose(np.asarray(m.node.colors).reshape(-1, 4)[:, :3] if m.node.colors is not None and np.size(m.node.colors) % 4 == 0 else
                       np.asarray(m.node.colors).reshape(-1, 3), (1, 0, 0), atol=.02)


def test_thinning_turns_nothing_over():
    m = P.Weathered(P.Box(2, 1, .3).rotate(.4, axis=(1, 1, 0)), "wood", finest=.036)
    p, t, n = mesh(m)
    area = (np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]) * n[t].mean(1)).sum(1)
    assert open_edges(m) == 0 and area.min() > -1e-4
