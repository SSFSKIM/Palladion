"""What lies under a map's borders: what an author gives, and what the shader is given of it."""

import numpy as np
import pytest

import palladion as P
from palladion.maps import ground, looking


def _numbers(rows=18, columns=36):
    lat = 90 - (np.arange(rows) + .5) * 180 / rows
    lon = (np.arange(columns) + .5) * 360 / columns - 180
    return lat[:, None] + lon[None] / 1000


def _at(field, lon, lat):
    return float(field._field.values(0, (lon, lat), field.moment.value if field._field.step else 0.0)[0])


def test_numbers_lie_where_their_rows_and_columns_say() -> None:
    whole = P.GroundField(_numbers())
    assert _at(whole, 35.0, 45.0) == pytest.approx(45.035, abs=1e-3)
    assert _at(whole, 180.0, 5.0) == pytest.approx(5.0, abs=1e-3)  # halfway from the last column to the first
    south_first = P.GroundField(_numbers()[::-1], lat=(-85, 85), lon=(-175, 175))
    assert _at(south_first, 35.0, 45.0) == pytest.approx(45.035, abs=1e-3)
    from_greenwich = P.GroundField(np.roll(_numbers(), 18, axis=1), lon=np.arange(5, 360, 10))
    assert _at(from_greenwich, 325.0, 45.0) == pytest.approx(44.965, abs=1e-3)
    again = np.concatenate([_numbers(), _numbers()[:, :1]], axis=1)
    assert P.GroundField(again, lon=(-175, 185))._field.axes[0].count == 36  # its last column is its first


def test_what_is_no_grid_of_the_earth_is_refused() -> None:
    with pytest.raises(ValueError, match="rows by columns"):
        P.GroundField(np.zeros(5))
    with pytest.raises(ValueError, match="evenly"):
        P.GroundField(_numbers(4, 4), lat=(80, 40, 10, -80))
    with pytest.raises(ValueError, match="180 at most"):
        P.GroundField(_numbers(4, 4), lat=(180, -180))
    with pytest.raises(ValueError, match="no number"):
        P.GroundField(np.full((4, 4), np.nan))
    with pytest.raises(ValueError, match="box="):
        P.GroundPicture(np.zeros((2, 2, 4), np.uint8), box=(10, 0, 5, 20))


def test_a_place_without_a_number_is_a_hole() -> None:
    a = _numbers()
    a[:4] = np.nan
    f = P.GroundField(a, color_range=(-90, 90))
    assert f.holes and f.span == (-90, 90)
    assert f._field.values(0, (0.0, 75.0))[1] == 0 and f._field.values(0, (0.0, 0.0))[1] == 1
    assert not P.GroundField(_numbers()).holes


def test_moments_follow_a_tracker() -> None:
    f = P.GroundField(np.stack([_numbers(), _numbers() + 10]))
    f.moment.set_value(.5)
    assert float(f._field.values(0, (5.0, 5.0), .5)[0]) == pytest.approx(10.005, abs=1e-3)


def test_the_land_is_there_under_a_ground_and_a_coloured_country_over_it() -> None:
    earth = P.Globe()
    korea, japan = earth["Korea"], earth["Japan"]
    korea.set_fill(P.RED)
    before = len(earth._others())
    part = earth.lay(P.GroundField(_numbers()))
    assert earth.ground is part and part in earth._earth._submobjects
    assert earth._earth._submobjects.index(part) < earth._earth._submobjects.index(earth.countries)
    assert korea.get_fill_opacity() == 1 and japan.get_fill_opacity() == 0
    assert len(earth._emptied._lines()) == len(earth.atlas.rings("KOR")) + len(earth.atlas.rings("JPN")) and len(earth._others()) == before
    earth["Brazil"].set_fill(P.GREEN)
    assert earth["Brazil"].get_fill_opacity() == .6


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
