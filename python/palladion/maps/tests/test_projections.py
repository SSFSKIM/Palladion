"""Flat maps: what a formula has to be, and where maps about a point put places."""

import math
import re

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.maps import areas, atlas, charts, looking, outline
from palladion.maps import projection as pr

PLACES = np.radians([(0, 0), (120, 35), (-70, -50), (20, 89), (179, -3), (-179, 60)])


def test_a_formula_is_the_same_in_numbers_and_as_an_expression() -> None:
    for name, p in charts.MAPS.items():
        for x, y in PLACES:
            if p.about:
                assert float(p.at(X.lift(y + 1.6))) == pytest.approx(float(p.at(y + 1.6)), rel=1e-12), name
            else:
                assert [float(v) for v in p(X.lift(x), X.lift(y))] == pytest.approx(p(x, y), rel=1e-12, abs=1e-12), name


def test_the_slang_of_a_formula_gives_its_numbers() -> None:
    """What is written for the graphics card is read here as Python, line by line."""
    names = dict(sin=math.sin, cos=math.cos, tan=math.tan, asin=math.asin, acos=math.acos, atan=math.atan, exp=math.exp, log=math.log, sqrt=math.sqrt, max=max, min=min, abs=abs,
                 clamp=lambda v, a, b: min(max(v, a), b), float2=lambda *v: v)
    for name, p in charts.MAPS.items():
        for x, y in PLACES:
            here = dict(names, x=x, y=y) if not p.about else dict(names, x=min(abs(x), p.ends[1]))
            if not p.about:
                here["y"] = min(max(y, p.ends[0]), p.ends[1])
            for line in p.slang("f").splitlines()[1:-1]:
                line = re.sub(r"^\s*(const (float|bool) )?|;$", "", line)
                line = re.sub(r"= (\w+) \? (.+) : (.+)$", r"= \2 if \1 else \3", line)
                if line.startswith("return"):
                    got = eval(line[7:], here)  # noqa: S307 - our own text
                else:
                    exec(line, here)  # noqa: S102
            assert got == pytest.approx(p(x, y) if not p.about else p.at(abs(x)), rel=1e-6, abs=1e-6), name


@pytest.mark.parametrize("said, why", [
    (dict(formula=lambda x, y: (x, X.log(X.tan(math.pi / 4 + y / 2)))), "latitudes="), (dict(formula=lambda x, y: (-x, y)), "folds"), (dict(formula=lambda x, y: (x, abs(y))), "folds"),
    (dict(formula=lambda x, y: (x + X.where(x > .5, 1, 0), y)), "is cut"), (dict(formula=lambda x, y: x), "two"), (dict(formula=lambda x, y: (x * P.time(), y)), "changes in time"),
    (dict(distance=X.tan), "reach="), (dict(distance=X.sin), "reach="), (dict(distance=lambda c: c + 1), "0 in the middle")])
def test_what_is_no_map_is_refused_with_the_word_that_mends_it(said, why) -> None:
    with pytest.raises(ValueError, match=why):
        P.Projection(**said)


def test_names_of_maps() -> None:
    assert P.WorldMap("lambert azimuthal equal area").projection == "azimuthal equal area" and P.WorldMap("peters").projection == "gall peters"
    own = P.Projection(lambda lon, lat: (lon * X.cos(lat), lat))
    assert P.WorldMap(own).projection is own
    with pytest.raises(ValueError, match="did you mean 'robinson'.*P.Projection"):
        P.WorldMap("robinsons")


def test_every_place_is_as_far_from_the_middle_as_it_is_on_the_earth() -> None:
    world = P.WorldMap("azimuthal equidistant", middle="Seoul")
    size, o = world._shared.last["size"], areas.ball(np.array(P.Place("Seoul").radians))
    for name in ("Tokyo", "Paris", "Sydney", "New York", "Buenos Aires"):
        at = np.array(P.Place(name).radians)
        x, y = (float(v[0]) for v in world._places_at(at[None]))
        assert math.hypot(x, y) == pytest.approx(size * math.acos(areas.ball(at) @ o), rel=1e-4), name
    x, y = world._places_at(np.array([[P.Place("Seoul").radians[0], 1.2]]))
    assert abs(float(x[0])) < 1e-6 < float(y[0])  # north of it is up
    assert world.width == pytest.approx(world.height, rel=1e-4) and world.height == pytest.approx(7, abs=.01)


def test_the_middle_left_out_is_the_north_pole() -> None:
    for middle, below in ((None, 0), (127, 127)):
        world = P.WorldMap("azimuthal equal area", middle=middle)
        x, y = world._places_at(np.radians([[below, 90], [below, 40], [below + 90, 40]]))
        assert np.hypot(x[0], y[0]) < 1e-6 and abs(x[1]) < 1e-6 and y[1] < 0 and x[2] > 0 and abs(y[2]) < 1e-6
    south = P.WorldMap("stereographic", middle=P.Place(lat=-90, lon=0))
    assert np.allclose(south._places_at(np.radians([[0, -90]])), 0, atol=1e-6)


def view(share: float, about, look, **said) -> pr.View:
    return pr.view(**dict(lon=look[0], lat=look[1], size=3.0, tilt=0.0, roll=0.0, shares={"azimuthal equidistant": share}, cut=0.0, eye=looking.EYE, half=(7.1, 4.0), error=looking.ERROR,
                          ball=False, about=about) | said)


def test_a_map_about_a_point_begins_as_the_globe() -> None:
    look, about = np.radians((30, 20)), tuple(np.radians((127, 37)))
    globe = pr.view(lon=look[0], lat=look[1], size=3.0, tilt=.2, roll=.3, shares={}, cut=0.0, eye=looking.EYE, half=(7.1, 4.0), error=looking.ERROR, ball=True)
    opens = view(0.0, about, look, tilt=.2, roll=.3)
    at = np.radians([(30, 20), (50, 0), (10, 50), (80, -10)])
    a, b = pr.seen(globe, pr.placed(globe, *at.T)), pr.seen(opens, pr.placed(opens, *at.T))
    assert np.allclose(a[:2], b[:2], atol=1e-9)


def test_what_is_looked_at_stands_still_as_a_map_opens() -> None:
    about, look = tuple(np.radians((127, 37))), np.radians((10, 50))
    for share in (0.0, .3, .8, 1.0):
        v = view(share, about, look)
        x, y, _ = pr.seen(v, pr.placed(v, *look))
        assert (float(x), float(y)) == pytest.approx((0, 0), abs=1e-6), share


def test_land_opposite_to_the_middle_goes_out_to_the_edge() -> None:
    antarctica = atlas.atlas("KO").rings("ATA")
    assert antarctica.turns.any()
    about = outline.about_points(antarctica, [(0.0, math.pi / 2)])
    assert not about.turns.any() and len(about) == len(antarctica) + 1 and about.at[about.starts[-2]:, 1].max() < math.radians(-89.9)
    assert len(outline.about_points(antarctica, [tuple(np.radians((127, 37)))])) == len(antarctica)  # there the sea is opposite
    world = P.WorldMap("azimuthal equidistant")
    x, y = np.concatenate(world["Antarctica"]._shape()).T
    assert np.hypot(x, y).max() == pytest.approx(world.width / 2, abs=.01)


def test_from_one_kind_of_map_to_the_other_it_goes_through_the_globe() -> None:
    scene, earth = P.Scene(), P.WorldMap("robinson", graticule=True)
    scene.add(earth, earth.pin("Seoul", P.Square(.1)), earth.route("Seoul", "Paris"), earth.dots(["Seoul", "Paris"]))
    scene.play(earth.animate.set(projection="azimuthal equidistant", middle="Seoul"))
    scene.play(earth.animate.set(middle="Paris"))
    assert scene.to_wire()
    a, b = (P.WorldMap(n, middle="Seoul") for n in ("robinson", "azimuthal equidistant"))
    a, b = ({looking.share(n): 0.0 for n in ("robinson", "azimuthal equidistant")} | w._shared.last for w in (a, b))
    way = looking.ways({k: np.float64(v) for k, v in a.items()}, b, "robinson", "azimuthal equidistant", (128 / 9, 8.0), through=True)
    laid = [[float(way[looking.share(n)](r)) for n in ("robinson", "azimuthal equidistant")] for r in (0, .25, .5, .75, 1)]
    assert np.allclose(laid, [[1, 0], [.5, 0], [0, 0], [0, .5], [0, 1]], atol=1e-6)
    assert float(way["size"](.5)) > 2 and float(way["size"](1.0)) == pytest.approx(b["size"])


def test_a_map_about_a_point_stays_one_while_it_is_looked_at_elsewhere() -> None:
    said = [P.WorldMap("stereographic", middle=100, look_at=look)._shared.last for look in (None, "Norway")]
    assert not looking.through_globe(*said, "stereographic", "stereographic")
    other = P.WorldMap("stereographic", middle="Seoul")._shared.last
    assert looking.through_globe(said[0], other, "stereographic", "stereographic") and looking.through_globe(said[0], other, "robinson", "stereographic")
    assert not looking.through_globe(said[0], other, "globe", "stereographic")
