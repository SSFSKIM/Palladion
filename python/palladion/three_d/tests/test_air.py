"""Light and mist in the air: what an author says of them, and what the package then holds."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.core import Density, Group
from palladion.core.nodes import CloudLook
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import is_live, quaternion_matrix
from palladion.theme.colors import srgb_to_linear
from palladion.three_d.clouds import KINDS, named

BACKGROUND = "#203040"


def packed(*things, play=()) -> list[dict]:
    """What the package says of each Density, in node order."""
    s = P.Scene(background=BACKGROUND)
    s.add(*things)
    for a in play:
        s.play(a)
    s.wait(.1)
    package = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir)
    out = []
    for k in range(package.Composition().NodesLength()):
        n = package.Composition().Nodes(k)
        if n.KindType() != fb.NodeKind.Density:
            continue
        d = fb.Density()
        d.Init(n.Kind().Bytes, n.Kind().Pos)
        said = {"kind": d.Kind(), "covers": d.Covers(), "core": d.Core(), "height": d.Height(), "domain": n.Domain()}
        if w := d.Cloud():
            seed, box = w.Seed(), d.Low()
            table = fb.Table()
            of = package.Composition().Nodes(w.Table()).Kind()
            table.Init(of.Bytes, of.Pos)
            names = [table.Columns(j).Name().decode() for j in range(table.ColumnsLength())]
            taken = {name: getattr(w, name.capitalize())() for name in CloudLook.COLUMNS}
            assert taken == {name: names.index(name) if name in names else 0xFFFFFFFF for name in taken}
            said["cloud"] = {"rows": table.Rows(), "columns": names, "heads": w.HeadsWide(), "edge": w.Edge(), "thick": w.Thick(), "base": w.Base(), "wind": w.Wind(),
                             "seed": (seed.X(), seed.Y(), seed.Z()), "detail": d.Detail(), "box": box and ((box.X(), box.Y(), box.Z()), (d.High().X(), d.High().Y(), d.High().Z()))}
        for j in range(n.PropertiesLength()):
            p = n.Properties(j)
            if p.ValueType() == fb.Value.Constant:
                c = fb.Constant()
                c.Init(p.Value().Bytes, p.Value().Pos)
                said[p.Id()] = [c.Values(i) for i in range(c.ValuesLength())]
            else:
                said[p.Id()] = "follows"
        out.append(said)
    return out


def linear(color) -> list:
    return pytest.approx(srgb_to_linear(P.ManimColor(color)))


def test_a_halo_is_a_place_a_radius_a_colour_and_a_strength():
    halo = P.Halo((1, 2, 3), 1.5, "#ffd9a0", strength=2, lamp=.2)
    assert halo.strength == 2 and tuple(halo.get_center()) == (1, 2, 3) and halo.width == pytest.approx(3)
    halo.shift(P.OUT).scale(2)
    halo.strength = .5
    (got,) = packed(halo)
    assert (got["kind"], got["covers"], got["core"]) == (fb.DensityKind.Halo, False, .2)
    assert got["domain"] == fb.RadiometricDomain.Inherit
    assert got[fb.PropertyId.Strength] == [.5] and got[fb.PropertyId.Scale] == [3, 3, 3]
    assert got[fb.PropertyId.Translation] == [1, 2, 4] and got[fb.PropertyId.LightColor] == linear("#ffd9a0")
    (shown,) = packed(P.Halo(unlit=True))
    assert shown["domain"] == fb.RadiometricDomain.DisplayReferred


def test_a_haze_is_said_by_how_far_one_sees():
    far, low = packed(P.Haze(half_at=20), P.Haze(half_at=5, color=P.RED, floor=.5, height=2))
    # Half of a thing is gone where its light is times 2^-1; and with no colour said it is the background's, as that is shown.
    assert far[fb.PropertyId.Strength] == pytest.approx([math.log(2) / 20]) and far["covers"] and far["height"] == 0
    assert far[fb.PropertyId.LightColor] == linear(BACKGROUND) and far["domain"] == fb.RadiometricDomain.DisplayReferred
    assert low[fb.PropertyId.LightColor] == linear(P.RED) and low["domain"] == fb.RadiometricDomain.Inherit
    assert low["height"] == 2 and low[fb.PropertyId.Translation] == [0, 0, .5]
    haze = P.Haze(20)
    haze.half_at = 8
    assert haze.half_at == pytest.approx(8)
    (painted,) = packed(haze.set_color(P.BLUE))
    assert painted[fb.PropertyId.LightColor] == linear(P.BLUE)


def test_they_are_animated_and_follow_values_as_solids_do():
    halo, haze, t = P.Halo(), P.Haze(), P.ValueTracker(1)
    packed(halo, haze, play=(P.AnimationGroup(halo.animate.set(strength=2).shift(P.UP), haze.animate.set(half_at=5)),
                             halo.animate.set_color(P.RED), P.FadeOut(haze)))
    (follows,) = packed(P.Halo(P.ORIGIN, t.get_value(), strength=2 * t.get_value()), play=(t.animate.set_value(3),))
    assert follows[fb.PropertyId.Strength] == follows[fb.PropertyId.Scale] == "follows"


@pytest.mark.parametrize("wrong, says", [
    (lambda: P.Halo(radius=0), "radius"), (lambda: P.Halo(strength=-1), "strength"), (lambda: P.Halo(lamp=0), "lamp"),
    (lambda: P.Haze(half_at=0), "half_at"), (lambda: P.Haze(height=0), "height"), (lambda: P.Haze(floor=1), "height="),
    (lambda: P.Haze(opacity=2), "opacity"), (lambda: P.LightCone(P.ORIGIN, P.UP, lamp=2), "lamp"),
    (lambda: P.LightShaft([(0, 0, 0), (0, 1, 0), (0, 1, 1), (0, 0, 1)], P.UP), "along the window"),
    (lambda: P.LightShaft([(0, 0, 0), (0, 1, 1), (0, 1, 0), (0, 0, 1)], P.RIGHT), "rectangle"),
    (lambda: P.LightShaft(3, P.RIGHT), "four corners")])
def test_what_cannot_be_is_refused_by_name(wrong, says):
    with pytest.raises(DiagnosticError, match=says):
        wrong()


def ends(light) -> np.ndarray:
    """Where the light's own places (0, 0, 0), (1, 0, 0), (0, 1, 0) and (0, 0, 1) are, as the engine puts them."""
    n = light.node
    K = np.eye(3)
    K[0, 1], K[0, 2], K[1, 2] = n.skew
    own = np.array([(0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1)], float) * n.scale
    return own @ (quaternion_matrix(n.rotation) @ K).T + n.translation


def test_a_cone_runs_from_the_lamp_to_where_it_ends():
    cone = P.LightCone((1, 2, 5), (1, 0, 0), 2, "#ffd9a0", strength=.7)
    at = ends(cone)
    assert np.allclose(at[0], (1, 2, 5)) and np.allclose(at[3], (1, 0, 0)) and np.linalg.norm(at[1] - at[0]) == pytest.approx(2)
    (got,) = packed(cone.shift(P.OUT), play=(cone.animate.set(strength=0),))
    assert (got["kind"], got["covers"], got["core"]) == (fb.DensityKind.Cone, False, .05)
    (beam,) = packed(P.LightCone(P.ORIGIN, P.UP, .1, lamp=1))
    assert beam["core"] == 1


def test_a_shaft_leans_from_its_window_as_the_light_falls():
    corners = [(0, 0, 1), (0, 2, 1), (0, 2, 4), (0, 0, 4)]  # in a wall that faces x
    for window in (corners, P.Box(.02, 2, 3).move_to((0, 1, 2.5))):
        shaft = P.LightShaft(window, direction=(1, 0, -1), length=5)
        at = ends(shaft)
        assert np.allclose(at[0], (0, 1, 2.5)) and np.allclose(at[3], at[0] + 5 / math.sqrt(2) * np.array((1, 0, -1)))
        assert sorted(np.linalg.norm(at[k] - at[0]) for k in (1, 2)) == pytest.approx([1, 1.5]) and abs(at[1:3, 0]).max() < 1e-9
        assert np.allclose(ends(P.LightShaft(window, direction=(-1, 0, -1), length=5))[3], at[0] + 5 / math.sqrt(2) * np.array((-1, 0, -1)))
    hour = P.ValueTracker(0)
    (got,) = packed(P.LightShaft(corners, direction=(1, hour.get_value(), -1)), play=(hour.animate.set_value(1),))
    assert got["kind"] == fb.DensityKind.Shaft and got[fb.PropertyId.Skew] == "follows"


def halo_of(solid) -> Density:
    return next(n for n in solid.node.children if isinstance(n, Density))


def test_a_cloud_is_a_kind_a_place_and_a_width():
    cloud = P.Cloud("storm", at=(1, 2, 3), width=8, seed=7, wind=P.UP, density=.5, age=.75)
    assert (cloud.density, cloud.age) == (.5, .75)
    cloud.shift(P.OUT).scale(2, about_point=(1, 2, 4))
    (got, fair) = packed(cloud, P.Cloud(height=3, detail=1))
    assert (got["kind"], got["covers"]) == (fb.DensityKind.Cloud, True)
    assert got[fb.PropertyId.Scale] == [16, 16, 16] and got[fb.PropertyId.Translation] == [1, 2, 4] and (got[fb.PropertyId.Strength], got[fb.PropertyId.Age]) == ([.5], [.75])
    storm, heap = got["cloud"], fair["cloud"]
    assert (storm["base"], storm["thick"], storm["wind"], storm["detail"], storm["box"]) == (True, 1000, pytest.approx(math.pi / 2), .5, None)
    assert set(CloudLook.COLUMNS) - set(storm["columns"]) == {"came"} and "streaks" not in heap["columns"], "a column that says nothing is left out"
    assert (heap["thick"], heap["heads"], heap["edge"], heap["detail"]) == (280, .15, pytest.approx(.009), 1) and fair[fb.PropertyId.Scale] == [6, 6, 6]
    box = P.Cloud(at=(0, 0, 2), width=4, height=2)
    assert tuple(box.get_center()) == pytest.approx((0, 0, 3)) and box.width == pytest.approx(4)
    (grows,) = packed(tower := P.Cloud("congestus", age=0), play=(tower.animate.set(age=1.5),))
    assert grows["cloud"]["thick"] == 600
    same, other = P.Cloud("towering").node, P.Cloud("towering", seed=2).node
    assert same.cloud == tower.node.cloud and (same.table.columns[0].values == tower.node.table.columns[0].values).all()
    assert other.cloud.seed != same.cloud.seed


def test_a_sky_of_clouds_hides_as_much_as_it_says_and_leaves_blue_between():
    for cover in (.08, .3, .5, .8):
        for seed in (1, 5):
            sky = P.Clouds(cover, at=(500, 0, 900), width=1200, seed=seed)
            at, wide = np.array([c.node.translation for c in sky]), np.array([c.node.scale[0] for c in sky])
            far = np.hypot(at[:, 0] - 500, at[:, 1])
            assert (at[:, 2] == 900).all() and (np.diff((far > 7 * 1200 + 1e-6).astype(int)) >= 0).all(), "the rows round it come last"
            rows, at, wide = far > 7 * 1200 + 1e-6, at[far <= 7 * 1200 + 1e-6], wide[far <= 7 * 1200 + 1e-6]
            assert rows.sum() == int(150 * cover) + 6 and far.max() < 4.1 * 7 * 1200
            assert wide[0] == 1200 == wide.max() and (cover > .3 or np.median(wide) < 720), "few are large"
            g = np.stack(np.meshgrid(*[np.linspace(-1, 1, 160)] * 2), -1).reshape(-1, 2)
            g = g[np.hypot(*g.T) < 1] * 8400 + (500, 0)
            hidden = (np.hypot(*(g[:, None] - at[None, :, :2]).transpose(2, 0, 1)) < .387 * wide).any(1).mean()  # a heap hides about .47 of its square
            assert hidden == pytest.approx(cover, rel=.15), (cover, seed)
    made = [c.node.table for c in P.Clouds(.3)]
    assert len({t.columns[0].values.tobytes() for t in made}) <= 22 + 6 < len(made), "so many shapes, each used again"
    with pytest.raises(DiagnosticError, match="takes about 2216 clouds, and 1350 is the most"):
        P.Clouds(.5, reach=30000)
    assert 1200 < len(list(P.Clouds(.8, reach=15700))) < 1.03 * 1350, "the rows beyond and the small ones between are counted"
    assert [c.node.translation for c in P.Clouds(seed=3)] != [c.node.translation for c in P.Clouds(seed=4)]
    with pytest.raises(DiagnosticError, match="share of the sky"):
        P.Clouds(cover=2)


def test_a_cloud_alone_is_lit_and_finished_as_a_solid_is():
    from palladion.core.tests.test_default_lights import lamps

    def of(*things) -> tuple:
        s = P.Scene()
        s.add(*things)
        s.wait(.1)
        s.to_wire()
        return [n.Key() for n in lamps(s)], s.core.finish is not None

    assert of(P.Cloud()) == of(P.Sphere()) and of(P.Cloud())[0]
    assert of(P.Haze(half_at=9)) == of() == ([], False)
    # Nor does one in a group that shows its own colours.
    s = P.Scene()
    s.core.add(Group(P.Cloud().node, domain="display"))
    s.wait(.1)
    s.to_wire()
    assert not lamps(s) and s.core.finish is None


def test_a_heap_stands_on_its_base_and_a_tower_is_as_high_as_it_says():
    for kind, (_, high, _, _) in KINDS.items():
        for seed in range(6):
            c = named(kind, high, seed, (1.0, 0.0))
            low, top = c.box()
            assert low[2] == 0 and top[2] == pytest.approx(high, rel=.12), (kind, seed)
            assert kind == "cumulonimbus" or .75 < (top - low)[:2].max() < 1.45, (kind, seed)
            births = c.columns()["life"]
            assert (births[:, 0] < 1).all() and (births[:, 2] >= 1).all() and (np.diff(births[:, 2:]) > 0).all(), "at 1 it is as it is made"


def plume(c):
    for k in range(40):
        c.puff((.004 * k * k, c.lot(-.02, .02) * k, .12 * k), .2 + .03 * k, torn=k / 50)


def test_a_cloud_of_ones_own_is_a_function_that_places_puffs():
    smoke, wide = P.Cloud(plume, at=(0, 0, 2), color="#555555"), P.Cloud(plume, width=20)
    assert smoke.get_center()[2] == pytest.approx(2 + (.12 * 39 + .2 + .03 * 39 - .2) / 2) and wide.width == pytest.approx(20)
    size = wide.width / smoke.width
    (got, large) = packed(smoke, wide)
    look, same = got["cloud"], large["cloud"]
    assert look == same and large[fb.PropertyId.Scale] == [pytest.approx(size)] * 3, "it is as large as it is scaled"
    assert look["heads"] == pytest.approx(.1 * smoke.width) and look["thick"] == pytest.approx(1000 / smoke.width) and not look["base"]
    assert look["rows"] == 40 and set(look["columns"]) == {"place", "radius", "torn", "life", "rises"}

    def heap(c):
        c.heads, c.base = .2, True
        c.turret((0, 0, 0), 1, 3)

    stack = P.Cloud(heap)
    assert stack.node.cloud.base and stack.get_center()[2] == pytest.approx(1.5, abs=.2)
    twin = stack.copy()
    assert twin.node.cloud == stack.node.cloud and len(packed(stack, twin)) == 2


def test_a_cloud_of_rows_is_what_particles_carry():
    moments = np.linspace(0, 1, 5)[:, None, None] * (4., 0, 0) + np.arange(6)[None, :, None] * (0, 1., 0)
    drift = P.Cloud(P.Rows.from_samples(24, {"place": moments}, radius=np.full(6, .5)))
    assert drift.width == pytest.approx(5) and tuple(drift.get_center()) == pytest.approx((2, 2.5, 0))
    rising = P.Cloud(P.Rows(30, place=lambda r: (.1 * r.number, 0, P.time()), radius=lambda r: .2 + .01 * r.number), width=4)
    (got, by) = packed(drift, rising)
    assert got["cloud"]["box"][0][0] < -.5 and got["cloud"]["box"][1][0] > 4.5, "where all of it ever is"
    assert by["cloud"]["box"] is None and by["cloud"]["heads"] == pytest.approx(.4)
    with pytest.raises(TypeError, match="no one place or size"):
        rising.get_center()


def _box_of(samples: dict, **more) -> np.ndarray:
    (got,) = packed(P.Cloud(P.Rows.from_samples(4, samples, **more)))
    return np.array(got["cloud"]["box"])


def test_a_cloud_of_samples_is_in_its_box_between_them_too():
    still = np.zeros((3, 2, 3))
    low, high = _box_of(dict(place=still, radius=np.ones((3, 2)), flat=np.full((3, 2), 4.)))
    assert high[2] >= 4 and low[2] <= -4 and high[0] < 2, "as high as its balls are, and no wider"
    # There and back between two samples: what its speeds say, a quarter of a second at 40 a second out and in, comes 2.5 far.
    fast = np.zeros((2, 1, 3))
    fast[0, 0, 0], fast[1, 0, 0] = 40, -40
    low, high = _box_of(dict(place=np.zeros((2, 1, 3)), velocity=fast), radius=[.5])
    assert high[0] >= 2.5 + .5 and high[1] < 2
    # Half way from low and flat to wide and high it is neither: 5.5 wide and 5.5 times as high.
    low, high = _box_of(dict(place=np.zeros((2, 1, 3)), radius=np.array([[1.], [10.]]), flat=np.array([[10.], [1.]])))
    assert high[2] >= 5.5 ** 2 and low[2] <= -5.5 ** 2 and 10 < high[0] < 20
    # Nobody there at first, then one, which grows.
    there, places, sizes = np.array([[0, 0], [1, 0], [1, 1]], bool), np.zeros((3, 2, 3)), np.array([[9, 9], [1, 9], [1, 2.]])
    places[0], places[2, 1] = 50, (7, 0, 0)
    low, high = _box_of(dict(place=places, radius=sizes), there=there)
    assert -3 < low[0] <= -1 and 9 <= high[0] < 11, "where nobody is doesn't count"



@pytest.mark.parametrize("wrong, says", [
    (lambda: P.Cloud("cirrus"), "'cumulus', the heap of a fine day, 'congestus'.*'cumulonimbus'"),
    (lambda: P.Cloud(width=0), "width"),
    (lambda: P.Cloud(width=10, height=.1), "twentieth"),
    (lambda: P.Cloud(height=P.ValueTracker(1)), "height"),
    (lambda: P.Cloud(seed=1.5), "whole number"),
    (lambda: P.Cloud(wind=P.OUT), "wind"),
    (lambda: P.Cloud(detail=.3), "detail"),
    (lambda: P.Cloud(density=-1), "density"),
    (lambda: P.Cloud(age=-1), "age"),
    (lambda: P.Cloud(7), "a function that builds one"),
    (lambda: P.Cloud(plume, height=3), "as high as its puffs"),
    (lambda: P.Cloud(lambda c: None), "placed no puffs"),
    (lambda: P.Cloud(lambda c: c.puff((0, 0, 0), -1)), "not above 0"),
    (lambda: P.Cloud(lambda c: (c.puff((0, 0, 0), 1), setattr(c, "heads", -1))), "heads"),
    (lambda: P.Cloud(P.Rows(place=[[0, 0, 0]])), "no 'radius'"),
    (lambda: P.Cloud(P.Rows.from_samples(4, {"place": np.zeros((2, 3, 3))}, radius=[1, 1, 1], there=np.zeros((2, 3), bool))), "ever there"),
    (lambda: P.Cloud(P.Rows(place=[[0, 0, 0]], radius=[[1, 2, 3]])), "one number a row"),
    (lambda: P.Cloud(P.Rows(place=[[0, 0, 0]], radius=[1]), width=3), "Scale it instead"),
    (lambda: P.Cloud(P.Rows(3, place=lambda r: (r.number, 0, 0), radius=lambda r: 1)), "about how wide"),
])
def test_a_cloud_that_cannot_be_is_refused_by_name(wrong, says):
    with pytest.raises((DiagnosticError, ValueError, TypeError), match=says):
        wrong()


def test_a_solid_glows_round_its_own_size():
    ball, box = P.Sphere(radius=.5, color=P.BLUE, glow=True), P.Box(1, 2, 4, glow=P.Glow(color=P.RED, size=.3, strength=2))
    a, b = packed(ball, box)
    assert a["kind"] == b["kind"] == fb.DensityKind.Halo
    assert b[fb.PropertyId.LightColor] == linear(P.RED) and a[fb.PropertyId.LightColor] == "follows"  # the ball's own
    assert ball.width == pytest.approx(1)  # it counts in no size
    halo = halo_of(ball)
    assert halo.parent is ball.node and ball._said_casts["glow"][0][0].size == pytest.approx(1)  # as wide as the ball is
    assert halo_of(ball.copy()) is not halo
    dark = P.Sphere(glow=True).set_glow(False)
    assert not any(isinstance(n, Density) for n in dark.node.children) and not packed(dark)


def test_what_glows_shines_in_its_own_colour_unless_a_picture_gives_it_many():
    plain, painted = P.Sphere(glow=True), P.Sphere(color=P.ImagePaint(np.full((2, 2, 3), 90, np.uint8)), glow=True)
    packed(plain, painted)
    assert any(is_live(v) for v in plain.node.base("emission")) and not any(is_live(v) for v in painted.node.base("emission"))


def test_what_sends_out_light_already_keeps_it():
    bulb = P.Sphere(color=P.BLACK)
    bulb.node.emission = (3, 2, 1)  # as a model's material may
    bulb.set_glow(strength=1)
    packed(bulb.copy().set_glow(strength=2))
    assert [round(float(v), 6) for v in bulb.set_glow(False).node.base("emission")] == [3, 2, 1]


def test_a_glow_comes_changes_and_goes():
    ball = P.Sphere(radius=.5)
    packed(ball, play=(ball.animate.set_glow(), ball.animate.set_glow(strength=2, size=1), ball.animate.scale(2),
                       P.FadeIn(P.Sphere((1, 1, 1), glow=P.Glow(white=.5))), ball.animate.set_glow(False)))


def test_what_has_no_glow_yet_says_so():
    with pytest.raises(NotImplementedError, match="drawn as a line along it"):
        P.Curve3D([(0, 0, 0), (1, 1, 1), (2, 0, 0)]).set_glow()
    with pytest.raises(NotImplementedError, match="2D"):
        P.Sphere().set_shadow()


def test_a_point_of_light_is_one_word_in_space_and_on_a_drawing():
    star = P.PointSource((1, 2, 0), 40, "#cfe0ff")
    assert star.strength == 40 and tuple(star.get_center()) == (1, 2, 0) and star.width == 0
    (got,) = packed(star, play=[star.animate.set(strength=1e6)])
    assert got["kind"] == fb.DensityKind.Point and got[fb.PropertyId.Strength] == [40] and got[fb.PropertyId.LightColor] == linear("#cfe0ff")
    # What stands for it in a flat scene is no part of it that a word reaches.
    (dot,) = star.node.children
    assert dot.casts and star.copy().node.children[0] is not dot
    with pytest.raises(DiagnosticError):
        P.PointSource(strength=-1)


def test_what_is_made_of_several_solids_glows_as_they_do():
    vase, other = (P.SolidOfRevolution(P.Polygon((0, 0, 0), (1, 0, 0), (1, 2, 0), (0, 2, 0)), glow=P.Glow(size=.2)) for _ in range(2))
    arrow = P.Arrow3D().set_glow()
    assert (len(packed(vase)), len(packed(arrow))) == (1, 2)
    packed(other, play=(other.animate.set_glow(strength=2), other.animate.set_glow(False)))
    one, = {p._said_casts["glow"][0][0].size for p in arrow.submobjects}  # one light round shaft and tip
    assert .2 < one < .5
    turned = P.ValueTracker(1.0)
    with pytest.raises(NotImplementedError, match="P.Halo"):
        P.SolidOfRevolution(P.Polygon((0, 0, 0), (1, 0, 0), (1, 2, 0), (0, 2, 0)), angle=turned.get_value()).set_glow()
