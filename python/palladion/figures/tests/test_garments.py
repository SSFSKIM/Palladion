"""What a figure wears, as cloth (`P.Figure(cloth=...)`): which of it that is, what it hangs from and what it meets. What the engine makes of it is
cpp/daemon/jobs/tests/bakes_test.cpp's."""

import numpy as np
import pytest

import palladion as P
from palladion.core import bakes
from palladion.figures import garments
from palladion.ir import schema_fb as fb
from palladion.three_d.even import edges_of
from palladion.three_d.tests.test_cloth import Package, own_store  # noqa: F401  (a fixture)

BONES = {"hips": (0, 0, .9)} | {f"{b}.{s}": (up if up == "hips" else f"{up}.{s}", (x, 0, z)) for s, x in (("L", .09), ("R", -.09)) for b, up, z in (("leg", "hips", .88), ("shin", "leg", .48), ("foot", "shin", .08))}


def cone(low, high, wide_low, wide_high, n=40, m=30):
    """The side of a cone, open at both its ends, with a picture's coordinates that end where they begin."""
    u, v = np.meshgrid(np.arange(n + 1) / n, np.arange(m + 1) / m, indexing="ij")
    a, r = 2 * np.pi * u, wide_low + (wide_high - wide_low) * v
    points = np.stack([r * np.cos(a), r * np.sin(a), low + (high - low) * v], -1).reshape(-1, 3)
    i, j = (k.ravel() for k in np.meshgrid(np.arange(n), np.arange(m), indexing="ij"))
    a, b, c, d = i * (m + 1) + j, (i + 1) * (m + 1) + j, (i + 1) * (m + 1) + j + 1, i * (m + 1) + j + 1
    return P.Mesh(points, np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)]), normals="smooth", uvs=np.stack([u, v], -1).reshape(-1, 2))


def dancer(cloth="cotton", **more):
    skirt = cone(.45, .95, .30, .14)
    skirt.node.key = "skirt"
    legs = {b: P.Cylinder(.05, .4).move_to((x, 0, z)) for b, x, z in (("leg.L", .09, .68), ("shin.L", .09, .28), ("leg.R", -.09, .68), ("shin.R", -.09, .28))}
    f = P.Figure.made("dancer", BONES, parts=legs | {"hips": P.Cylinder(.135, .14).move_to((0, 0, .93))}, skins=P.Skin(skirt, along=("hips",), weights=np.ones((len(skirt.node.mesh[0]) // 3, 1))),
                      body={"hips": "hips", "leg": "leg.*", "shin": "shin.*", "foot": "foot.*"}, own={"turns": ["hips turn.z 1"]}, cloth=cloth and {"skirt": cloth}, alive=0, **more)
    return f, skirt


def test_a_garment_is_the_same_thing_of_the_scene_whose_points_are_worked_out():
    f, skirt = dancer()
    s = P.Scene(fps=24)
    s.add(f)
    s.wait(1)
    got = Package(s)
    assert skirt.node.cloth.apart and skirt.node.shape is not None
    k, run = got.of("Bake")
    assert run.FromRest() and run.Settle() * run.Step() == pytest.approx(1.5 * 705_600_000, rel=.05)
    rig = got.of("Rig")[1]
    assert rig.Rest() in rig.InputsAsNumpy()  # the skirt begins where the figure was made
    reads = got.reads(run)
    pin, = [r for r in reads if isinstance(r, fb.BakePin)]
    met = [r for r in reads if isinstance(r, fb.BakeBody)]
    assert len(met) == 5  # legs and hips, which are the script's own solids
    guide = got.table(fb.Surface, got.nodes[pin.With()].Kind())
    assert guide.SourceType() == fb.SurfaceSource.SkinnedMesh and pin.Points() is not None and pin.Among() is not None and pin.Far() is not None


def test_its_figure_comes_from_where_its_meshes_were_made():
    """A limb that is told nothing hangs by itself, however little it is told: so no share of what a figure is told is its rest, and what it does goes from there on."""
    bones = BONES | {"arm": ("hips", (.15, 0, 1.4)), "fore": ("arm", (.42, 0, 1.4))}
    f = P.Figure.made("dancer", bones, parts={"arm": P.Cylinder(.04, .25).move_to((.28, 0, 1.4)), "hips": P.Box(.2, .2, .4).shift((0, 0, 1.2))}, body={"hips": "hips"}).plain
    told = f.said({("hips", "turn"): 1.2, ("hips", "z"): -.1}, 1)
    told |= {"arm|rotation_quaternion": np.array([[-np.cos(1.1), 0, np.sin(1.1), 0]])}  # as good as its opposite
    at = lambda far: f.rig(f.on_the_way(told, np.array([far])), 1)  # noqa: E731
    places = lambda S: np.concatenate([S.matrix(b)[0] for b in bones])  # noqa: E731
    rest = np.concatenate([f.rig.bones[b]["rest"] for b in bones])
    assert np.abs(places(at(0.0)) - rest).max() < 1e-12 and np.abs(places(at(1.0)) - places(f.rig(told, 1))).max() < 1e-12
    way = np.array([places(at(k)) for k in np.linspace(0, 1, 41)])
    assert np.abs(way[-1] - rest).max() > .5 and np.abs(np.diff(way, axis=0)).max() < .1
    long = [np.linalg.norm(at(k).matrix("fore")[0, :3, 3] - at(k).matrix("arm")[0, :3, 3]) for k in (0, .3, .6, 1)]
    assert np.ptp(long) < 1e-9


def test_it_is_held_where_it_lies_close_and_never_by_the_legs():
    f, _ = dancer()
    g = f._clothes["skirt"].cloth
    z = g.points[g.held][:, 2]
    assert z.min() > .85 and (g.far >= 0).all() and g.far.max() <= garments.FREE + 1e-9
    assert (g.far == 0).sum() > 10  # sewn round the hips
    E, _, count = edges_of(g.faces, len(g.points))
    assert count.max() == 2 and g.area == pytest.approx(np.pi * (.30 + .14) * np.hypot(.5, .16), rel=.01)
    # Each of its points is where the guide has it at rest.
    P0 = f.plain.file.skins.meshes["skirt"].points
    assert np.abs((g.shares[..., None] * P0[g.among]).sum(1) - g.points[g.held]).max() < 2e-3
    assert np.allclose(g.shares.sum(1), 1)


def test_what_is_drawn_is_the_garment_as_it_was_made():
    f, skirt = dancer()
    g = f._clothes["skirt"].cloth
    m = f.plain.file.skins.meshes["skirt"]
    # All its own points, and where it is free as many more between them as its folds ask for.
    assert (np.abs(g.drawn[:len(m.points)] - m.points).max() < 1e-6) and len(g.drawn_faces) > len(m.face_sizes) and skirt.node.shape.constant.uvs is not None
    edge = np.linalg.norm(g.drawn[g.drawn_faces] - np.roll(g.drawn[g.drawn_faces], 1, 1), axis=2)
    assert edge.max() < 2 * np.sqrt(g.area / len(g.faces) * 4 / 3**.5)
    # Each of its points stands over three of the cloth's where it was, in the place that the solver works out (worn.cpp).
    N = np.zeros_like(g.points)
    for k in range(3):
        np.add.at(N, g.faces[:, k], np.cross(g.points[g.faces[:, 1]] - g.points[g.faces[:, 0]], g.points[g.faces[:, 2]] - g.points[g.faces[:, 0]]))
    N /= np.linalg.norm(N, axis=1, keepdims=True)
    w = np.concatenate([1 - g.over[:, :2].sum(1, keepdims=True), g.over[:, :2]], 1)
    at = (w[..., None] * (g.points + 0)[g.on]).sum(1) + g.over[:, 2:] * (w[..., None] * N[g.on]).sum(1)
    assert np.abs(at - g.drawn).max() < 1e-3


def test_its_flat_form_is_as_large_as_it_was_made():
    f, _ = dancer()
    g = f._clothes["skirt"].cloth
    a, b = g.flat[:, 1] - g.flat[:, 0], g.flat[:, 2] - g.flat[:, 0]
    assert np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]).sum() / 2 == pytest.approx(g.area, rel=.02)


def test_what_it_meets_gives_way_to_it_and_not_it_to_that():
    plain, _ = plain_dancer()
    got = garments._met(plain.file, "skirt", .03)  # as a body: shut at both ends, and a little wider than what is worn over it
    P0, F0, _ = garments._shut(got[0]["points"], got[0]["corners"].reshape(-1, 3).astype(int), np.zeros((len(got[0]["points"]), 1)))
    A = {"points": P0, "corners": F0, "normals": P0}
    turn = np.linspace(0, 2 * np.pi, 200)
    wall = np.stack([.19 * np.cos(turn), .19 * np.sin(turn), np.full(200, .7)], 1)  # .22 is the body's width there
    front = np.array([(0, -.6, .7), (0, 0, .3)])  # and places far from it
    new = garments._given_way((A, {}), np.concatenate([wall * (1.07, 1.07, 1), front]))[0]
    assert not garments._inside(new["points"], F0, wall * (1.07, 1.07, 1)).any() and garments._inside(P0, F0, wall * (1.07, 1.07, 1)).all()
    far = np.linalg.norm(new["points"] - P0, axis=1)
    assert .015 < far.max() < .03 and (far[np.abs(P0[:, 2] - .7) > .2] == 0).all()
    assert garments._given_way((A, {}), front)[0] is A


def test_what_is_said_of_its_clothes():
    said = lambda cloth, card=(): garments.said_of(cloth, type("Card", (), {"data": {"cloth": dict(card)}, "clear": (), "inside": ()}), ["figure", "GEO-scarf"], "girl")  # noqa: E731
    gown = {"gown": {"mesh": "figure", "part": "gown", "of": "wool"}}
    assert said(None) == {} and said(None, gown) == gown and said(False, gown) == {}
    assert said("silk", gown)["gown"]["of"] == "silk" and said("silk") == {"skirt": {"of": "silk"}}
    assert said({"scarf": "wool"}, gown) == gown | {"scarf": {"mesh": "GEO-scarf", "of": "wool"}} and said({"gown": False}, gown) == {}
    assert said({"gown": {"touches": 3}}, gown)["gown"] == gown["gown"] | {"touches": 3}
    with pytest.raises(KeyError, match="it wears no 'hat': there are gown, figure, GEO-scarf"):
        said({"hat": "silk"}, gown)
    with pytest.raises(TypeError, match="'colour' is nothing that is said of a garment"):
        said({"gown": {"colour": 1}}, gown)


def test_none_is_worked_out_where_nothing_is_said():
    f, skirt = dancer(None)
    assert skirt.node.shape is None and not f._clothes
    assert bakes.made is False


def test_it_meets_what_its_figure_is_told_to_sit_on():
    f, _ = dancer()
    s, stool = P.Scene(fps=24), P.Cylinder(radius=.2, height=.45).move_to((0, .3, .225))
    s.add(stool, f)
    s.play(P.Act(f, {1.0: {"hips": {"at": stool}}}))
    got = Package(s)
    k = [i for i, n in enumerate(got.nodes) if n.KindType() == fb.NodeKind.Surface]
    met = [r.Node() for r in got.reads(got.of("Bake")[1]) if isinstance(r, fb.BakeBody)]
    assert len(met) == 6 and set(met) <= set(k)


def plain_dancer(skirt=None, change=None, **more):
    """The dancer as its record has it, for a test that says something of its meshes that a script can't."""
    from palladion.figures.figure import Figure
    from palladion.figures.made import Made

    skirt = skirt or cone(.45, .95, .30, .14)
    skirt.node.key = "skirt"
    more = {"shapes": None} | more
    skin = P.Skin(skirt, along=("hips",), weights=np.ones((len(skirt.node.mesh[0]) // 3, 1)), shapes=more.pop("shapes"))
    made = Made("dancer", BONES, None, skin, **({"body": {"hips": "hips", "leg": "leg.*", "shin": "shin.*", "foot": "foot.*"}} | more))
    m = made.skins.meshes["skirt"]
    if change:
        change(made, m)
        made.key = (*made.key, np.random.default_rng().integers(1 << 60))
    return Figure(made), skirt


def thick(made, m):
    m.meta = m.meta | {"stages": [*m.meta["stages"], dict(kind="solidify", thickness=.012, least=1.0, offset=-1, even=False, rim=True)]}
    m.thick = np.ones(m.n)


def test_what_it_meets_goes_by_what_it_is():
    plain, _ = plain_dancer()
    K, there = plain.file.skins, {}
    got = [garments._hidden(K, there, "cloth: coat", garments._met(plain.file, "skirt", s)) for s in (.05, .03, .05)]
    assert got[0] == got[2] != got[1] and len(K.unseen[got[0]].points) < len(K.unseen[got[1]].points)


def test_a_hand_is_looked_for_in_meshes_that_are_thick_or_partly_hidden():
    def change(made, m):
        thick(made, m)
        m.meta["stages"].append(dict(kind="mask"))
        m.hidden = m.points[:, 2] > .94

    plain, _ = plain_dancer(change=change)
    m = plain.file.skins.meshes["skirt"]
    assert len(plain.file.skins.points("skirt", plain.state(), "cage")[0]) != m.n
    assert garments._mitten(plain, "foot.L", ["skirt"], .02) is None and garments._mitten(plain, "hips", ["skirt"], .02) is not None


def test_a_thickness_is_drawn_and_not_worked_out():
    flat = P.Figure(plain_dancer()[0], cloth={"skirt": "cotton"})._clothes["skirt"].cloth
    g = P.Figure(plain_dancer(change=thick)[0], cloth={"skirt": "cotton"})._clothes["skirt"].cloth
    assert len(g.points) == len(flat.points) and g.area == pytest.approx(flat.area)
    E, _, count = edges_of(g.drawn_faces, len(g.drawn))
    assert (count == 2).mean() > .98  # shut all round, but for the picture's border
    assert garments._area(g.drawn, g.drawn_faces) == pytest.approx(2 * flat.area, rel=.05)
    assert g.over[:, 2].min() == pytest.approx(-.012, abs=.004) and len(g.uv) == len(g.drawn_faces)


def test_its_picture_and_its_keys_are_the_garments():
    def change(made, m):
        made.looks["skirt"] |= dict(low=[0, 0], tiles=[2, 1])
        m.slot = np.ones_like(m.slot)

    plain, _ = plain_dancer(change=change, shapes={"wide": lambda p: p * (1.2, 1.2, 1)}, own={"wide": ["key:wide 1"]})
    f = P.Figure(plain, cloth={"skirt": "cotton"})
    K, w = plain.file.skins, f._clothes["skirt"]
    assert w.cloth.uv[..., 0].max() == pytest.approx(.5) and w.cloth.uv[..., 1].max() == pytest.approx(1)
    S = plain.state({"wide": .7})
    assert K.mesh(w.guide[0]).of == "skirt"
    assert [np.allclose(a, b) for a, b in zip(K.key_values(K.mesh(w.guide[0]), S), K.key_values(K.mesh("skirt"), S), strict=True)] == [True] and K.key_values(K.mesh("skirt"), S)[0][0] == pytest.approx(.7)


def test_one_that_is_shaded_flat_is_one_sheet_all_the_same():
    s = cone(.45, .95, .30, .14)
    v, f = s.node.mesh[0].reshape(-1, 3), s.node.mesh[1].reshape(-1, 3)
    g = P.Figure(plain_dancer(P.Mesh(v, f))[0], cloth={"skirt": "cotton"})._clothes["skirt"].cloth
    E, of, count = edges_of(g.faces, len(g.points))
    assert len(np.unique(garments.pieces(g.faces, of, count != 2))) == 1
    rims = g.points[E[count == 1]][..., 2]
    assert (((rims > .94) | (rims < .46)).all())
    assert garments._area(g.drawn, g.drawn_faces) == pytest.approx(g.area, rel=.02)  # none of it is taken for a crumb


def test_two_garments_of_one_skin_and_no_body_under_them():
    a, b, c = cone(.45, .95, .30, .14), cone(1.2, 1.35, .09, .08), cone(.95, 1.2, .14, .10)
    points, faces, parts = [], [], []
    for k, s in enumerate((a, b, c)):
        v, f = s.node.mesh[0].reshape(-1, 3), s.node.mesh[1].reshape(-1, 3)
        faces.append(f + sum(map(len, points))), points.append(v), parts.append(np.full(len(f), k))
    whole = P.Mesh(np.concatenate(points), np.concatenate(faces), normals="smooth")

    def change(made, m):
        made.skins.meshes["figure"] = made.skins.meshes.pop("skirt")
        made.looks["figure"] = made.looks["skirt"]
        made.worn.clear()
        m.name = m.of = "figure"
        m.meta = m.meta | {"parts": ["gown", "scarf", "rest"]}
        m.part = np.concatenate(parts)

    plain, _ = plain_dancer(whole, change)
    plain.card.data["cloth"] = {"gown": {"mesh": "figure", "part": "gown"}, "scarf": {"mesh": "figure", "part": "scarf", "of": "wool"}}
    f = P.Figure(plain)
    gown, scarf = (f._clothes[n] for n in ("gown", "scarf"))
    assert any(n.startswith(garments.LEGS) for n, *_ in gown.meets) and not any(n.startswith(garments.LEGS) for n, *_ in scarf.meets)
    drawn = next(s for s in f._drawn if s.key == "figure")
    left = plain.file.skins.meshes["figure"].part[gown.keep & scarf.keep]
    assert (left == 2).sum() == (np.concatenate(parts) == 2).sum() and (left == 1).sum() < .5 * (np.concatenate(parts) == 1).sum()
    from palladion.figures.stage import _cut_out

    assert drawn.bent.mesh == _cut_out(plain.file, "figure", gown.keep & scarf.keep)


def test_a_part_is_sewn_neither_to_a_shoe_nor_to_other_cloth():
    """One skin of a bodice, a belt that is cloth, a gown that is cloth, and a shoe that a leg leads, each beginning where the last one ends."""
    whole = cone(.05, 1.35, .30, .05, m=78)
    high = whole.node.mesh[0].reshape(-1, 3)[whole.node.mesh[1].reshape(-1, 3), 2].mean(1)

    def change(made, m):
        made.skins.meshes["figure"] = made.skins.meshes.pop("skirt")
        made.looks["figure"] = made.looks["skirt"]
        made.worn.clear()
        m.name = m.of = "figure"
        m.meta = m.meta | {"parts": ["shoe", "gown", "belt", "bodice"], "groups": [*m.meta["groups"], "shin.L"]}
        m.part = np.digitize(high, (.2, .95, 1.1))
        m.weight_group = np.where(m.points[m.weight_point][:, 2] < .21, len(m.meta["groups"]) - 1, m.weight_group)

    plain, _ = plain_dancer(whole, change)
    sewn = {}
    for says in (("gown",), ("gown", "belt")):
        plain.card.data["cloth"] = {n: {"mesh": "figure", "part": n} for n in says}
        g = P.Figure(plain)._clothes["gown"].cloth
        z = g.points[g.held[g.far == 0]][:, 2]
        sewn[says] = z
        assert (z > .5).all()
    assert (np.abs(sewn[("gown",)] - .95) < .01).sum() > 20 > (np.abs(sewn[("gown", "belt")] - .95) < .01).sum()


def test_a_scrap_that_nothing_holds_goes_with_its_bones():
    skirt, scrap = cone(.45, .95, .30, .14), cone(.5, .6, .02, .02, n=8, m=4)
    P0, F0 = skirt.node.mesh[0].reshape(-1, 3), skirt.node.mesh[1].reshape(-1, 3).astype(int)
    P1, F1 = scrap.node.mesh[0].reshape(-1, 3), scrap.node.mesh[1].reshape(-1, 3).astype(int)
    P, F = np.concatenate([P0, P1 + (.6, 0, 0)]), np.concatenate([F0, F1 + len(P0)])
    top = np.flatnonzero(P0[:, 2] > .949)
    waist = np.stack([top[:-1], top[1:]], 1)
    waist = waist[np.linalg.norm(P[waist[:, 0]] - P[waist[:, 1]], axis=1) < .05]
    g = garments.garment(P, F, F[:0], np.zeros((len(F), 3, 2)), .02, None, waist)
    far = np.full(len(g.points), np.inf)
    far[g.held] = g.far
    side = g.points[:, 0] > .4
    assert side.sum() > 10 and (far[side] == 0).all() and np.isinf(far[~side]).sum() > .5 * (~side).sum()


def test_holds_that_would_tear_it_let_go():
    """Of a strip whose right half its guide leads 5 cm down those are left that there is cloth enough between."""
    i, j = (k.ravel() for k in np.meshgrid(np.arange(40), np.arange(10), indexing="ij"))
    points = np.array([(.01 * x, .01 * y, 0) for x in range(41) for y in range(11)])
    faces = np.concatenate([np.stack([11 * i + j, 11 * i + 11 + j, 11 * i + 12 + j], 1), np.stack([11 * i + j, 11 * i + 12 + j, 11 * i + 1 + j], 1)])
    held, right = np.arange(len(points)), points[:, 0] > .205
    n = np.zeros((len(points), 3))
    g = garments.Garment(points, faces, n, held, held[:, None].repeat(3, 1), n, np.zeros(len(points)), None, .04, None, None, None, None, None)
    assert len(garments.let_go(g, points * (1.1, 1, 1)).held) == len(points)
    places = points - np.where(right, .05, 0)[:, None] * (0, 1, 0)
    left = garments.let_go(g, places)
    assert .75 * len(points) < len(left.held) < len(points)
    a, b = left.held[~right[left.held]], left.held[right[left.held]]
    way = np.linalg.norm(points[a][:, None] - points[b][None], axis=2)
    assert (np.linalg.norm(places[a][:, None] - places[b][None], axis=2)[way < .04] < 1.5 * way[way < .04]).all()


def test_a_copy_wears_its_own():
    f, skirt = dancer()
    g = f.copy().shift((2, 0, 0))
    of = lambda who: next(n for n in who.node.children if n.__dict__.get("cloth") is not None).cloth  # noqa: E731
    for who in (f, g):
        assert all(p.held_to.parent is who.node for p in of(who).pins) and len(of(who).pins) == 1
        assert all(t.parent is not None for t in of(who).touches)
    s = P.Scene(fps=24)
    s.add(g)
    s.wait(1)
    assert Package(s).count("Bake") == 1


@pytest.mark.parametrize("says, what", [({"spacing": -.01}, "spacing"), ({"spacing": 0}, "spacing"), ({"spacing": 1e-7}, "two million"), ({"hem": -1}, "hem"), ({"inertia": 2}, "inertia")])
def test_numbers_that_are_none_are_refused(says, what):
    with pytest.raises(Exception, match=what):
        dancer(says)
