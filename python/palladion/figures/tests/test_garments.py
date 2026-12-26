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
    reads = got.reads(run)
    pin, = [r for r in reads if isinstance(r, fb.BakePin)]
    met = [r for r in reads if isinstance(r, fb.BakeBody)]
    assert len(met) == 5  # legs and hips, which are the script's own solids
    guide = got.table(fb.Surface, got.nodes[pin.With()].Kind())
    assert guide.SourceType() == fb.SurfaceSource.SkinnedMesh and pin.Points() is not None and pin.Among() is not None and pin.Far() is not None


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


def test_its_flat_form_is_as_large_as_it_was_made_and_it_begins_outside_of_what_it_meets():
    f, _ = dancer()
    g = f._clothes["skirt"].cloth
    a, b = g.flat[:, 1] - g.flat[:, 0], g.flat[:, 2] - g.flat[:, 0]
    assert np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]).sum() / 2 == pytest.approx(g.area, rel=.02)
    assert (np.hypot(*g.points[(g.points[:, 2] > .87) & (g.points[:, 2] < .99)][:, :2].T) > .134).all()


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
