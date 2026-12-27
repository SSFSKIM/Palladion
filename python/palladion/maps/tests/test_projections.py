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
    P.Projection(lambda x, y: (x * (1 - .1 * y ** 2) + .01 * y ** 3 + .001 * (y / 1.57) ** 17, y + .02 * (2 + y) ** -1.0), _name="powers")
    for name, p in charts.MAPS.items():
        for x, y in PLACES:
            here = dict(names, x=x, y=y) if not p.about else dict(names, x=min(abs(x), p.ends[1]))
            if not p.about:
                here["y"] = min(max(y, p.ends[0]), p.ends[1])
            for line in p.slang("f").split("\n}")[0].splitlines()[1:]:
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
    (dict(distance=X.tan), "reach="), (dict(distance=X.sin), "reach="), (dict(distance=lambda c: c + 1), "0 in the middle"),
    (dict(distance=lambda c: c ** 2), "evenly"), (dict(distance=lambda c: c * 0), "evenly"), (dict(distance=lambda c: 2 * X.tan(c / 2), reach=2.8), "to open into"), (dict(formula=lambda x, y: (x, 3 * y)), "to open into"),
    (dict(formula=lambda x, y: (x, y + X.where(y > 0, 1, 0))), "is cut")])
def test_what_is_no_map_is_refused_with_the_word_that_mends_it(said, why) -> None:
    with pytest.raises(ValueError, match=why):
        P.Projection(**said)


def test_the_way_back_from_a_cone_begins_near_its_place() -> None:
    cone = P.Projection(lambda x, y: ((2 - y) * X.sin(.6 * x), 2 - (2 - y) * X.cos(.6 * x)), latitudes=(-60, 85))
    box, c = cone.start
    x, y = np.radians([100.0, -70.0]), np.radians([50.0, -20.0])
    assert np.abs(charts._powers(*charts._in(box, *cone(x, y))) @ c - np.c_[x, y]).max() < .1
    text = cone.slang("cone")
    env = {"float2": lambda a, b: np.array([a, b]), "clamp": np.clip, "p": type("p", (), dict(zip("xy", (float(v) for v in cone(x[0], y[0])))))}
    for line in text[text.index("cone_start"):].splitlines()[1:-1]:
        line = line.strip().rstrip(";").removeprefix("const float ").removeprefix("float2 ")
        if line.startswith("u ="):
            u, v = line.split(", v = ")
            exec(f"{u}; v = {v}", env)  # noqa: S102 - our own text
        elif line.startswith("return"):
            assert eval(line[7:], env) == pytest.approx([x[0], y[0]], abs=.1)  # noqa: S307
        else:
            exec(line, env)  # noqa: S102
    assert charts.MAPS["winkel tripel"].start is None and all(p.found for n, p in charts.MAPS.items() if n in charts.OURS and not p.about) and cone.found


def test_a_formula_whose_way_back_is_not_found_is_drawn_without_a_ground() -> None:
    assert not P.Projection(lambda x, y: (X.atan(4.4 * (x - .03)), y)).found
    steep = P.Projection(lambda x, y: (X.atan(50 * x), y), latitudes=(-60, 85))
    assert P.WorldMap(steep).dots("Seoul")._still()
    with pytest.raises(ValueError, match="without them"):
        P.WorldMap(steep, relief=True)
    assert P.Projection(distance=lambda c: c, reach=.004)


def test_land_and_sea_are_not_exchanged_where_a_sheet_ends_in_an_arc() -> None:
    cone = P.Projection(lambda x, y: ((1.9 - y) * X.sin(.6 * x), 1.3 - (1.9 - y) * X.cos(.6 * x)), latitudes=(-40, 85))
    world = P.WorldMap(cone)
    lines = atlas.atlas().rings(atlas.country("Antarctica"))
    data, starts = outline.sheet_rows(lines, None, [0.0])
    x, y, _ = outline.sheet_formula(world._still()[0])[0](*data.T.astype(float))
    assert lines.turns.any() and all(abs(areas.area(np.c_[x[a:b], y[a:b]])) < .05 for a, b in zip(starts, starts[1:]))


def test_between_two_maps_about_a_point_what_both_show_stays() -> None:
    assert float(pr.reach_of({"gnomonic": .5, "stereographic": .5})) == pytest.approx(math.radians(100))
    assert float(pr.reach_of({})) == pytest.approx(math.pi) and float(pr.reach_of({"gnomonic": 1 / 3})) == pytest.approx(math.radians(70))


def test_what_lies_beyond_a_map_is_out_of_sight() -> None:
    for name, there, gone in (("gnomonic", "Seoul", "Brazil"), (P.Projection(lambda x, y: (x, y), latitudes=(-50, 50)), "Seoul", P.Place(lat=70, lon=20))):
        world = P.WorldMap(name)
        assert len(world.dots(there)._still()) == 1 and not world.dots(gone)._still(), name


def test_the_place_opposite_is_on_an_opening_cone_only_where_the_sheet_reaches_it() -> None:
    cone = P.Projection(lambda x, y: ((2 - y) * X.sin(.6 * x), 2 - (2 - y) * X.cos(.6 * x)), latitudes=(-60, 85))
    for w in (.3, .6, .9, 1.0):
        k = max(1 - w, pr.FLAT)
        x, y = np.meshgrid(np.linspace(-math.pi, math.pi, 361), np.linspace(-math.pi / 2, math.pi / 2, 181))
        a, b = pr.chart({cone.name: w}, x, y)
        c = np.cos(k * b)
        n = c * np.sin(k * a / c), np.sin(k * b), c * np.cos(k * a / c)
        for e in np.random.default_rng(1).normal(size=(40, 3)):
            e /= np.linalg.norm(e)
            near = np.degrees(np.arccos(np.clip(-sum(p * q for p, q in zip(n, e)), -1, 1)).min())
            there = float(pr._opposite({cone.name: w}, k, tuple(e), 0.0)[1][2])
            if not .5 < near < 3:
                assert there == (near < 1), (w, e, near)


def test_a_copy_has_the_ground_of_its_own_map() -> None:
    from palladion.maps.ground import view_of

    world = P.WorldMap("mercator", relief=True)
    world.set(projection="robinson")
    flats = world._shared.flats
    assert view_of(world, still=True)["shares"][flats.index("robinson")] == 1.0 and sum(view_of(world, still=True)["shares"]) == 1.0


def test_a_border_near_the_opposite_place_is_as_round_in_a_film_of_both_kinds() -> None:
    line = areas.Lines(np.radians([(170.0, -89), (90, -89)]), np.array([np.inf, np.inf]), np.radians([(170.0, -89), (90, -89)]), np.array([0, 2]), False)
    data, starts = outline.both_rows(line, None, [0.0], [(0.0, math.pi / 2)])
    kinds = data[starts[:-1].astype(int), -1]
    assert sorted(set(kinds)) == [1, 2] and np.diff(starts)[kinds == 2].max() > 20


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


def test_a_disc_opens_without_growing_beyond_both_its_ends() -> None:
    near = P.Projection(distance=lambda c: X.log(1 + 4 * c))
    for before, after in (("globe", near), ("globe", "azimuthal equidistant"), (near, "equal earth")):
        world = P.WorldMap(before, middle="Seoul", look_at="Seoul" if before == "globe" else None)
        world.set(projection=after, look_at=None, middle="Seoul" if before == "globe" else 0)
        way = world._shared.views
        round_ = [v["size"] * float(looking._edge(v)) for v in way if any(pr.is_about(n) for n, w in looking.shares_of(v).items() if w > 0) or before == "globe"]
        assert len(round_) > 0 and max(round_) < 1.02 * max(4.2, round_[0], round_[-1]), (before, after)


def test_a_film_of_many_maps_is_built() -> None:
    scene = P.Scene()
    world = P.Globe(look_at="Seoul")
    scene.add(world)
    for said in (dict(projection="azimuthal equidistant", middle="Seoul"), dict(projection="robinson", middle=127, look_at=None), dict(projection="gnomonic", middle=0)):
        scene.play(world.animate.set(**said), run_time=.2)
    assert scene.to_wire()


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
