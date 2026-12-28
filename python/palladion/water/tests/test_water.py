"""The sea: that its spectra are those measured at sea, that what a script asks of it is what is drawn, and what a scene holds."""

from __future__ import annotations

import math
import subprocess

import numpy as np
import pytest

import palladion as pl
from palladion.core import Light
from palladion.core.lighting import _Start
from palladion.expr import _evaluate
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.timeline.tests.test_at_distance import pld_ir  # noqa: F401
from palladion.water import Sea, afloat
from palladion.water import spectrum as W


@pytest.mark.parametrize("wind, fetch", [(6, 3e4), (12, 1e5), (20, 1e5)])
def test_a_wind_makes_waves_as_high_as_jonswap_found_and_as_steep_as_cox_and_munk(wind, fetch):
    s = W.wind_sea(wind, fetch)
    assert s.height == pytest.approx(.0016 * math.sqrt(fetch * wind**2 / W.G), rel=.05)
    assert s.slopes == pytest.approx(.003 + .00512 * wind, rel=.12)


def test_no_wind_makes_a_sea_past_the_grown_one():
    assert W.wind_sea(8, 3e6).height == pytest.approx(W.wind_sea(8, 3e7).height, rel=1e-6)
    assert W.wind_sea(8, 3e6).height == pytest.approx(.22 * 8**2 / W.G, rel=.03)  # Pierson and Moskowitz


def test_a_swell_is_as_high_as_stated():
    assert W.swell(3.0, 200.0).height == pytest.approx(3.0, rel=.03)


def test_the_tiles_hold_the_whole_sea():
    s = W.wind_sea(10, 1e5, way=.4)
    tiles = W.Tiles(W.ACROSS * s.peak, .4, 3)
    waves = [tiles.waves(i, s) for i in range(4)]
    assert 4 * math.sqrt(sum((np.abs(c) ** 2).sum() / 2 for c in waves)) == pytest.approx(s.height, rel=.12)


def test_the_expression_of_a_place_is_the_tile_that_is_drawn():
    s = W.wind_sea(9, 5e4)
    tiles = W.Tiles(W.ACROSS * s.peak, 0.0, 3)
    c, length, turn = tiles.waves(0, s), tiles.lengths[0], tiles.turns[0]
    c = np.where(np.abs(c) >= np.sort(np.abs(c).ravel())[-4000], c, 0)
    (kx, ky), _ = W.lattice(W.N, length)
    k = np.maximum(np.hypot(kx, ky), 1e-9)
    now = c * np.exp(-1j * W.frequency(k) * 7.0)
    drawn = [np.real(np.fft.ifft2(v)) * W.N**2 for v in (1j * now * kx / k, 1j * now * ky / k, now)]
    waves = afloat.Waves.of_tile(length, turn, [c], 1.0, math.inf, most=4000)
    for i, j in ((3, 200), (411, 77)):
        x, y = i * length / W.N, j * length / W.N
        got = [_evaluate(v) for v in waves.summed(pl.expr.lift(x), pl.expr.lift(y), [(1.0, 7.0)])]
        assert got == pytest.approx([d[j, i] for d in drawn], abs=1e-3 * s.height)


def test_a_wave_asked_for_is_as_high_as_said_where_and_when_it_was_asked():
    c = W.designed(18, 170, .7, (30, -12), 24 * 170, .7)
    waves = afloat.Waves.of_tile(24 * 170, .7, [c], 1.0, math.inf)
    ahead = np.linspace(-200, 200, 81)
    up = [float(_evaluate(waves.summed(pl.expr.lift(30 + a * math.cos(.7)), pl.expr.lift(-12 + a * math.sin(.7)), [(1.0, 0.0)])[2])) for a in ahead]
    assert ahead[int(np.argmax(up))] == pytest.approx(0, abs=5)
    assert max(up) - min(up) == pytest.approx(18, rel=.12)


def test_a_long_ship_lies_still_on_short_waves_and_goes_with_long_ones():
    rows = np.array([[2 * math.pi / l, 0.0, W.frequency(2 * math.pi / l), 1.0, 0.0] for l in (12.0, 600.0)])
    got = afloat.Waves(rows, 1.0, math.inf).carried(afloat.Body((25.0, 4.0), 3.0)).rows
    of = {round(2 * math.pi / r[0]): math.hypot(r[3], r[4]) for r in got}
    assert of.get(12, 0) < .1 and of[600] == pytest.approx(1, abs=.15)


def scene(sea, *more) -> pl.Scene:
    s = pl.Scene(camera=pl.Camera(look_at=(0, 0, 0), distance=60, elevation=.3))
    s.add(pl.Mobject(Light(kind="directional", key="sun")), sea, *more)
    s.wait(1)
    return s


def test_a_sea_grows_and_what_floats_on_it_goes_by_every_wind():
    sea = Sea(wind=4)
    ball = pl.Sphere(radius=.5).float_on(sea)
    s = scene(sea, ball)
    s.play(sea.animate(run_time=2).set(wind=15))
    s.to_wire()
    assert [x.speed for x in sea._story.states] == [4, 15]
    assert sea._story.states[1].swell > sea._story.states[0].swell


def test_a_scene_is_handed_over_twice_alike():
    sea = Sea(wind=6, size=(40, 40))
    s = scene(sea)
    first = s.to_wire()
    assert s.to_wire() == first


@pytest.mark.parametrize("make, says", [
    (lambda: Sea(wind=-3), "from 0"),
    (lambda: Sea(depth=0), "above 0"),
    (lambda: Sea(ground=lambda x, y: x), "size"),
    (lambda: Sea().add_wave(-2), "above 0"),
    (lambda: pl.Sphere().float_on(pl.Sphere()), "P.Sea"),
    (lambda: pl.Sphere().animate.float_on(Sea()), "from that line on"),
])
def test_what_is_refused(make, says):
    with pytest.raises((ValueError, TypeError), match=says):
        make()


def test_what_floats_rides_a_wave_asked_for_to_its_top() -> None:
    """The waves of one that was asked for are in step at its crest, where the ones left out would all be missing."""
    tile, way = 24 * 170.0, 1.8
    c = W.designed(15, 170, way, (0, 0), tile, way)
    _, (kx, ky) = W.lattice(W.N, tile, way)
    k = np.maximum(np.hypot(kx, ky), 1e-9)
    waves = afloat.Waves.of_tile(tile, way, [c], 1.0, 1e5, in_step=True).carried(afloat.Body())
    for y in (-40.0, -15.0, 0.0, 20.0):
        move = lambda x, y: afloat.moved([(waves, [(1.0, 0.0)])], x, y)  # noqa: E731
        got = [float(_Start().at_start(v)) for v in move(*afloat.rest(move, 0.0, y))]
        rest = np.array([0.0, y])
        for _ in range(80):  # the water that has come there
            v = c * np.exp(1j * (kx * rest[0] + ky * rest[1]))
            at = np.array([-(v.imag * kx / k).sum(), -(v.imag * ky / k).sum(), v.real.sum()])
            rest = .5 * rest + .5 * (np.array([0.0, y]) - at[:2])
        assert got == pytest.approx(at, abs=.12)


def test_a_sea_that_says_nothing_about_light_has_a_sky_and_one_that_does_keeps_its_own():
    for lamps in ([], [pl.Mobject(Light(kind="directional"))]):
        s = pl.Scene(fps=10)
        s.add(Sea(4), *lamps)
        s.wait(.2)
        first = s.to_wire()
        assert isinstance(s.sky, pl.ClearSky) != bool(lamps) and s.to_wire() == first


def numbers(of) -> list[float]:
    return [float(_Start().at_start(pl.expr.lift(v))) for v in of]


@pytest.mark.parametrize("more", [{}, {"shape_by": lambda x, y: (.3 * pl.expr.sin(y / 5), 0.0, .6 * pl.expr.cos(x / 6))}, {"current": (1.5, -.5)}])
def test_what_floats_stays_on_the_surface(more):
    sea = Sea(9, fetch=4e4, **more)
    for drifts in (True, False):
        for x, y in ((3.0, -2.0), (-11.0, 5.0)):
            dx, dy, up, *_ = numbers(sea._bears(x, y, afloat.Body(), drifts, 0.0))
            if not drifts:
                dx = dy = 0.0
            groups = sea._groups(afloat.Body())
            there = numbers(sea._moves(groups, lean=True)(*afloat.rest(sea._moves(groups), x + dx, y + dy)))[2]
            assert up == pytest.approx(there, abs=.04)


def test_what_drifts_is_carried_by_the_current_and_an_anchor_holds():
    sea = Sea(3, current=(2.0, 0.0))
    body = afloat.Body()
    went = numbers(sea._bears(0.0, 0.0, body, True, 10.0))
    assert went[0] == pytest.approx(20, abs=.6)
    held = numbers(sea._bears(0.0, 0.0, body, False, 10.0))
    assert abs(held[0]) < .6


def test_a_light_body_neither_sinks_into_a_wave_nor_leaps_from_it():
    rows = np.array([[k, 0.0, W.frequency(k), 1.0, 0.0] for k in np.geomspace(.02, 30, 60)])
    got = afloat.Waves(rows, 1.0, math.inf, in_step=True).carried(afloat.Body((.0, .0), .3)).rows
    apart = np.abs(got[:, 3] + 1j * got[:, 4] - 1)
    long = got[:, 0] < .8  # of what is longer than ten times its breadth it leaves out nothing
    assert apart[long].max() < .25 and apart.max() < 1.6


def test_whatever_a_script_does_with_a_thing_it_does_on_still_water():
    """The waves are a node above the thing's own, in the package alone."""
    sea = Sea(4, size=(60, 60))
    lamp = pl.Mobject(Light(kind="rectangle", size=(.3, .3)))
    boat = pl.Group(pl.Box(3, 1, 1), pl.Sphere((0, 0, 1), radius=.3), lamp).shift((2, 1, 0)).always.float_on(sea)
    late, cart = pl.Sphere(radius=.5).shift((-3, 3, 3)), pl.Box(1, 1, .2).always.float_on(lambda x, y: .3 * pl.expr.sin(x))
    s = scene(sea, boat, late, cart)
    s.play(boat.animate(run_time=1).shift((5, 0, 0)))
    s.play(boat.animate.rotate(1.0), late.animate.shift((0, 0, -3)))
    late.always.float_on(sea)
    s.wait(1)
    wire = s.to_wire()
    assert wire.count(b"Afloat") >= 1 and s.to_wire() == wire
    assert all(m.node.parent is s.core.root for m in (*boat, late, cart))


@pytest.mark.parametrize("material", [
    lambda: pl.PaintedMaterial(["#14284f", "#285a92", "#fbf6e6"], edges=[.3, .6]), lambda: pl.PaintedMaterial("#6b8f86"), lambda: pl.PaintedMaterial(),
])
def test_a_sea_wears_what_it_is_given_before_or_after(material):
    first, second = Sea(5, material=material()), Sea(5)
    second.material = material()
    for sea in (first, second):
        said = sea.material
        s = scene(sea)
        s.to_wire()
        assert sea.material is said, "what a film makes of it is not left on it"


def test_a_colour_said_later_is_the_waters():
    plain, red = Sea(5), Sea(5)
    red.set_color("#803020")
    wires = [scene(sea).to_wire() for sea in (plain, red)]
    assert wires[0] != wires[1]


def test_a_stated_background_stays_behind_a_sea_that_brings_its_own_light():
    for background, seen in ((None, True), ("#efe0bd", False)):
        s = pl.Scene(fps=10, background=background)
        s.add(Sea(4))
        s.wait(.2)
        s.to_wire()
        assert s.sky.node.unseen != seen


def test_the_ground_is_a_function_of_arrays_or_a_formula():
    from palladion.water.sea import _heights

    x, y = np.meshgrid(np.linspace(-3, 3, 5), np.linspace(-2, 2, 4))
    want = .3 * np.sin(x) - .1 * y
    assert _heights(lambda a, b: .3 * np.sin(a) - .1 * b, x, y) == pytest.approx(want)
    assert _heights(lambda a, b: .3 * pl.expr.sin(a) - .1 * b, x, y) == pytest.approx(want)
    assert _heights(lambda a, b: -2.0, x, y) == pytest.approx(np.full(x.shape, -2.0))


def test_things_stand_in_the_light_of_the_sky_over_water_unless_it_says_otherwise():
    for sky, thing, casts in ((pl.ClearSky(), True, True), (pl.ClearSky(casts_shadows=False), True, False), (None, True, True), (None, False, False)):
        s = pl.Scene(sky=sky) if sky else pl.Scene()
        s.add(pl.Sea(wind=2), *[pl.Sphere()] * thing)
        s.wait(.1)
        first = s.to_wire()
        assert s.sky.node.casts_shadows == casts and s.to_wire() == first
    s = pl.Scene()
    s.add(pl.Sea(wind=2), pl.Group(pl.Sphere(), pl.Box()))
    s.wait(.1)
    s.to_wire()
    assert s.sky.node.casts_shadows
    lit = pl.Scene()
    lit.add(pl.Sea(wind=2), pl.Group(pl.Sphere(), pl.Mobject(Light(kind="directional"))))
    lit.wait(.1)
    lit.to_wire()
    assert lit.sky is None
    plain = pl.Scene(sky=pl.ClearSky())
    plain.add(pl.Sphere())
    plain.wait(.1)
    plain.to_wire()
    assert plain.sky.node.casts_shadows


def test_a_sea_that_a_play_brings_in_has_its_sky_and_the_camera_is_left_as_it_was():
    s = pl.Scene(fps=10)
    s.camera.set(look_at=(0, 0, 0), distance=60)
    sea = Sea(4)
    far, asked = s.camera.node.far, sea.point_at((1, 2))
    s.play(pl.FadeIn(sea))
    s.to_wire()
    assert isinstance(s.sky, pl.ClearSky)
    assert s.camera.node.far == far and sea._story.asks[0][2].node.value[0] == 0.0 and len(asked) == 3


def test_a_sea_kept_from_an_earlier_run_is_the_same_sea(tmp_path, monkeypatch) -> None:
    from palladion import results
    from palladion.results.store import Store

    def mine(kx, ky):
        k = np.hypot(kx, ky)
        return .02 * np.exp(-((k - .3) / .12) ** 2) * (k > 0)

    def wire(**kw):
        sea = Sea(wind=7, **kw)
        sea.add_wave(3, at=(4, 5), when=.5)
        s = pl.Scene(fps=10, sky=pl.ClearSky(elevation=.3, clouds=.4, resolution=256))
        s.add(sea, pl.Sphere(radius=.5).always.float_on(sea))
        s.play(sea.animate(run_time=1).set(wind=12))
        return s.to_wire()

    monkeypatch.setattr(results, "_store", lambda f=None: None)
    anew = [wire(foam=foam) for foam in (1.0, .3)] + [wire(spectrum=mine, size=(60, 40))]
    store = Store(tmp_path / "results")
    monkeypatch.setattr(results, "_store", lambda f=None: store)
    first = [wire(foam=foam) for foam in (1.0, .3)] + [wire(spectrum=mine, size=(60, 40))]
    monkeypatch.setattr(W, "figures", lambda *a, **k: pytest.fail("it was kept"))
    monkeypatch.setattr(W, "squeezed", lambda *a, **k: pytest.fail("it was kept"))
    again = [wire(foam=foam) for foam in (1.0, .3)] + [wire(spectrum=mine, size=(60, 40))]
    assert first == anew and again == anew and len(set(anew)) == 3


def went(s, tmp_path, pld_ir) -> np.ndarray:  # noqa: F811
    """How the things that make waves go, as the build finds it: thing by moment by (x, y, how deep, which way)."""
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    built = subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
    assert built.returncode == 0, built.stdout + built.stderr
    package = container.read((tmp_path / "s.pldn").read_bytes())
    nodes = fb.ScenePackage.GetRootAs(package.ir, 0).Composition()
    for i in range(nodes.NodesLength()):
        if nodes.Nodes(i).KindType() == fb.NodeKind.SampledField:
            f = fb.SampledField()
            f.Init(nodes.Nodes(i).Kind().Bytes, nodes.Nodes(i).Kind().Pos)
            if f.Followed() is not None:
                assert f.Followed().Made()
                columns = [fb.ColumnData.GetRootAs(package.resources[f.Columns(k).Data().Index()][1], 0).SinglesAsNumpy() for k in range(2)]
                return np.concatenate([c.reshape(f.Axes(1).Count(), f.Axes(0).Count(), -1) for c in columns], -1)
    raise AssertionError("nothing goes through it")


def test_what_goes_through_a_sea_makes_waves_by_its_own_size(tmp_path, pld_ir):  # noqa: F811
    sea = Sea(3, size=(60, 60))
    boat = pl.Group(pl.Box(6, 2, 1), pl.Box(1, 1, 5).shift((0, 0, 2))).shift((2, 1, .1)).always.float_on(sea, draught=.4)
    turned = pl.Box(4, 2, 1).rotate(math.pi / 2).shift((-9, 0, 0)).always.float_on(sea)
    none, stone = pl.Box(1, 1, 1).always.float_on(sea, wake=0), pl.Sphere(radius=.2).shift((5 * pl.time(), 8, 3))
    s = scene(sea, boat, turned, none, stone)
    sea.feels(stone, wake=2)
    s.play(boat.animate(run_time=1, rate_func=pl.linear).shift((3, 0, 0)))
    said = went(s, tmp_path, pld_ir)
    assert len(said) == 3, "the largest first; what is to have no wake has none"
    # The hull is what lies widest on the water, not the mast; it is as deep as was said, and drifts from where it was placed.
    assert said[0][0] == pytest.approx([2, 1, .4, 1, 0], abs=1e-5) and said[0][-1] == pytest.approx([5, 1, .4, 1, 0], abs=1e-5)
    assert np.diff(said[0][:, 0]) == pytest.approx(3 / (len(said[0]) - 1), abs=1e-5)
    # Which way a length runs is told from how the thing lay when it came to float.
    assert said[1][0][3:] == pytest.approx([1, 0], abs=1e-5)
    assert said[2][:, 0] == pytest.approx(5 * np.linspace(0, 1, len(said[2])), abs=.5)
    assert said[2][:, 2] == pytest.approx(-2.8, abs=.3), "in the air it is above the water"


def test_a_hull_that_turns_says_so(tmp_path, pld_ir):  # noqa: F811
    sea = Sea(3)
    boat = pl.Box(6, 2, 1).always.float_on(sea)
    s = scene(sea, boat)
    s.play(boat.animate(run_time=1, rate_func=pl.linear).rotate(1.0))
    way = went(s, tmp_path, pld_ir)[0][:, 3:]
    assert np.arctan2(way[:, 1], way[:, 0]) == pytest.approx(np.linspace(0, 1, len(way)), abs=1e-3)


@pytest.mark.parametrize("say, says", [
    (lambda sea, x: x.always.float_on(sea, wake=-1), "how much of a wake"), (lambda sea, x: sea.feels(x, wake=0), "a number above 0"),
    (lambda sea, x: sea.feels("whale"), "a thing of the scene"), (lambda sea, x: sea.feels(x.animate), "a thing of the scene"),
])
def test_a_wake_that_cannot_be_is_refused(say, says):
    with pytest.raises((ValueError, TypeError), match=says):
        say(Sea(3), pl.Box(1, 1, 1))
