"""The sea: that its spectra are those measured at sea, that what a script asks of it is what is drawn, and what a scene holds."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as pl
from palladion.core import Light
from palladion.core.lighting import _Start
from palladion.expr import _evaluate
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
        got = [float(_Start().at_start(v)) for v in afloat.carried([(waves, [(1.0, 0.0)])], 0.0, y)][:3]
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
