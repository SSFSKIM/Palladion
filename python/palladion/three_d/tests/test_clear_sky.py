"""The sky in the open air: its colours by the height of its sun, where the sun stands, and what of it a scene holds."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as pl
from palladion.core import sky_suns
from palladion.core.lighting import _Start
from palladion.three_d import air_light

D = pl.DEGREES
TOWARDS = 2 * 64  # the column over the sun in a picture of 64 rows


def test_the_sky_is_blue_above_by_day_and_warm_where_the_sun_goes_down():
    noon, evening = (air_light.sky(64, el * D, 1.0, 0.0, 0) for el in (50, 2))
    assert noon[5, 0, 2] > 1.5 * noon[5, 0, 0]
    assert noon[-1, 0] @ sky_suns.LUMINANCE > noon[5, 0] @ sky_suns.LUMINANCE, "paler and brighter at the horizon"
    assert evening[-2, TOWARDS, 0] > 3 * evening[-2, TOWARDS, 2]
    sun = air_light.sun_through(2 * D, 1.0)
    assert sun[0] > 2 * sun[1] > 4 * sun[2] > 0
    assert air_light.sun_through(-3 * D, 1.0).max() == 0, "it has set"


def test_clouds_cover_as_much_as_was_said():
    x, y = np.meshgrid(np.linspace(-140, 140, 500), np.linspace(-140, 140, 500))
    covered = [float((air_light.thickness(x, y, c, 3) > .05).mean()) for c in (0.0, .3, .6, 1.0)]
    assert covered[0] == 0 and covered[3] > .95
    assert covered[1] == pytest.approx(.3, abs=.15) and covered[2] == pytest.approx(.6, abs=.15)


@pytest.mark.parametrize("said, at", [(dict(from_camera=0), -90), (dict(from_camera=90 * D), 0), (dict(from_camera=180 * D), 90), (dict(azimuth=30 * D), 30)])
def test_the_sun_stands_where_it_was_said(said, at):
    s = pl.Scene(fps=10, sky=pl.ClearSky(elevation=20 * D, **said))
    s.camera.set(azimuth=-90 * D)
    s.add(pl.Sphere())
    s.wait(.2)
    s.to_wire()
    sun = s.sky.suns[0].node
    x, y, z, w = (float(v) for v in sun.rotation)
    to = np.array([2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)])
    turn = float(s.sky.node.angle)
    to = np.array([to[0] * math.cos(turn) - to[1] * math.sin(turn), to[0] * math.sin(turn) + to[1] * math.cos(turn), to[2]])
    assert to == pytest.approx([math.cos(at * D) * math.cos(20 * D), math.sin(at * D) * math.cos(20 * D), math.sin(20 * D)], abs=1e-6)


def test_a_scene_has_the_same_light_at_every_hour_until_it_is_told_otherwise():
    for el in (60, 20, 4, -3):
        sky = pl.ClearSky(elevation=el * D)
        floor = sky_suns.facing(np.asarray(sky.node.picture, np.float32)) @ sky_suns.LUMINANCE * float(sky.node.illuminance)
        floor += sum(float(_Start().at_start(n.node.illuminance)) for n in sky.suns) * max(math.sin(el * D), 0)
        assert .5 < floor < 4.5, el
    assert not pl.ClearSky(elevation=-3 * D).suns


def test_its_parts_are_said_as_a_skys():
    sky = pl.ClearSky(diffuse=.5, specular=0)
    start = _Start().at_start
    said = [v if isinstance(v, (int, float)) else start(v) for n in (sky.node, sky.suns[0].node) for v in (n.diffuse, n.specular)]
    assert said == [.5, 0, .5, 0]


def test_a_day_outside_and_a_sunset_go_by_a_word():
    with pytest.raises(ValueError, match="its own sun"):
        pl.Scene(sky="clear", light="evening")
    for word, stated in (("clear", pl.ClearSky()), ("sunset", pl.ClearSky(elevation=3 * D))):
        sky = pl.Scene(sky=word).sky
        assert isinstance(sky, pl.ClearSky) and (np.asarray(sky.node.picture) == np.asarray(stated.node.picture)).all(), word


@pytest.mark.parametrize("said, says", [(dict(elevation=30), "in radians"), (dict(clouds=2), "clouds"), (dict(azimuth=0, from_camera=0), "not both")])
def test_what_is_refused(said, says):
    with pytest.raises(ValueError, match=says):
        pl.ClearSky(**said)


def test_a_sky_that_no_word_names_says_which_do():
    with pytest.raises(ValueError, match="'clear' and 'sunset'"):
        pl.Scene(sky="noon")
    assert not isinstance(pl.Scene(sky="#88aacc").sky, pl.ClearSky)
