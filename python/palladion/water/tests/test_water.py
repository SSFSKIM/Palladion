"""The sea: that its spectra are those measured at sea, that what a script asks of it is what is drawn, and what a scene holds."""

from __future__ import annotations

import math
import subprocess
from pathlib import Path

import numpy as np
import pytest

import palladion as pl
from palladion.core import Light
from palladion.core.lighting import _Start
from palladion.expr import _evaluate
from palladion.timeline.tests.test_at_distance import pld_ir  # noqa: F401
from palladion.water import Sea, afloat, riding, wakes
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


def test_what_goes_through_a_sea_makes_waves_by_its_own_size(monkeypatch):
    told = []
    made = wakes.Wakes.__init__
    monkeypatch.setattr(wakes.Wakes, "__init__", lambda self, goers, *a: (told.extend((g.hull, g.much) for g in goers), made(self, goers, *a))[1])
    sea = Sea(3, size=(60, 60))
    boat = pl.Group(pl.Box(6, 2, 1), pl.Box(1, 1, 5).shift((0, 0, 2))).shift((2 + pl.time(), 1, .1)).always.float_on(sea, draught=.4)
    turned = pl.Box(4, 2, 1).rotate(math.pi / 2).shift((-9 + pl.time(), 0, 0)).always.float_on(sea)
    none, stone = pl.Box(1, 1, 1).shift((pl.time(), 0, 0)).always.float_on(sea, wake=0), pl.Sphere(radius=.2).shift((5 * pl.time(), 8, 3))
    s = scene(sea, boat, turned, none, stone)
    sea.feels(stone, wake=2)
    s.to_wire()
    assert len(told) == 3, "the largest first; what is to have no wake has none"
    (hull, much), (across, _), (ball, twice) = told
    assert hull.half == pytest.approx((3, 1), abs=1e-5) and much == 1, "the hull is what lies widest on the water, not the mast"
    assert across.half == pytest.approx((1, 2), abs=1e-4)
    assert ball.high - ball.low == pytest.approx(.4, abs=.01) and twice == 2


def program(*things, **said) -> str:
    """Which of its programs a sea is drawn by with what `things` add to the scene, each a function of it and its sea."""
    sea = Sea(3, size=(60, 60), **said)
    s = scene(sea)
    for add in things:
        add(s, sea)
    s.wait(1)
    s.to_wire()
    return sea._look.node.label


def floats(s, sea, **how):
    s.add(x := pl.Group(pl.Box(3, 1, 1)).always.float_on(sea, **how))
    return x


@pytest.mark.parametrize("paint", ["", "Painted"])
def test_a_sea_is_drawn_by_a_program_that_holds_what_is_in_it_alone(paint):
    """A card keeps room for all that a program could do, so a sea that nothing goes through has none with things' waves in it."""
    said = dict(material=pl.PaintedMaterial("#6b8f86")) if paint else {}

    def felt(s, sea):
        s.add(x := pl.Box(1, 1, 1))
        sea.feels(x)

    def falls(s, sea):
        s.add(ball := pl.Sphere(radius=.2), pl.Liquid(sea, touches=ball, finest=.1, size=(2, 2, 1)))

    assert program(**said) == paint + "Water"
    assert program(felt, **said) == paint + "Stirred"
    assert program(falls, **said) == paint + "Worked"


def test_what_goes_with_the_water_alone_makes_no_waves():
    def held(s, sea):
        s.add(pl.Group(pl.Box(3, 1, 1).always.float_on(sea)).shift((pl.time(), 0, 0)))

    def once(s, sea):
        x = floats(s, sea)
        s.wait(1)
        x.shift((4, 0, 0))

    def fades(s, sea):
        s.play(pl.FadeIn(pl.Box(3, 1, 1).always.float_on(sea)))

    assert program(floats) == program(fades) == program(floats, current=(1, 0)) == "Water"
    goes = [lambda s, sea: floats(s, sea).shift((pl.time(), 0, 0)), lambda s, sea: s.play(floats(s, sea).animate.shift((4, 0, 0))), held, once,
            lambda s, sea: s.add(pl.Box(3, 1, 1).always.float_on(sea).add_updater(lambda m, dt: m.shift((dt, 0, 0)))), lambda s, sea: s.play(floats(s, sea)[0].animate.shift((0, 0, 2)))]
    assert [program(f) for f in goes] == ["Stirred"] * len(goes)
    assert program(lambda s, sea: floats(s, sea, drifts=False)) == "Stirred", "the water goes by it"


@pytest.mark.parametrize("say, says", [
    (lambda sea, x: x.always.float_on(sea, wake=-1), "how much of a wake"), (lambda sea, x: sea.feels(x, wake=0), "a number above 0"),
    (lambda sea, x: sea.feels("whale"), "a thing of the scene"), (lambda sea, x: sea.feels(x.animate), "a thing of the scene"),
])
def test_a_wake_that_cannot_be_is_refused(say, says):
    with pytest.raises((ValueError, TypeError), match=says):
        say(Sea(3), pl.Box(1, 1, 1))


def test_copies_ride_a_sea_by_formulas_of_their_rows():
    """Each row reads the sea's own tiles on the card; a script finds its table as it said it, and one copy can still be asked."""
    sea = Sea(6, size=(80, 80))
    spots = pl.Rows(place=np.array([[0., 0, .1], [5, 2, .1], [-7, 3, .1]]), size=np.array([1., 2, .5]), turn=np.array([0., 1, 2]))
    floes = pl.Copies(pl.Box(2, 1.5, .4), spots).always.float_on(sea)
    held = pl.Copies(pl.Box(1, 1, .2), pl.Rows(place=np.array([[1., 1, 0], [2, 2, 0]]))).always.float_on(sea, drifts=False)
    carts = pl.Copies(pl.Box(1, 1, .2), pl.Rows(place=np.array([[1., 1, 0], [2, 2, 0]]))).always.float_on(lambda x, y: .3 * pl.expr.sin(x))
    mark = pl.Sphere(radius=.1).always.move_to(floes[1])
    s = scene(sea, floes, held, carts, mark)
    s.wait(1)
    columns = spots.table.columns
    wire = s.to_wire()
    assert s.to_wire() == wire and wire.count(b"afloat") == 2
    assert spots.table.columns is columns and floes.node.by["place"] == "place"


LOOK = Path(__file__).parents[2] / "shader/tests/look/look.slang"


def placed(copies, row: int) -> np.ndarray:
    """The 3 by 4 matrix by which a row's copy is drawn while its scene is written, where all of it is numbers at the start."""
    from palladion.expr import Op
    from palladion.mobject.pose import _world

    M, b = _world(copies.node)
    table = copies.rows.table
    columns = {c.name: c for c in table.columns}

    def leaf(e):
        if e.op == Op.Column:
            return float(table.columns[e.owner.column].values[row, e.owner.component])
        if e.op == Op.Read and e.owner.node is copies.node:
            j, k = e.owner.component % 4, e.owner.component // 4
            return float(b[j] if k == 3 else M[j, k])
        return 0.0 if e.op == Op.Time else None

    def of(name: str) -> list:
        c = columns[copies.node.by[name]]
        return c.values[row].tolist() if c.formula is None else [_evaluate(v) for v in pl.expr.replace_leaves(c.formula, leaf)]

    x, y, z, w = of("turn")
    assert x * x + y * y + z * z + w * w == pytest.approx(1, abs=1e-6)
    R = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                  [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                  [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
    return np.column_stack([M @ R * of("size")[0], M @ of("place") + b])


def written(s, look) -> object:
    """What `look()` finds after `riding.place`, as a scene is written."""
    riding.place(s)
    try:
        return look()
    finally:
        riding.taken_away(s)


@pytest.mark.parametrize("change", [
    lambda c: c, lambda c: c.scale(1.7).rotate(.6).shift((3, -1, .2)), lambda c: c.rotate(.5, axis=pl.RIGHT).rotate(.4), lambda c: c.flip(pl.UP).shift((1, 2, 0)),
    lambda c: c.stretch(-1, 0).scale(2), lambda c: pl.Group(c).scale(.5).rotate(1.0)])
def test_a_row_afloat_lies_as_the_surface_does_whatever_the_whole_was_turned_by(change):
    def water(x, y):
        return .2 * x * x + .3 * pl.expr.sin(y)

    c = pl.Copies(pl.Box(1.2, .8, .3), pl.Rows(place=np.array([[0., 0, 0], [2, 1, .3]]), size=np.array([1., 1.5]), turn=np.array([.3, 1.1])))
    change(c)
    still = placed(c, 1)
    c.always.float_on(water)
    s = scene(Sea(4), c)
    got = written(s, lambda: placed(c, 1))
    size = np.cbrt(abs(np.linalg.det(still[:, :3])))
    x, y, h = *still[:2, 3], .5 * 1.2 * size
    lean = [float(_evaluate(water(x + a, y + b) - water(x - a, y - b))) / (2 * h) for a, b in ((h, 0.0), (0.0, h))]
    a, b = -math.atan(lean[0]), math.atan(lean[1])
    turn = np.array([[1, 0, 0], [0, math.cos(b), -math.sin(b)], [0, math.sin(b), math.cos(b)]]) @ [[math.cos(a), 0, math.sin(a)], [0, 1, 0], [-math.sin(a), 0, math.cos(a)]]
    assert got[:, :3] == pytest.approx(turn @ still[:, :3], abs=1e-6)
    assert got[:, 3] == pytest.approx([x, y, _evaluate(water(x, y))] + turn @ [0, 0, still[2, 3]], abs=1e-6)


def test_a_stretched_fleet_stands_where_the_water_is_and_two_share_a_table():
    rows = pl.Rows(place=np.array([[0., 1, 0], [2, 3, 0]]), size=np.ones(2), turn=np.zeros(2))
    one, two = (pl.Copies(pl.Box(1, 1, .2), rows) for _ in range(2))
    one.stretch(2, 1, about_point=(0, 0, 0))
    two.shift((5, 0, 0))
    for c in (one, two):
        c.always.float_on(lambda x, y: .1 * x)
    s = scene(Sea(4), one, two)
    M = written(s, lambda: [placed(c, 1)[:, 3] for c in (one, two)])
    assert M[0] == pytest.approx([2, 6, .2]) and M[1] == pytest.approx([7, 3, .7])
    assert [c.name for c in rows.table.columns] == ["place", "size", "turn"]


def test_what_is_told_of_one_copy_is_where_it_is_drawn():
    c = pl.Copies(pl.Box(4, 1, .2), pl.Rows(place=np.array([[0., 0, 1], [3, 0, 1]]), size=np.array([1., 2]))).scale(1.5)
    c.always.float_on(lambda x, y: .02 * y**3 + .1 * x)
    at = c[1].get_center()
    s = scene(Sea(4), c, pl.Sphere(radius=.1).move_to(at))

    def look():
        from palladion.core import nodes as N
        from palladion.expr import Op

        drawn = placed(c, 1)
        world = c.node.scale, c.node.translation
        def leaf(e):
            if e.op != Op.Read:
                return None
            k, node = e.owner.component, e.owner.node
            if node is c.node:
                return float(world[1][k % 4] if k >= 12 else world[0][k % 4] * (k // 4 == k % 4))
            return pl.expr.replace_leaves([pl.expr.lift(node.value[k])], leaf)[0]

        return drawn[:, 3], [_evaluate(v) for v in pl.expr.replace_leaves([pl.expr.lift(v) for v in at], leaf)]

    drawn, told = written(s, look)
    assert told == pytest.approx(drawn, abs=1e-9) and abs(told[1]) > .1


def test_one_copy_goes_by_waves_said_after_it_was_asked_for():
    def told(late: bool) -> list[str]:
        sea = Sea(6, size=(80, 80))
        c = pl.Copies(pl.Box(1, 1, .2), pl.Rows(place=np.array([[1., 1, 0], [2, 2, 0]]))).always.float_on(sea)
        if not late:
            sea.add_wave(2, at=(2, 2), when=1)
        mark = pl.Sphere(radius=.1).always.move_to(c[1])
        if late:
            sea.add_wave(2, at=(2, 2), when=1)
        s = scene(sea, c, mark)
        mine = {a for a, _ in riding._told.values() if a.how is c.__dict__["_rides"]}
        got = written(s, lambda: [repr(v) for ask in mine for v in ask.answered()])
        s.to_wire()
        return got

    assert told(True) == told(False) != []


@pytest.mark.parametrize("drawn", [True, False])
def test_copies_bring_the_sea_they_ride_on_though_nothing_draws_its_leaning(drawn):
    """A look of the author's reads no slopes, and a sea may be there to move things only."""
    sea = Sea(6, size=(80, 80), material=pl.ShaderMaterial(LOOK, "Stone") if drawn else None)
    c = pl.Copies(pl.Box(1, 1, .2), pl.Rows(place=np.array([[1., 1, 0], [2, 2, 0]]))).always.float_on(sea)
    s = scene(sea, c) if drawn else pl.Scene()
    if not drawn:
        s.add(c)
        s.wait(1)
    wire = s.to_wire()
    assert b"afloat" in wire and s.to_wire() == wire


@pytest.mark.parametrize("ask, said", [
    (lambda: pl.Copies(pl.Sphere(), pl.Rows(place=np.zeros((2, 3)))).float_on(Sea(), draught=1), "at once"),
    (lambda: pl.Copies(lambda r: pl.PointSource(), pl.Rows(place=np.zeros((2, 3)))).float_on(Sea()), "points of light"),
])
def test_what_copies_cannot_do_afloat_is_said(ask, said):
    with pytest.raises(TypeError, match=said):
        ask()
