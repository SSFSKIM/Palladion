"""The lights, the looks and what a surface says of them: the names an author writes, and what the package holds."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
import palladion.expr as E
from palladion.core import Camera, Group, Light, Scene, Surface, SurfaceLines
from palladion.core import lighting
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.runner import LOOKS
from palladion.theme.colors import srgb_to_linear


def surface(**kw):
    return Surface(lambda u, v: (u, v, 0.0), **kw)


def package(scene, **kw):
    return fb.ScenePackage.GetRootAs(container.read(scene.to_wire(**kw)).ir)


def written(*nodes, kind=fb.NodeKind.Light, **kw) -> list:
    """The tables of `kind` that a scene of `nodes` holds, each with its node."""
    s = Scene(**kw)
    s.add(*nodes)
    c = package(s).Composition()
    out = []
    for n in (c.Nodes(i) for i in range(c.NodesLength())):
        if n.KindType() == kind:
            t = fb.Light() if kind == fb.NodeKind.Light else fb.Surface()
            t.Init(n.Kind().Bytes, n.Kind().Pos)
            out.append((t, n))
    return out


def constants(node) -> dict:
    out = {}
    for p in (node.Properties(i) for i in range(node.PropertiesLength())):
        if p.ValueType() == fb.Value.Constant:
            c = fb.Constant()
            c.Init(p.Value().Bytes, p.Value().Pos)
            out[p.Id()] = tuple(c.ValuesAsNumpy())
    return out


def test_each_kind_is_written_with_what_it_states():
    sun, panel, sky, fill = (
        Light(angular_size=0.0, casts_shadows=False), Light(kind="rectangle", size=(3, 2), two_sided=True),
        Light(kind="sky", color=(0, 0, 1)), Light(kind="fill", color=(1, 1, 1)))
    panel.power = 1200
    got = written(surface(), sun, panel, sky, fill)
    assert [t.Kind() for t, _ in got] == [fb.LightKind.Directional, fb.LightKind.Rectangle, fb.LightKind.Sky,
                                         fb.LightKind.Fill]
    (a, _), (b, at_b), _, (d, _) = got
    assert (a.AngularSize(), a.CastsShadows()) == (0.0, False)
    assert (b.Width(), b.Height(), b.TwoSided(), b.CastsShadows()) == (3, 2, True, True)
    assert constants(at_b)[fb.PropertyId.Power] == (1200,)
    assert not d.Automatic()


def test_what_is_not_stated_is_not_in_the_wire_and_reads_as_the_schemas_own():
    for kind in ("directional", "environment"):
        (t, _), = written(surface(), Light(kind=kind))
        assert not any(t._tab.Offset(at) for at in range(6, 22, 2))  # no field after the kind
        assert (t.AngularSize(), t.Width(), t.Height(), t.TwoSided(), t.CastsShadows(), t.Automatic(), t.Area()) == (
            0.0093, 0, 0, False, True, False, 0)
    (t, _), = written(surface(), kind=fb.NodeKind.Surface, default_lights=False)
    assert t.Lines() is None and t.CastsShadows()


@pytest.mark.parametrize("kw, what", [
    (dict(kind="lamp"), "'directional', 'environment', 'rectangle', 'sky', 'fill'"),
    (dict(kind="rectangle"), "size="), (dict(kind="rectangle", size=(1, 0)), "above 0"),
    (dict(kind="rectangle", size=3), "size="), (dict(size=(1, 1)), "of a rectangle light"),
    (dict(kind="sky", two_sided=True), "of a rectangle light"), (dict(angular_size=4), "pi radians"),
    (dict(kind="fill", angular_size=0.1), "of a directional light"), (dict(horizon=(1, 1, 1)), "of a sky light"),
    (dict(kind="environment", ground=(1, 1, 1)), "of a sky light"),
    (dict(kind="sky", casts_shadows=False), "of a directional or rectangle light")])
def test_a_light_of_no_such_kind_or_with_anothers_member_is_refused(kw, what):
    with pytest.raises((TypeError, ValueError), match=what):
        Light(**kw)


def test_a_colour_is_taken_as_the_sdk_takes_one_and_plain_numbers_are_linear():
    blue = srgb_to_linear(P.BLUE)
    assert tuple(Light(color=P.BLUE).color) == tuple(Light(color="#58C4DD").color) == pytest.approx(blue)
    lamp = Light(color=(2.0, 0.5, 0.25))
    assert tuple(lamp.color) == (2.0, 0.5, 0.25)
    lamp.color = P.BLUE
    assert tuple(lamp.color) == pytest.approx(blue)
    lamp.color = lamp.color  # what it reads as is linear
    assert tuple(lamp.color) == pytest.approx(blue)
    s = Scene()
    s.timeline = s.beat(1)
    clip = lamp.tween("color", start=P.BLACK, to=P.RED, during=s.timeline)
    assert clip.end == pytest.approx(srgb_to_linear(P.RED)) and clip.start == (0, 0, 0)
    followed = Light()
    followed.follow("color", lambda t: E.where(t > 0.5, P.RED, P.BLUE), during=s.timeline)
    mixed = Light(color=P.interpolate_color(P.BLUE, P.RED, 0.5 + 0 * E.time()))
    start = lighting._Start()
    want = srgb_to_linear(P.interpolate_color(P.BLUE, P.RED, 0.5))
    assert [start.component(mixed, fb.PropertyId.LightColor, k) for k in range(3)] == pytest.approx(want)
    green = followed.clips("color")[0].expr[1]
    for t, color in (0.25, P.BLUE), (0.75, P.RED):
        assert lighting._AtPoint(t, 0.0).at_start(green) == pytest.approx(srgb_to_linear(color)[1])


def test_a_sky_of_one_blue_is_paler_at_the_horizon_and_dim_below_and_follows_it():
    sky = Light(kind="sky", color=(0.1, 0.25, 0.65))
    over, horizon, ground = (np.array(tuple(c)) for c in (sky.color, sky.horizon, sky.ground))
    light = lambda c: c @ (0.2126, 0.7152, 0.0722)
    assert np.ptp(horizon) < np.ptp(over) / 2 and light(horizon) > 1.5 * light(over)
    assert light(ground) < light(over) and ground.max() - ground.min() < np.ptp(over) / 2
    assert horizon.argmax() == ground.argmax() == 2  # blue still
    (_, node), = written(surface(), sky)
    held = constants(node)
    assert held[fb.PropertyId.HorizonColor] == pytest.approx(tuple(horizon))
    assert held[fb.PropertyId.GroundColor] == pytest.approx(tuple(ground))
    sky.color = "#FF8000"
    assert tuple(sky.horizon) != pytest.approx(tuple(horizon))
    sky.horizon = P.WHITE
    assert tuple(sky.horizon) == (1, 1, 1)
    s = Scene()
    s.timeline = s.beat(1)
    sky = Light(kind="sky", color=(0, 0, 1))
    sky.tween("color", to=(1, 0, 0), during=s.timeline)
    assert all(isinstance(c, E.Expr) for c in sky.horizon)  # as the colour is at each time


def lit(lamp, point) -> np.ndarray:
    """The lux a rectangle gives a surface at `point` that faces it, summed over the panel."""
    n = 200
    x, y = ((np.arange(n) + 0.5) / n - 0.5) * lamp.size[0], ((np.arange(n) + 0.5) / n - 0.5) * lamp.size[1]
    px, py = np.meshgrid(x, y)
    a, b, c, w = lamp.rotation
    turn = np.array([[1 - 2 * (b * b + c * c), 2 * (a * b - c * w), 2 * (a * c + b * w)],
                     [2 * (a * b + c * w), 1 - 2 * (a * a + c * c), 2 * (b * c - a * w)],
                     [2 * (a * c - b * w), 2 * (b * c + a * w), 1 - 2 * (a * a + b * b)]])
    at = np.stack([px, py, 0 * px], -1) @ turn.T + np.array(tuple(lamp.translation))
    to = np.array(point, float) - at
    d2 = (to * to).sum(-1)
    along = to @ -turn[:, 2] / np.sqrt(d2)
    luminance = lamp.power / (math.pi * lamp.size[0] * lamp.size[1] * (2 if lamp.two_sided else 1))
    facing = np.array(tuple(lamp.translation)) - point
    facing = facing / np.linalg.norm(facing)
    there = (-to @ facing) / np.sqrt(d2)
    return luminance * (along * there / d2).sum() * lamp.size[0] * lamp.size[1] / n**2


@pytest.mark.parametrize("two_sided", [False, True])
def test_aim_turns_a_panel_to_a_point_and_gives_it_the_power_for_the_light_there(two_sided):
    lamp = Light(kind="rectangle", size=(3, 2), two_sided=two_sided)
    lamp.translation = 1, -2, 3
    assert lamp.aim((0, 0.5, 0), illuminance=250) is lamp
    assert lit(lamp, (0, 0.5, 0)) == pytest.approx(250, rel=1e-3)
    x, y, z, w = lamp.rotation
    assert 2 * (x * z - w * y) == pytest.approx(0, abs=1e-12)  # its width is level


def test_aim_turns_a_sun_and_refuses_what_moves_and_what_comes_from_all_round():
    sun = Light()
    sun.translation = 0, 0, 5
    sun.aim((0, 0, 0), illuminance=3)
    x, y, z, w = sun.rotation
    assert (2 * (x * z + w * y), 2 * (y * z - w * x), w * w + z * z - x * x - y * y) == pytest.approx((0, 0, 1))
    assert sun.illuminance == 3
    with pytest.raises(TypeError, match="add the lamp to that thing's own node"):
        sun.aim((E.time(), 0, 0))
    with pytest.raises(ValueError, match="stands at the point"):
        sun.aim((0, 0, 5))
    for kind in ("sky", "environment", "fill"):
        with pytest.raises(TypeError, match="from all round"):
            Light(kind=kind).aim((0, 0, 0))
    s = Scene()
    s.timeline = s.beat(1)
    sun.tween("translation", to=(1, 0, 5), during=s.timeline)
    with pytest.raises(TypeError, match="animated"):
        sun.aim((0, 0, 0))


def test_a_fill_without_a_colour_reads_the_surfaces_by_their_area():
    red, white = surface(), surface()
    red.base_color, white.base_color = (1, 0, 0), (1, 1, 1)
    red.scale = 2.0  # four times the area
    ink = surface(domain="display")
    ((t, _),) = written(red, Group(white), ink, Light(kind="fill"))
    assert t.Automatic() and t.Area() == pytest.approx(5)
    c = t.MeanColor()
    assert (c.X(), c.Y(), c.Z()) == pytest.approx((1, 0.2, 0.2))
    ((t, _),) = written(surface(), Light(kind="fill", color=(1, 1, 1)))
    assert not t.Automatic() and t.MeanColor() is None


def test_a_frame_alone_reads_the_surfaces_of_the_whole_scene():
    def scene():
        s = Scene()
        first, then = s.beat(1), s.beat(1)
        s.timeline = s.seq(first, then)
        late = Group(*(surface() for _ in range(40)))
        late.visible = 0.0
        late.tween("visible", to=1.0, start=1.0, during=then)
        s.add(Camera(), surface(), late, Light(kind="fill"))
        return s

    def fill(wire):
        c = fb.ScenePackage.GetRootAs(container.read(wire).ir).Composition()
        n, = [n for n in (c.Nodes(i) for i in range(c.NodesLength())) if n.KindType() == fb.NodeKind.Light]
        t = fb.Light()
        t.Init(n.Kind().Bytes, n.Kind().Pos)
        return t.Area(), t.MeanColor().X()

    whole, one = scene().to_wire(), scene().to_wire(at=0)
    assert len(one) < len(whole) and fill(one) == fill(whole) and fill(whole)[0] == pytest.approx(41)


def test_no_fill_is_added_until_one_is_drawn_and_a_scene_can_do_without():
    lamp = lambda **kw: [t.Kind() for t, _ in written(surface(), Light(), **kw)]
    assert lamp() == lamp(fill_light=0) == [fb.LightKind.Directional]
    with pytest.raises(TypeError, match="fill_light=0"):
        Scene(fill_light=0.5)


def test_with_a_fill_by_default_a_scene_of_suns_and_panels_gets_one(monkeypatch):
    monkeypatch.setattr(lighting, "DEFAULT_FILL", True)
    kinds = lambda *lamps, **kw: [t.Kind() for t, _ in written(surface(), *lamps, **kw)]
    assert kinds(Light()) == [fb.LightKind.Directional, fb.LightKind.Fill]
    assert kinds(Light(), fill_light=0) == [fb.LightKind.Directional]
    assert kinds(Light(), Light(kind="environment")) == [fb.LightKind.Directional, fb.LightKind.Environment]
    assert kinds(Light(kind="sky")) == [fb.LightKind.Sky]


def test_lines_and_the_shadow_a_surface_throws():
    ((t, _),) = written(surface(lines=SurfaceLines(8, 4, color=(0, 0, 0), opacity=0.5), casts_shadows=False),
                        kind=fb.NodeKind.Surface, default_lights=False)
    lines = t.Lines()
    assert (lines.U(), lines.V(), lines.Opacity(), lines.Color().X()) == (8, 4, 0.5, 0) and not t.CastsShadows()
    handle = P.ParametricSurface(lambda u, v: (u, v, 0))
    assert handle.casts_shadows
    handle.casts_shadows = False
    assert not handle.node.casts_shadows
    assert not P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)], casts_shadows=False).casts_shadows


def test_a_scene_states_its_look():
    look = lambda **kw: package(Scene(**kw)).Composition().Look()
    assert [look(), look(look="film"), look(look="vivid"), look(look="soft")] == [
        fb.Look.Film, fb.Look.Film, fb.Look.Vivid, fb.Look.Soft]
    assert Scene().to_wire() == Scene(look="film").to_wire()
    assert P.Scene(look="vivid").core.look == "vivid"
    with pytest.raises(ValueError, match="'film', 'vivid', 'soft'"):
        Scene(look="noir")
    assert tuple(lighting.LOOKS) == LOOKS
