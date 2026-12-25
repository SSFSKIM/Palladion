"""Light and mist in the air: what an author says of them, and what the package then holds."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.core import Density
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import is_live, quaternion_matrix
from palladion.theme.colors import srgb_to_linear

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
            said["cloud"] = (w.Kind(), w.Height(), w.Seed(), w.Wind(), d.Detail())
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
    assert got["cloud"] == (fb.CloudKind.Cumulonimbus, 1, 7, pytest.approx(math.pi / 2), .5)
    assert got[fb.PropertyId.Scale] == [16, 16, 16] and got[fb.PropertyId.Translation] == [1, 2, 4] and (got[fb.PropertyId.Strength], got[fb.PropertyId.Age]) == ([.5], [.75])
    assert fair["cloud"] == (fb.CloudKind.Cumulus, .5, 1, 0, 1) and fair[fb.PropertyId.Scale] == [6, 6, 6]
    box = P.Cloud(at=(0, 0, 2), width=4, height=2)
    assert tuple(box.get_center()) == pytest.approx((0, 0, 3)) and box.width == pytest.approx(4)
    (grows,) = packed(tower := P.Cloud("congestus", age=0), play=(tower.animate.set(age=1.5),))
    assert grows["cloud"][0] == fb.CloudKind.Congestus and P.Cloud("towering").node.cloud == tower.node.cloud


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
    with pytest.raises(NotImplementedError, match="P.Halo"):
        P.Curve3D([(0, 0, 0), (1, 1, 1), (2, 0, 0)]).set_glow()
    with pytest.raises(NotImplementedError, match="2D"):
        P.Sphere().set_shadow()
