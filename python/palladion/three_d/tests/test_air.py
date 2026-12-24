"""Light and mist in the air: what an author says of them, and what the package then holds."""

import math

import pytest

import palladion as P
from palladion.core import Density
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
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
    (lambda: P.Haze(opacity=2), "opacity")])
def test_what_cannot_be_is_refused_by_name(wrong, says):
    with pytest.raises(DiagnosticError, match=says):
        wrong()


def halo_of(solid) -> Density:
    return next(n for n in solid.node.children if isinstance(n, Density))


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


def test_a_glow_comes_changes_and_goes():
    ball = P.Sphere(radius=.5)
    packed(ball, play=(ball.animate.set_glow(), ball.animate.set_glow(strength=2, size=1), ball.animate.scale(2),
                       P.FadeIn(P.Sphere((1, 1, 1), glow=P.Glow(white=.5))), ball.animate.set_glow(False)))


def test_what_has_no_glow_yet_says_so():
    with pytest.raises(NotImplementedError, match="P.Halo"):
        P.Curve3D([(0, 0, 0), (1, 1, 1), (2, 0, 0)]).set_glow()
    with pytest.raises(NotImplementedError, match="2D"):
        P.Sphere().set_shadow()
