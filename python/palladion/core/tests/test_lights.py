"""The lights, the looks and what a surface says of them: the names an author writes, and what the package holds."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
import palladion.expr as E
from palladion.core import Camera, ColorBy, Group, Light, Path, Scene, Surface, SurfaceLines
from palladion.core import lighting
from palladion.core.tests.test_compiling import SQUARE
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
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
        Light(angular_size=0.0, casts_shadows=False), Light(kind="rectangle", size=(3, 2), two_sided=True, casts_shadows=True),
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


def test_a_ball_holds_its_size_its_cone_and_what_it_stands_in():
    glass, floor = surface(key="glass"), surface()
    lamp = Light(kind="ball", radius=0.05, cone=1.2, softness=0.3, stands_in=glass)
    lamp.power = 400
    s = Scene()
    s.add(floor, glass, lamp)
    c = package(s).Composition()
    n, _ = (n for n in map(c.Nodes, range(c.NodesLength())) if n.KindType() == fb.NodeKind.Light)  # and what surfaces send on
    t = fb.Light()
    t.Init(n.Kind().Bytes, n.Kind().Pos)
    assert t.Kind() == fb.LightKind.Ball and c.Nodes(t.StandsIn()).Key() == b"glass"
    got = constants(n)
    assert [got[k] for k in (fb.PropertyId.LampRadius, fb.PropertyId.ConeAngle, fb.PropertyId.ConeSoftness, fb.PropertyId.Power)] == [
        (0.05,), (1.2,), (0.3,), (400,)]
    (plain, n), _ = written(surface(), Light(kind="ball"))
    assert plain.StandsIn() == 0xFFFFFFFF and not constants(n).keys() & {fb.PropertyId.LampRadius, fb.PropertyId.ConeAngle}


def test_a_ball_aimed_at_a_point_gives_it_the_light_asked_for():
    lamp = Light(kind="ball", radius=0.1, cone=0.5)
    lamp.translation = (0, 0, 3)
    lamp.aim((0, 4, 0), illuminance=20)
    (_, n), _ = written(surface(), lamp)
    assert constants(n)[fb.PropertyId.Power] == pytest.approx((20 * 4 * math.pi * 25,))


def test_a_lamp_that_stands_in_what_the_scene_has_not_is_refused():
    with pytest.raises(DiagnosticError, match="what a lamp stands in"):
        written(surface(), Light(kind="ball", stands_in=surface()))


def test_a_lamp_casts_where_it_says_so_and_else_as_the_default_has_it(monkeypatch):
    casts = lambda **kw: written(surface(), Light(**kw))[0][0].CastsShadows()
    for kind in dict(kind="directional"), dict(kind="rectangle", size=(1, 1)), dict(kind="sky"), dict(kind="environment"):
        own, other = ("DEFAULT_SHADOWS", "DEFAULT_SKY_SHADOWS")[::-1 if kind["kind"] in ("sky", "environment") else 1]
        for default in False, True:
            monkeypatch.setattr(lighting, own, default), monkeypatch.setattr(lighting, other, not default)
            assert [casts(**kind), casts(**kind, casts_shadows=True), casts(**kind, casts_shadows=False)] == [default, True, False]


def test_what_is_not_stated_is_not_in_the_wire_and_reads_as_the_schemas_own(monkeypatch):
    monkeypatch.setattr(lighting, "DEFAULT_SHADOWS", True), monkeypatch.setattr(lighting, "DEFAULT_SKY_SHADOWS", True)  # the schema's own
    for kind in ("directional", "environment"):
        (t, _), *_ = written(surface(), Light(kind=kind))
        assert not any(t._tab.Offset(at) for at in range(6, 22, 2))  # no field after the kind
        assert (t.AngularSize(), t.Width(), t.Height(), t.TwoSided(), t.CastsShadows(), t.Automatic(), t.Area()) == (
            0.0093, 0, 0, False, True, False, 0)
    (t, _), = written(surface(), kind=fb.NodeKind.Surface, default_lights=False)
    assert t.Lines() is None and t.CastsShadows()


@pytest.mark.parametrize("kind,unit", [("directional", "illuminance"), ("rectangle", "power"), ("ball", "power"), ("sky", "illuminance"),
                                       ("environment", "illuminance"), ("fill", "illuminance")])
def test_strength_is_how_many_times_as_strong_any_light_is(kind, unit):
    pid = getattr(Light, unit).pid

    def held(edit) -> tuple:
        lamp = Light(kind=kind, color=(.5, .25, 1.0), **({"size": (2, 1)} if kind == "rectangle" else {}))
        edit(lamp)
        return constants(written(lamp)[0][1]).get(pid, (1.0,))

    def at(v):
        return lambda lamp: setattr(lamp, "strength", v)

    assert held(at(.5)) == (.5,) and held(at(0)) == (0,) and held(at(1)) == held(lambda lamp: lamp.strength) == (1,)

    def twice(lamp):  # beside its own number, whichever is said first
        lamp.strength = 2
        setattr(lamp, unit, 30)
        lamp.strength *= 2
        assert getattr(lamp, unit) == 30 and lamp.strength.base == 4

    assert held(twice) == (120,)
    for v in (-1, None, "bright", True, math.inf):
        with pytest.raises(ValueError, match="how many times as strong"):
            held(at(v))


def test_a_strength_that_changes_multiplies_what_stays():
    def held(edit) -> dict:
        s = P.Scene(fps=10)
        lamp = Light(kind="sky", color=(.5, .25, 1.0))
        lamp.illuminance = 3
        s.add(P.Mobject(surface()), P.Mobject(lamp))
        edit(s, lamp)
        c = package(s).Composition()
        node = next(c.Nodes(i) for i in range(c.NodesLength()) if c.Nodes(i).KindType() == fb.NodeKind.Light)
        return {p.Id(): p.ValueType() for p in (node.Properties(i) for i in range(node.PropertiesLength()))}

    def follows(s, lamp):
        lamp.strength = P.time()
        s.wait(1)

    def played(s, lamp):
        s.play(lamp.strength.animate.set_value(0))

    changes, stays = fb.Value.ExprRef, fb.Value.Constant
    for edit in (follows, played):
        got = held(edit)
        assert got[Light.illuminance.pid] == changes and got[Light.color.pid] == stays

    def both(s, lamp):
        lamp.tween("illuminance", to=5.0, during=s.core.beat(1))
        played(s, lamp)

    got = held(both)
    assert got[Light.illuminance.pid] == stays and {got[p.pid] for p in (Light.color, Light.horizon, Light.ground)} == {changes}

    def all_three(s, lamp):
        lamp.tween("color", to=(1.0, 1.0, 1.0), during=s.core.beat(1))
        both(s, lamp)

    with pytest.raises(DiagnosticError, match="by strength alone"):
        held(all_three)


def test_a_lamp_and_its_copy_have_a_strength_each_and_an_aimed_one_keeps_its_lux():
    from copy import deepcopy

    lamp = Light(kind="rectangle", size=(1, 1))
    lamp.translation = 0, 0, 3
    lamp.aim((0, 0, 0), illuminance=8)
    whole = lamp.power
    lamp.strength = .5
    for other in (lamp.copy(), deepcopy(P.Mobject(lamp)).node):
        other.strength = .25
        assert lamp.strength.base == .5 and other.strength.base == .25
        assert [constants(n)[Light.power.pid][0] for _, n in written(Group(lamp), Group(other))] == pytest.approx([.5 * whole, .25 * whole])
        lamp.parent.children.remove(lamp)
        lamp.parent = None


@pytest.mark.parametrize("kw, what", [
    (dict(kind="lamp"), "'directional', 'environment', 'rectangle', 'sky', 'fill', 'ball'"), (dict(radius=1), "of a ball light"),
    (dict(kind="rectangle"), "size="), (dict(kind="rectangle", size=(1, 0)), "above 0"),
    (dict(kind="rectangle", size=3), "size="), (dict(size=(1, 1)), "of a rectangle light"),
    (dict(kind="sky", two_sided=True), "of a rectangle light"), (dict(angular_size=4), "pi radians"), (dict(angular_size=(.3, 0)), "window far away"), (dict(angular_size=(1, 2, 3)), "window far away"),
   
    (dict(kind="fill", angular_size=0.1), "of a directional light"), (dict(horizon=(1, 1, 1)), "of a sky light"),
    (dict(kind="environment", ground=(1, 1, 1)), "of a sky light"),
    (dict(kind="fill", casts_shadows=True), "of a directional or rectangle or sky or environment or ball light")])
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
    (_, node), _ = written(surface(), sky)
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


@pytest.mark.parametrize("scales, lux", [((2.0,), 100), ((2.0, 0.25), 100), ((-3.0,), 7)])
def test_the_light_asked_for_is_there_in_a_group_that_is_scaled(scales, lux):
    lamp = Light(kind="rectangle", size=(2, 1))
    lamp.translation = 0, 0, 4
    lamp.aim((0, 1, 0), illuminance=lux)
    alone, held = lamp.power, lamp
    for k in scales:
        held = Group(held)
        held.scale = k
    _, node = written(surface(), held)[0]
    size = abs(math.prod(scales))
    assert constants(node)[fb.PropertyId.Power] == pytest.approx((alone * size**2,))
    assert lamp.power == alone
    # The panel as the world has it, by the sum over it: as far and as large as the groups make it.
    there = Light(kind="rectangle", size=(2 * size, size))
    there.translation = 0, 0, 4 * size
    there.aim((0, size, 0))
    there.power = constants(node)[fb.PropertyId.Power][0]
    assert lit(there, (0, size, 0)) == pytest.approx(lux, rel=1e-3)
    lamp.power = 5  # stated after: as it is
    held.parent.children.clear()
    held.parent = None
    assert constants(written(surface(), held)[0][1])[fb.PropertyId.Power] == (5,)


def test_a_group_that_makes_the_light_asked_for_impossible_is_refused_by_name():
    def scene(edit, **kw):
        s = Scene()
        s.timeline = s.beat(1)
        lamp = Light(kind="rectangle", size=(1, 1))
        lamp.translation = 0, 0, 2
        lamp.aim((0, 0, 0), **kw)
        s.add(surface(), g := Group(lamp))
        edit(g, s)
        return s

    def stretched(g, s): g.scale = 1, 2, 1
    def grows(g, s): g.tween("scale", to=(2, 2, 2), during=s.timeline)
    def follows(g, s): g.scale = 1 + E.time()

    for edit, what in ((stretched, "same along every axis"), (grows, "changes its scale"), (follows, "changes its scale")):
        with pytest.raises(DiagnosticError, match=what) as e:
            scene(edit, illuminance=10).to_wire()
        assert e.value.code == "LIGHT_INVALID" and e.value.file == __file__
        scene(edit).to_wire()  # no light asked for, no power to find


@pytest.mark.parametrize("edit, point, error, what", [
    (lambda n: setattr(n, "scale", (1, 0, 1)), (0, 0, 0), ValueError, "pressed flat"),
    (lambda n: None, (math.inf, 0, 0), ValueError, "the point is .*three finite numbers"),
    (lambda n: None, (math.nan, 0, 0), ValueError, "the point is .*three finite numbers"),
    (lambda n: setattr(n, "translation", (0, math.nan, 5)), (0, 0, 0), ValueError, "the lamp's translation is"),
    (lambda n: None, (1.7e308, 1.7e308, 0), ValueError, "further from the lamp")])
def test_aim_names_what_it_cannot_aim_by(edit, point, error, what):
    for kind in (dict(), dict(kind="rectangle", size=(1, 1))):
        lamp = Light(**kind)
        lamp.translation = 0, 0, 5
        edit(lamp)
        with pytest.raises(error, match=what):
            lamp.aim(point, illuminance=3)


def test_aim_refuses_a_lamp_that_a_clip_turns_or_brightens():
    s = Scene()
    s.timeline = s.beat(1)
    for prop, to in (("rotation", (0, 0, 1, 0)), ("angle", 1.0), ("power", 5.0)):
        lamp = Light(kind="rectangle", size=(1, 1))
        lamp.translation = 0, 0, 5
        lamp.tween(prop, to=to, during=s.timeline)
        with pytest.raises(TypeError, match=f"the lamp's {prop} is animated already"):
            lamp.aim((0, 0, 0), illuminance=3)
        if prop == "power":
            lamp.aim((0, 0, 0))  # which leaves the power alone


def test_a_mirrored_lamp_shines_at_the_point_too():
    lamp = Light(kind="rectangle", size=(1, 1))
    lamp.translation, lamp.scale = (0, 0, 5), (1, 1, -1)
    lamp.aim((0, 0, 0))
    back = lighting._Start().linear(lamp)[:, 2]  # its light goes along the other way
    assert tuple(-back) == pytest.approx((0, 0, -1))


def test_a_fill_without_a_colour_reads_the_surfaces_by_their_area():
    red, white = surface(), surface()
    red.base_color, white.base_color = (1, 0.25, 0.25), (1, 1, 1)
    red.scale = 2.0  # four times the area
    ink = surface(domain="display")
    ((t, _),) = written(red, Group(white), ink, Light(kind="fill"))
    assert t.Automatic() and t.Area() == pytest.approx(5)
    c = t.MeanColor()
    assert (c.X(), c.Y(), c.Z()) == pytest.approx((1, 0.4, 0.4))
    m = t.Middle()
    assert (m.X(), m.Y(), m.Z(), t.Reach()) == pytest.approx((1, 1, 0, math.sqrt(2)))  # of the larger, which holds the other
    ((t, _),) = written(surface(), Light(kind="fill", color=(1, 1, 1)))
    assert not t.Automatic() and t.MeanColor() is None


def test_copies_count_once_for_each_row_that_shows_them():
    from palladion import expr as X
    from palladion.core import Copies, Table

    table = Table(1000, step=1)
    table.constant("size", np.where(np.arange(1000) % 2, 2.0, 1.0))
    table.constant("which", np.arange(1000) % 2)
    table.sampled("shown")
    table.sample({"shown": np.ones(1000)})
    table.formula("green", X.where(table.row() < 500, 1.0, 0.0))
    small, large = surface(), surface()
    small.base_color, large.base_color = (1, 0, 0), (0, table.cell("green"), 0)
    field = Copies(table, small, Group(large), size="size", which="which", shown="shown")
    ((t, _),) = written(table, field, Light(kind="fill"))
    c = t.MeanColor()  # of 500 small ones, and of 500 four times as large, half of them green
    assert t.Area() == pytest.approx(2500, rel=0.03)
    lifted = 0.35 / (0.2126 * 0.2 + 0.7152 * 0.4)  # as light as a fill's mean is at least
    assert (c.X(), c.Y(), c.Z()) == pytest.approx((0.2 * lifted, 0.4 * lifted, 0), abs=0.02)


def test_what_a_fill_reads_of_copies_goes_by_where_they_stand():
    from palladion.core import Copies, Table
    from palladion.core.lighting import preorder, surfaces

    table = Table(400, step=1)
    x = np.linspace(-30, 30, 400)
    table.constant("place", np.stack([x, 0 * x, 5 + 0 * x], axis=1))
    group = Group(Copies(table, surface(), place="place"))
    group.translation = (0, 100, 0)
    order = preorder(group)
    _, area, middle, reach = surfaces(order)
    assert area == pytest.approx(400) and middle == pytest.approx((0, 100, 5), abs=1) and 30 < reach < 32


def test_a_fill_reads_sizes_that_go_by_a_moment_of_the_script():
    from palladion import expr as X
    from palladion.core import Copies, Table
    from palladion.core.lighting import WRITTEN, _Unknown, preorder, surfaces

    table = Table(40)
    since = X.Expr(X.SINCE, X.Type.F64, (X.time(),), 0.0, 0, "the start of a play")
    table.formula("size", 1.0 - since * X.where(table.row() < 20, 1.0, 3.0))
    order = preorder(Copies(table, surface(), size="size"))
    token = WRITTEN.set(lambda e, node: e.args[0] - 2.0)  # which begins at 2 s
    try:
        assert surfaces(order)[1] == pytest.approx(20 * 9 + 20 * 49)
    finally:
        WRITTEN.reset(token)

    def unknown(e, node):
        raise _Unknown

    token = WRITTEN.set(unknown)
    try:
        assert surfaces(order)[1] == 0
    finally:
        WRITTEN.reset(token)


def test_a_fill_reads_copies_that_go_by_where_a_thing_stands():
    from palladion.core import Copies, Table
    from palladion.core.lighting import preorder, surfaces

    thing, holds, table = surface(), Group(), Table(30)
    holds.scale, holds.translation = 2.0, (0, 0, 7)
    Group(holds.add(thing)).translation = (5, 0, 0)
    table.formula("place", [thing.read_world(12 + k) + table.row() * float(k == 1) for k in range(3)], "place")
    table.formula("size", thing.read_world(0))
    copies = Copies(table, surface(), place="place", size="size")
    group = Group(copies)
    group.scale = 4.0
    copies.scale = 1 / group.read_world(0)  # it undoes what holds it
    _, area, middle, _ = surfaces(preorder(group))
    assert area == pytest.approx(30 * 4) and middle == pytest.approx((6, 15.5, 7))
    copies.scale = 1 / copies.read_world(0)  # which nothing can say
    with pytest.raises(lighting._Unknown):
        lighting._Start().placed(copies)


def test_metal_sends_nothing_on_evenly_and_dark_things_as_much_as_a_grey():
    def mean(*nodes):
        ((t, _),) = written(*nodes, Light(kind="fill"))
        return t.MeanColor().X(), t.MeanColor().Y(), t.MeanColor().Z()

    def made(color, metalness=0.0):
        s = surface()
        s.base_color, s.metalness = color, metalness
        return s

    assert mean(made((1, 1, 1), 1.0)) == (0, 0, 0)
    assert mean(made((1, 1, 1), 0.25)) == pytest.approx((0.75,) * 3)
    assert mean(made((0.8, 0.8, 0.8)), made((1, 0.7, 0.3), 1.0)) == pytest.approx((0.4,) * 3)
    assert mean(made((0, 0, 0))) == pytest.approx((0.35,) * 3)
    assert mean(made((0.1, 0.1, 0.1)), made((1, 0.7, 0.3), 1.0)) == pytest.approx((0.175,) * 3)


@pytest.mark.parametrize("share, want", [(0.0, (1, 0.5, 0.5)), (0.25, (0.75, 0.625, 0.625)), (1.0, (0, 1, 1)), (3.0, (0, 1, 1))])
def test_a_colour_by_value_counts_by_its_share(share, want):
    sheet = surface(color_by=ColorBy("z", (((0.0, 1.0, 1.0), 0.0), ((0.0, 1.0, 1.0), 1.0))))
    sheet.base_color, sheet.color_by_share = (1, 0.5, 0.5), share
    ((t, _),) = written(sheet, Light(kind="fill"))
    c = t.MeanColor()
    assert (c.X(), c.Y(), c.Z()) == pytest.approx(want)


def test_a_colour_stated_past_its_range_sends_on_no_more_than_falls_on_it():
    sheet = surface()
    sheet.base_color = (60, 0.5, -0.1)
    ((t, _),) = written(sheet, Light(kind="fill"))
    c = t.MeanColor()
    assert (c.X(), c.Y(), c.Z()) == (1, 0.5, 0)


def test_a_frame_alone_reads_the_surfaces_of_the_whole_scene():
    def scene():
        s = Scene()
        first, then = s.beat(1), s.beat(1)
        s.timeline = s.seq(first, then)
        late = Group(*(surface() for _ in range(40)), *(Path(*SQUARE) for _ in range(9)))  # the drawings are left out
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


def test_how_much_is_sent_on_is_a_number_from_0():
    for no in (-1, "white", True, math.nan):
        with pytest.raises(ValueError, match="1 as it is and 0 for none"):
            Scene(fill_light=no)


def test_a_scene_says_how_strong_the_light_from_all_round_is():
    def fills(*lamps, **kw) -> list:
        return [constants(n).get(Light.illuminance.pid, (1.0,))[0] for t, n in written(surface(), *lamps, **kw)
                if t.Kind() == fb.LightKind.Fill]

    whole = fills()
    assert len(whole) == 2 and fills(fill_light=.5) == [.5 * v for v in whole] and fills(fill_light=0) == [0]
    assert fills(light="clean")[-1] == 0 and fills(light="clean", fill_light=2)[-1] == 2  # it sends nothing on, but where it is asked for
    assert fills(Light(), fill_light=.5) == [.5] and fills(Light()) == [1]  # beside a lamp of one's own as well
    assert fills(Light(), fill_light=0) == [0] and fills(Light(kind="fill"), fill_light=2) == [1.0]  # an automatic fill of one's own is the word
    # Whatever is said is written, 0 as well.
    for kind in ("sky", "environment"):
        assert [fills(Light(kind=kind), fill_light=k) for k in (None, 0, .5)] == [[1], [0], [.5]]
        assert fills(Light(kind=kind), fill_light=0, light="evening") == [0]
    # The sky that a named light has is the scene's own and goes with it; what is only mirrored doesn't.
    def polished() -> Surface:
        s = surface()
        s.roughness = .1
        return s

    kinds = lambda **kw: {t.Kind(): constants(n).get(Light.illuminance.pid, (1.0,))[0] for t, n in written(polished(), light="evening", reflections="room", **kw)}
    whole, half, none = (kinds(fill_light=k) for k in (None, .5, 0))
    assert half[fb.LightKind.Sky] == .5 * whole[fb.LightKind.Sky] and half[fb.LightKind.Environment] == whole[fb.LightKind.Environment]
    assert fb.LightKind.Sky not in none and fb.LightKind.Environment in none


def test_surfaces_send_light_on_in_every_scene_in_light_unless_its_author_says_otherwise():
    kinds = lambda *lamps, **kw: [t.Kind() for t, _ in written(surface(), *lamps, **kw)]
    assert kinds(Light()) == [fb.LightKind.Directional, fb.LightKind.Fill]
    assert kinds(Light(), fill_light=0) == [fb.LightKind.Directional, fb.LightKind.Fill]
    assert kinds(Light(), Light(kind="environment")) == [fb.LightKind.Directional, fb.LightKind.Environment, fb.LightKind.Fill]
    assert kinds(Light(kind="sky")) == [fb.LightKind.Sky, fb.LightKind.Fill]
    assert kinds(Light(kind="fill")) == [fb.LightKind.Fill]  # which says what comes from all round
    much = lambda lamp, s, **kw: [constants(n).get(Light.illuminance.pid, (1.0,))[0] for t, n in written(s, lamp, **kw) if t.Automatic()]
    def baked():
        out = surface()
        out.base_color = (30, 20, 10)  # light that the author has worked out himself, drawn as a colour that gives back more than it gets
        return out
    assert much(Light(), surface()) == [1] and much(Light(), baked()) == [] and much(Light(), baked(), fill_light=1) == [1]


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


def things(t) -> tuple | None:
    """What a Things says: the nodes of its two lists."""
    if t is None:
        return None
    return tuple([] if n == 0 else list(ids) for n, ids in ((t.OnlyLength(), t.OnlyAsNumpy()), (t.ButLength(), t.ButAsNumpy())))


def test_a_lamp_is_for_some_things_alone():
    """Its lists are of nodes by their place, a node with all below it; nothing stated writes nothing."""
    her, wall = Group(surface()), surface()
    lamps = [Light(only=her), Light(exclude=[wall, wall]), Light(only=her, casts_shadows="all"),
             Light(kind="ball", only=[her, wall], casts_shadows=[wall]), Light(casts_shadows=True), Light(only=her, casts_shadows=False)]
    s = Scene()
    s.add(her, wall, *lamps)
    c = package(s).Composition()
    nodes = [c.Nodes(i) for i in range(c.NodesLength())]
    surfaces = [i for i, n in enumerate(nodes) if n.KindType() == fb.NodeKind.Surface]
    group, last = surfaces[0] - 1, surfaces[-1]
    got = []
    for n in nodes:
        if n.KindType() == fb.NodeKind.Light:
            t = fb.Light()
            t.Init(n.Kind().Bytes, n.Kind().Pos)
            got.append((things(t.Lights()), things(t.Casts()), t.CastsShadows()))
    assert got[-7:] == [(([group], []), None, Light(only=her).casts_shadows), (([], [last]), None, Light().casts_shadows),
                        (([group], []), ([], []), True), (([group, last], []), ([last], []), True), (None, None, True), (([group], []), None, False), (None, None, True)]  # and what surfaces send on


@pytest.mark.parametrize("make, says", [
    (lambda: Light(only=[]), "lists nothing"), (lambda: Light(casts_shadows=[]), "lists nothing"),
    (lambda: Light(only="her"), "lists nodes, not str"), (lambda: Light(casts_shadows="some"), "True, False, \"all\""),
    (lambda: Light(kind="sky", only=Group()), "only is of a directional or rectangle or ball light"),
    (lambda: Light(kind="fill", exclude=Group()), "exclude is of a"), (lambda: Light(kind="sky", casts_shadows=[Group()]), "a list for casts_shadows is of a")])
def test_what_a_lamp_can_be_for(make, says):
    with pytest.raises((ValueError, TypeError)) as e:
        make()
    assert says in str(e.value)


def test_a_lamps_things_have_to_be_in_the_scene():
    with pytest.raises(Exception, match="what a lamp lights"):
        written(surface(), Light(only=Group()))


def test_a_copy_of_a_group_has_its_lamp_for_the_copys_own_things():
    thing, other = surface(), surface()
    group = Group(thing, Light(only=[thing, other], casts_shadows=[thing]))
    made = group.copy()
    assert made.children[1].only == (made.children[0], other) and made.children[1].casters == (made.children[0],)


def test_what_of_a_light_glints_and_what_is_matte_are_numbers_of_their_own():
    lamp, sky, plain = Light(), Light(kind="sky"), Light(kind="ball")
    lamp.diffuse, sky.specular, sky.diffuse = 0, .5, 0
    lamp.specular = 1 + E.time()
    got = [constants(n) for _, n in written(surface(), lamp, sky, plain)]
    d, m = fb.PropertyId.LightDiffuse, fb.PropertyId.LightSpecular
    assert got[0][d] == (0,) and m not in got[0]  # it follows the time
    assert (got[1][m], got[1][d]) == ((.5,), (0,)) and not {d, m} & got[2].keys()


def test_a_word_that_nothing_draws_yet_is_refused_by_name():
    ball = Surface(positions=[[0, 0, 0], [1, 0, 0], [0, 1, 0]], indices=[[0, 1, 2]])
    for node, word in ((ball, "scale_tilt"), (ball, "strand")):
        with pytest.raises(TypeError, match=f"{word}: nothing draws this yet"):
            setattr(node, word, 1)
        with pytest.raises(TypeError):
            type(node)(**{word: 1})


def _shapes():
    table = E.SampledTable(-1.0, 1.0, np.array([0.3, -0.0, 2.0, 2.0, -5.0]))
    field = P.Field(np.arange(12.0).reshape(3, 4) ** 1.5, x=(-1, 1), y=(-1, 1))
    turned = P.ValueTracker(0.7).value
    return {
        "waves": lambda u, v: (u, v, 0.4 * E.sin(3 * u + turned) * E.cos(v) + E.exp(-u * u) * turned**2),
        "steps": lambda u, v: (E.floor(4 * u), E.mod(u - v, 0.3), E.minimum(u, -u) + E.maximum(v, 0.0 * u) + abs(v)),
        "choices": lambda u, v: (E.where(u * v > 0, u, -v), E.where(turned > 0, E.log(v + 1.5), E.sqrt(v)),
                                 E.where(E.logical_and(u >= 0, E.logical_not(E.eq(v, 0.0))), E.arctan2(u, v), 7.0)),
        "samples": lambda u, v: (E.sampled(table, u), E.sampled(table, 1.4 * v), E.sampled(table, E.log(u))),
        "of a field": lambda u, v: (u, v, field(1.2 * u, v)),
        "sums": lambda u, v: (E.summation(7, lambda k: E.sin(k * u) / (k + 1)), E.summation(40, lambda k: E.cos(k * v + u)), u ** 3),
        "none": lambda u, v: (E.log(u), 1 / v, E.sqrt(u) * 0),
        "even": lambda u, v: (1.0, turned, u),
        "drawn": lambda u, v: (u, v, E.random(3, E.floor(5 * u), E.floor(5 * v))),
    }


@pytest.mark.parametrize("what", _shapes())
def test_a_surfaces_points_at_once_are_the_same_numbers_as_one_by_one(what) -> None:
    components = Surface(_shapes()[what]).components
    v, u = (a.ravel() for a in np.mgrid[-1:1:9j, -1:1:9j])
    with np.errstate(all="ignore"):
        one_by_one = np.array([[float(at.at_start(c)) for c in components] for at in map(lighting._AtPoint, u, v)])
        at_once = lighting._at_points(components, u, v)
    np.testing.assert_array_equal(at_once, one_by_one)
    np.testing.assert_array_equal(np.signbit(at_once), np.signbit(one_by_one), err_msg="and their zeros")


def test_a_surface_is_measured_where_an_arm_that_no_point_takes_is_not_known() -> None:
    unknown = E.param(7)
    n = Surface(lambda u, v: (u, v, E.where(u > 9, 1.0, 0.0)))
    n.components = (*n.components[:2], E.where(E.param(0) > 9, unknown, 2.0))
    points, _ = lighting._grid(n)
    assert (points[:, 2] == 2.0).all() and len(points) == 81


def test_a_sum_that_no_point_takes_is_not_worked_out(monkeypatch) -> None:
    n = Surface(lambda u, v: (u, v, E.where(u < 0, E.loop(3, u, lambda k, a: a * 2 + v), 2.0)))
    monkeypatch.setattr(lighting._Start, "loop", lambda *a: pytest.fail("a loop was run"))
    assert (lighting._grid(n)[0][:, 2] == 2.0).all()
