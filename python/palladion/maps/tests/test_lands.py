"""Lands of an author's own: from outlines to borders and back, and on a map."""

import json
import math

import numpy as np
import pytest

import palladion as P
from palladion.maps import areas
from palladion.maps.world_map import WorldMap

NORTH, SOUTH = [(0, 0), (12, 1), (30, 14), (22, 30), (-8, 12)], [(0, 0), (12, 1), (30, 14), (38, -6), (2, -20)]


def holds(lands, name, *places) -> list[bool]:
    return areas.inside(np.array(places, float), [lands.rings(name)]).tolist()


def size(lands, name) -> float:
    """Its share of the ball, by its outline."""
    r = lands.rings(name)
    total = 0.0
    for a, b in zip(r.starts, r.starts[1:]):
        x, y = r.at[a:b].T
        total += float(np.dot(np.roll(x, -1) - x, np.sin(y) + np.sin(np.roll(y, -1)))) / 2
    return abs(total)


def squares(*names, side=10.0, **more) -> dict:
    """GeoJSON of squares beside each other from (0, 0) eastwards."""
    return dict(type="FeatureCollection", features=[
        dict(type="Feature", properties=dict(name=n, number=i, **{k: v[i] for k, v in more.items()}),
             geometry=dict(type="Polygon", coordinates=[[(i * side, 0), ((i + 1) * side, 0), ((i + 1) * side, side), (i * side, side), (i * side, 0)]]))
        for i, n in enumerate(names)])


def test_neighbours_have_one_border_between_them() -> None:
    lands = P.Lands({"North": NORTH, "South": SOUTH})
    assert list(lands) == ["North", "South"] and [len(lands.lines(k)) for k in ("borders", "coast")] == [1, 2]
    shared = lands.lines("borders").at
    for name in lands:
        assert {tuple(p) for p in np.round(shared, 9)} <= {tuple(p) for p in np.round(lands.rings(name).at, 9)}, name
    assert holds(lands, "North", (8, 10), (15, -5)) == [True, False] == holds(lands, "South", (15, -5), (8, 10))


def test_an_outline_is_put_together_whichever_way_round_it_is_written() -> None:
    a, b = P.Lands({"North": NORTH, "South": SOUTH}), P.Lands({"North": NORTH[::-1], "South": [*SOUTH, SOUTH[0]]})
    for name in a:
        assert size(a, name) == pytest.approx(size(b, name), rel=1e-9)
    assert len(b.lines("borders")) == 1


def test_a_hole_and_the_land_in_it() -> None:
    outer, inner = [(0, 0), (20, 0), (20, 20), (0, 20)], [(5, 5), (10, 5), (10, 10), (5, 10)]
    lands = P.Lands({"Round": [outer, inner], "Within": inner, "Lake": [[(40, 0), (50, 0), (50, 10), (40, 10)], [(43, 3), (47, 3), (47, 7), (43, 7)]]})
    assert holds(lands, "Round", (7, 7), (15, 15)) == [False, True] and holds(lands, "Within", (7, 7)) == [True]
    assert holds(lands, "Lake", (45, 5), (41, 1)) == [False, True]
    assert size(lands, "Round") + size(lands, "Within") == pytest.approx(math.radians(20) * math.sin(math.radians(20)), rel=1e-4)
    lon, lat = lands.label("Round")
    assert holds(lands, "Round", (lon, lat)) == [True]  # the name stands on the land, not in the hole


def test_areas_of_one_name_are_one_land() -> None:
    lands = P.Lands(squares("a", "b", "c", "d", province=["West", "West", "East", "East"]), name="province")
    assert list(lands) == ["West", "East"] and len(lands.lines("borders")) == 1 and len(lands.rings("West")) == 1
    assert size(lands, "West") == pytest.approx(math.radians(20) * math.sin(math.radians(10)), rel=1e-6)


def test_lands_over_180_degrees_and_round_a_pole() -> None:
    cut = {"Far": [[(170, -10), (180, -10), (180, 12), (175, 15)], [(-180, -10), (-160, -12), (-165, 20), (-180, 12)]]}
    jumps = {"Far": [(170, -10), (-180, -10), (-160, -12), (-165, 20), (-180, 12), (175, 15)]}
    for said in (cut, jumps):
        far = P.Lands(said)
        assert len(far.rings("Far")) == 1 and np.ptp(far.rings("Far").at[:, 0]) < math.radians(31)
        assert abs(far.label("Far")[0]) > 165
    assert size(P.Lands(cut), "Far") == pytest.approx(size(P.Lands(jumps), "Far"), rel=1e-6)
    for pole in (90, -90):
        cap = P.Lands({"Cap": [(-180, pole * .8), (0, pole * .7), (180, pole * .8), (180, pole), (-180, pole)]}).rings("Cap")
        assert cap.turns.all() and cap.at[:, 1].min() * (pole < 0) + cap.at[:, 1].max() * (pole > 0) == pytest.approx(math.radians(pole))


def test_a_narrow_land_on_the_180th_meridian() -> None:
    lands = P.Lands({"Reef": [(179.8, 0), (-179.8, 0), (-179.8, 1), (179.8, 1)]})
    assert abs(lands.label("Reef")[0]) > 179.9 and np.degrees(lands.rings("Reef").spans[0, 1]) == pytest.approx(.2)


def test_a_name_is_not_written_in_a_hole() -> None:
    square = lambda a, b: [(a, a), (a, b), (b, b), (b, a), (a, a)]  # noqa: E731
    lands = P.Lands({"type": "Feature", "properties": {"name": "Ring"}, "geometry": {"type": "Polygon", "coordinates": [square(0, 10), square(3, 7)]}})
    assert areas.inside(np.array([lands.label("Ring")]), [lands.rings("Ring")])[0]


def test_files_of_both_kinds(tmp_path) -> None:
    whole = squares("a", "b")
    (tmp_path / "a.geojson").write_text(json.dumps(whole))
    topology = dict(type="Topology", transform=dict(scale=[1, 1], translate=[0, 0]), arcs=[[[10, 0], [0, 10]], [[10, 10], [-10, 0], [0, -10], [10, 0]], [[10, 0], [10, 0], [0, 10], [-10, 0]]],
                    objects=dict(all=dict(type="GeometryCollection", geometries=[dict(type="Polygon", arcs=[[0, 1]], properties=dict(name="a")), dict(type="Polygon", arcs=[[2, -1]], properties=dict(name="b"))])))
    (tmp_path / "b.json").write_text(json.dumps(topology))
    a, b = P.Lands(tmp_path / "a.geojson"), P.Lands(tmp_path / "b.json")
    assert list(a) == list(b) == ["a", "b"] and a.about("b")["number"] == 1
    for n in a:
        assert size(a, n) == pytest.approx(size(b, n))
    assert len(b.lines("borders")) == 1


def test_names_and_what_is_refused() -> None:
    two = P.Lands(squares("서울특별시", "경기도", eng=["Seoul", "Gyeonggi"]), name=dict(ko="name", en="eng"))
    assert two.find("gyeonggi") == two.find("경기도") == "경기도" and two.called("경기도", "en") == "Gyeonggi"
    assert list(P.Lands(squares("a", "b", "c"), only=lambda p: p["number"] > 0)) == ["b", "c"]
    with pytest.raises(ValueError, match="number="):
        P.Lands(squares("a"), name="title")
    with pytest.raises(ValueError, match="ogr2ogr"):
        P.Lands({"Metres": [(200000, 500000), (210000, 500000), (210000, 510000)]})
    with pytest.raises(ValueError, match="only="):
        P.Lands(squares("a"), only=lambda p: False)
    with pytest.raises(TypeError, match="lands="):
        P.WorldMap(land=two)
    with pytest.raises(TypeError, match="land="):
        P.WorldMap(lands="#eeeeee")


def test_a_map_of_ones_own_lands() -> None:
    lands = P.Lands({"North": NORTH, "South": SOUTH})
    for world in (P.WorldMap(lands=lands), P.WorldMap(region=lands, color_by={"North": 1, "South": 2}, palette="viridis")):
        assert world["North"] is world["north"] and len(world.others("North")) == 1
        assert world["South"].about == {"name": "South"}
        with pytest.raises(ValueError, match="did you mean 'North'"):
            world["Nort"]
    x, y = world._places_at(np.radians([lands.label("South")]))
    assert world._name("South", "ko") == "South"
    assert world["North"].width < world.width and np.isfinite((x, y)).all()


def test_lands_laid_over_the_countries() -> None:
    world = P.WorldMap(look_at="Korea")
    parts = world.lay(P.Lands({"Seoul": [(126.7, 37.4), (127.2, 37.4), (127.2, 37.7), (126.7, 37.7)], "Mine": [(127.2, 37.4), (128, 37.4), (128, 37.7), (127.2, 37.7)]}))
    assert parts["Mine"].get_fill_opacity() == 0
    parts["Mine"].set_fill("#ff0000")
    assert parts["Mine"].get_fill_opacity() == 1 and world["Korea"].get_fill_opacity() == 1
    town = world._spot("Seoul")  # a town goes before a land that was laid
    assert np.degrees(town) == pytest.approx((P.Place("Seoul").lon, P.Place("Seoul").lat))
    assert np.degrees(world._spot(parts["Seoul"])) == pytest.approx((126.95, 37.55), abs=.01) and np.degrees(world._spot("Mine")) == pytest.approx((127.6, 37.55), abs=.01)
    world.set(look_at=parts["Mine"], zoom=1)
    assert parts["Mine"].width == pytest.approx(looking_fills(world), rel=.05)
    parts.set(color_by={"Mine": 1.0, "Seoul": 3.0}, palette="viridis")
    assert parts["Seoul"].get_fill_opacity() == 1


def looking_fills(world: WorldMap) -> float:
    from palladion.maps import looking

    w, h = world._frame
    ratio = .8 * math.cos(math.radians(37.55)) / .3
    return looking.FILLS * min(w, h * ratio)


def test_lands_come_and_go_in_a_scene() -> None:
    scene = P.Scene()
    world = P.WorldMap(look_at="Korea")
    scene.add(world)
    scene.wait(.2)
    parts = world.lay(P.Lands({"Mine": [(127.2, 37.4), (128, 37.4), (128, 37.7), (127.2, 37.7)]}))
    scene.play(P.FadeIn(parts))
    scene.play(parts["Mine"].animate.set_fill("#ff0000"), world.animate.set(projection="globe"))
    scene.play(P.FadeOut(parts))
    assert scene.to_wire()
