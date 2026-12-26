"""What lies under a map's borders: what an author gives, and what the shader is given of it."""

import numpy as np
import pytest

import palladion as P
from palladion.maps import ground, looking


def _numbers(rows=18, columns=36):
    lat = 90 - (np.arange(rows) + .5) * 180 / rows
    lon = (np.arange(columns) + .5) * 360 / columns - 180
    return lat[:, None] + lon[None] / 1000


def _field(numbers=None, **kw):
    return P.Field(_numbers() if numbers is None else numbers, **(dict(y=(85, -85), x=(-175, 185), wrap="x") | kw))


def test_what_is_no_grid_of_the_earth_is_refused() -> None:
    with pytest.raises(ValueError, match="degrees"):
        P.Globe(ground=P.Field(_numbers(4, 4), y=(180, -180), x=(0, 90)))
    with pytest.raises(ValueError, match="two axes"):
        P.Globe(ground=P.Field(np.arange(5.), x=(0, 4)))
    with pytest.raises(TypeError, match="P.FieldPaint"):
        P.Globe(ground=_numbers())
    with pytest.raises(ValueError, match="box="):
        P.GroundPicture(np.zeros((2, 2, 4), np.uint8), box=(10, 0, 5, 20))


def test_a_ground_follows_the_paint_it_is_made_of() -> None:
    heat = P.Field.from_samples(1, np.stack([_numbers(), _numbers() + 10]), y=(85, -85), x=(-175, 185), wrap="x")
    paint = P.FieldPaint(heat, palette="coolwarm", color_range=(-4, 4))
    scene, earth = P.Scene(), P.Globe(ground=paint)
    laid = earth.ground.get_fill_color()
    assert "EarthNumbers" in repr(laid) and laid.fields["span"][0].node.parent is not paint.fields["span"][0].node.parent
    scene.add(earth)
    scene.play(heat.animate.set(time=1), paint.animate.set(color_range=(-8, 8)), run_time=1)
    scene.to_wire()


def test_the_land_is_there_under_a_ground_and_a_coloured_country_over_it() -> None:
    earth = P.Globe()
    korea, japan = earth["Korea"], earth["Japan"]
    korea.set_fill(P.RED)
    before = len(earth._others())
    part = earth.lay(_field())
    assert earth.ground is part and part in earth._earth._submobjects
    assert earth._earth._submobjects.index(part) < earth._earth._submobjects.index(earth.countries)
    assert korea.get_fill_opacity() == 1 and japan.get_fill_opacity() == 0
    assert len(earth._emptied._lines()) == len(earth.atlas.rings("KOR")) + len(earth.atlas.rings("JPN")) and len(earth._others()) == before
    earth["Brazil"].set_fill(P.GREEN)
    assert earth["Brazil"].get_fill_opacity() == .6


def test_a_coast_is_drawn_over_numbers_and_the_net_over_the_ground() -> None:
    world = P.WorldMap("equal earth", ground=P.FieldPaint(P.Field(np.zeros((4, 8)), y=(67, -67), x=(-157, 158))), graticule=True)
    parts = world._earth._submobjects
    assert parts.index(world.ground) < parts.index(world.graticule) < parts.index(world.borders) and world.coast in parts
    assert P.WorldMap("equal earth").__dict__.get("_coast") is None


def test_a_line_of_a_country_is_there_once_it_is_given_one() -> None:
    korea = P.Globe()["Korea"]
    assert korea.get_stroke_opacity() == 0
    korea.set_stroke(P.WHITE, 3)
    assert korea.get_stroke_opacity() == 1 and korea.get_stroke_width() == 3


def test_a_relief_is_taken_as_fine_as_the_film_shows_it(tmp_path) -> None:
    grey = np.full((600, 1200), 200, np.uint8)
    grey[:, 500:520] = 90
    picture = np.dstack([grey] * 3 + [np.full_like(grey, 255)])
    r = ground._Relief(P.GroundPicture(picture))
    earth = P.Globe()
    r.paint(earth)
    r.ready(looking.finest_seen([dict(size=3.0)]))
    held = r._paint.node.textures["picture"]
    assert held.shape == (600, 400 + 2 * ground.PAD, 4)
    assert (held[0, ground.PAD:-ground.PAD, 1] == grey[0, 400:800]).all()  # the middle third is the green
    assert held[0, 0, 0] == grey[0, -ground.PAD]  # beside the western third lies the eastern
    r.ready(looking.finest_seen([dict(size=3.0)]) * 9)
    assert r._paint.node.textures["picture"].shape[0] == 300
