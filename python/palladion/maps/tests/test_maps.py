"""Maps and globes: what an author writes, and where the formula puts it."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.maps import atlas, looking
from palladion.maps import projection as pr
from palladion.maps.marks import Way
from palladion.mobject import RecordedBoxes, using_measure_provider


def drawn(earth, *names):
    """Where places are, by the numbers the script has come to."""
    return np.stack(earth._places_at(np.array([P.Place(n).radians for n in names])), axis=1)


def test_a_land_is_found_by_the_names_people_use() -> None:
    earth = P.Globe()
    for name in ("Korea", "South Korea", "대한민국", "한국", "KR", "KOR"):
        assert earth[name] is earth["Korea"], name
    assert len(earth["Asia"]) > 40
    with pytest.raises(ValueError, match="Romania"):
        earth["Romannia"]
    with pytest.raises(ValueError, match="lat="):
        P.Place("Nowhere at all")
    with pytest.raises(ValueError, match="did you mean 'equal earth'"):
        P.WorldMap("equal erth")


def test_a_place_is_a_name_or_a_latitude_and_a_longitude() -> None:
    assert P.Place("Paris").lat == pytest.approx(48.87, abs=.1)
    assert P.Place("Birmingham, United States").lon < -80 < P.Place("Birmingham").lon
    assert P.Place("서울").lat == P.Place("Seoul").lat
    with pytest.raises(ValueError, match="latitude"):
        P.Place(lat=127, lon=37)
    with pytest.raises(ValueError):
        P.Place("Seoul", lat=1, lon=2)


@pytest.mark.parametrize("name", pr.FLAT_MAPS)
def test_a_flat_projection_is_upright_and_even(name) -> None:
    f = pr.FLAT_MAPS[name]
    lat = np.linspace(-1.3, 1.3, 27)
    a, b = f(np.full_like(lat, 1.0), lat)
    assert (np.diff(b) > 0).all() and (a > 0).all()
    assert np.allclose(f(-np.full_like(lat, 1.0), lat)[0], -a) and np.allclose(f(np.full_like(lat, 1.0), -lat)[1], -b)
    assert pr.back(name, *map(float, f(1.0, .5))) == pytest.approx((1.0, .5), abs=1e-9)


def test_equal_area_maps_keep_areas() -> None:
    for name in ("equal earth", "mollweide"):
        f, h = pr.FLAT_MAPS[name], 1e-4
        for lat in (0.0, .5, 1.0, 1.3):
            x, y = (np.subtract(f(1 + h, lat), f(1 - h, lat)), np.subtract(f(1.0, lat + h), f(1.0, lat - h)))
            area = abs(x[0] * y[1] - x[1] * y[0]) / (4 * h * h) / math.cos(lat)
            assert area == pytest.approx(1.0, abs=2e-3), (name, lat)


def test_what_is_looked_at_fills_the_room() -> None:
    for projection in ("globe", "equal earth", "mercator"):
        for tilt in (0, .5):
            room = P.Area(-6, -3, 1, 3)
            earth = P.WorldMap(projection, within=room, look_at="Korea", zoom=1, tilt=tilt)
            x, y = earth._places_at(looking.places_of(earth.atlas, ["KOR"]))
            assert (x.min() + x.max()) / 2 == pytest.approx(-2.5, abs=.02) and (y.min() + y.max()) / 2 == pytest.approx(0, abs=.02)
            assert max(np.ptp(x) / 7, np.ptp(y) / 6) == pytest.approx(looking.FILLS, abs=.01)


def test_a_globe_is_a_ball_seen_through_the_scenes_lens() -> None:
    earth = P.Globe(radius=2.5, look_at="Seoul")
    (sx, sy), (tx, ty) = drawn(earth, "Seoul", "Tokyo")
    assert (sx, sy) == pytest.approx((0, 0), abs=.01) and tx > .1 and ty < 0
    assert earth.width == pytest.approx(5.0, abs=.01) and earth.height == pytest.approx(5.0, abs=.01)


def test_the_view_is_read_and_set_by_one_word() -> None:
    earth = P.Globe(look_at="Korea")
    earth.tilt = .3
    assert earth.tilt == .3 and earth.look_at == "Korea" and earth.projection == "globe"
    earth.set(projection="equal earth")
    assert earth.look_at is None and earth.tilt == 0  # another map begins with the whole of itself
    with pytest.raises(TypeError, match="look_at"):
        earth.set(lookat="Korea")


def test_neighbours_share_their_border_to_the_point() -> None:
    a = atlas.atlas("")
    points = {tuple(p) for p in np.round(a.rings("DEU").at, 12)} & {tuple(p) for p in np.round(a.rings("FRA").at, 12)}
    assert len(points) > 100


def test_borders_follow_whose_eyes_they_are_drawn_by() -> None:
    crimea = np.radians([[34.1, 45.0]])
    for by, owner in (("control", "RUS"), ("Ukraine", "UKR"), (None, "UKR")):
        world = P.WorldMap(borders_by=by)
        inside = [c for c in ("RUS", "UKR") if atlas._inside(np.degrees(crimea) / atlas.UNIT, [world.atlas.rings(c)])[0]]
        assert inside == [owner], by
        dashes = np.degrees(world.atlas.lines("disputed").at)
        assert ((abs(dashes[:, 0] - 33.8) < .8) & (abs(dashes[:, 1] - 46.1) < .3)).any(), by  # across the neck of the Crimea


def test_a_route_is_the_shortest_way() -> None:
    way = Way([P.Place("Seoul").radians, P.Place("Los Angeles").radians], 0)
    lon, lat, _ = way.at(np.linspace(0, 1, 101))
    n = atlas.ball(np.stack([lon, lat], axis=1))
    steps = np.arccos((n[1:] * n[:-1]).sum(1))
    assert np.allclose(steps, steps[0], rtol=1e-6)
    assert steps.sum() * 6371 == pytest.approx(9600, abs=60)
    assert lat.max() > math.radians(45)  # by the north of the Pacific
    assert np.abs(np.diff(lon)).max() < .1  # and over 180 degrees without a jump
    many = Way([P.Place(n).radians for n in ("Shanghai", "Singapore", "Mumbai", "Suez", "Athens", "Rotterdam", "Oslo")], 0)
    lon, lat, _ = many.at(np.linspace(0, 1, 400))
    n = atlas.ball(np.stack([lon, lat], axis=1))
    assert np.arccos((n[1:] * n[:-1]).sum(1)).max() < .01
    assert np.degrees((lon[-1], lat[-1])) == pytest.approx((P.Place("Oslo").lon, P.Place("Oslo").lat))
    with pytest.raises(ValueError, match="opposite"):
        Way([(0.0, 0.0), (math.pi, 0.0)], 0)


def test_lands_take_the_colours_of_their_numbers() -> None:
    world = P.WorldMap(color_by={"Korea": 0, "Japan": 10, "Chile": float("nan")}, palette=["#000000", "#ffffff"])
    assert world["Korea"].get_fill_color().hex == "#000000" and world["Japan"].get_fill_color() == P.WHITE
    land = P.WorldMap()["Chile"].get_fill_color()
    assert world["Chile"].get_fill_color() == land
    world.set(color_by={"Japan": 0})  # the range stays
    assert world["Japan"].get_fill_color().hex == "#000000" and world["Korea"].get_fill_color() == land


def test_a_copy_is_the_land_as_it_stands_and_an_ordinary_drawing() -> None:
    earth = P.WorldMap(look_at="Korea", zoom=1)
    korea = earth["Korea"].set_fill("#ff0000")
    piece = korea.copy()
    assert type(piece) is P.VMobject and piece.get_fill_color() == korea.get_fill_color()
    assert piece.height == pytest.approx(korea.height, rel=.2)
    assert len(P.VGroup(korea).copy()[0].points) > 0
    earth.set(look_at="Brazil")
    assert piece.height > 5  # it stays


def test_a_film_of_all_of_it_builds() -> None:
    with using_measure_provider(RecordedBoxes(default=(-.3, -.35, .3, .35))):
        scene = P.Scene()
        earth = P.Globe(look_at="Korea", graticule=True, rivers=True)
        way = earth.route("Seoul", "Paris", "New York", height=.1)
        scene.add(earth, earth.label("Seoul"), P.Dot(way.tip))
        scene.play(P.Create(way), earth["Korea"].animate.set_fill(P.RED))
        scene.play(earth.animate.set(projection="equal earth"))
        scene.play(earth.animate.set(look_at="Korea", zoom=2, tilt=.6, color_by={"China": 1, "Japan": 2}))
        scene.play(earth.animate.place_in(P.Area(0, -3, 6, 3)), earth.others("Korea").animate.set_opacity(.4))
        scene.play(earth.animate.set(projection="globe", turn=1))
        east = P.WorldMap(region=("Korea", "Japan"), language="ja")
        scene.add(east)
        scene.wait(.1)
        assert scene.to_wire()


def test_a_land_says_how_much_room_a_name_has_in_it() -> None:
    earth = P.Globe(radius=3)
    big, small = (earth.point_at(n).room for n in ("Brazil", "Korea"))
    assert earth.atlas.reach("BRA") == pytest.approx(math.sqrt(8.5e6 / math.pi) / 6371, rel=.03)
    assert earth.point_at("Seoul").room is None and big is not None and small is not None


def test_a_disputed_border_is_dashes_of_the_ground() -> None:
    lines = atlas.atlas("").lines("disputed")
    dashes = lines.dashed(.01, .005)
    assert len(dashes) > 60 and not dashes.closed and np.isinf(dashes.detail[dashes.starts[:-1]]).all()
    assert np.isin(lines.at[lines.starts[:-1]], dashes.at).all()  # a dash at both ends of each line
    assert (dashes.count >= 2).all()


def test_a_town_has_its_everyday_name_in_korean() -> None:
    said = {n: atlas.town_called(atlas.town(n), "ko") for n in ("Seoul", "Busan", "Tokyo", "Osaka", "Paris", "Beijing")}
    assert said["Seoul"] == "서울" and said["Busan"] == "부산" and said["Osaka"] == "오사카" and said["Paris"] == "파리"
    assert atlas.town_called(atlas.town("Seoul"), "en") == "Seoul"


def test_a_map_is_moved_as_any_object_while_it_opens() -> None:
    scene, earth = P.Scene(), P.Globe(radius=2.9, look_at="Korea").shift(2.2 * P.RIGHT)
    assert np.allclose(earth.get_center(), (2.2, 0, 0), atol=1e-2) and earth.width == pytest.approx(5.8, abs=.01)
    scene.add(earth)
    scene.play(earth.animate.set(projection="natural earth").move_to(P.ORIGIN))
    assert np.allclose(earth.get_center(), 0, atol=1e-2) and earth.width == pytest.approx(13.2, abs=.1)
    scene.play(earth.animate.set(projection="globe", look_at="Brazil").scale(.5).to_corner(P.UL))
    assert np.allclose(earth.get_corner(P.UL), (-P.config.frame_width / 2 + .5, P.config.frame_height / 2 - .5, 0), atol=.02)


def _film(*plays):
    scene, earth = P.Scene(), P.Globe(radius=3, look_at="Korea")
    scene.add(earth)
    for play in plays:
        scene.play(*play(earth))
    return scene, earth


def test_a_country_is_drawn_round_and_coloured_in_motion() -> None:
    scene, earth = _film(lambda e: [e["Korea"].animate.set_stroke(P.WHITE, 3)], lambda e: [e["Japan"].animate.set_stroke(width=2)],
                         lambda e: [e["China"].animate.set_color(P.RED)], lambda e: [P.Indicate(e["Korea"])])
    assert earth["Korea"].get_stroke_opacity() == 1 and earth["Japan"].get_stroke_opacity() == 1
    assert earth["China"].get_stroke_opacity() == 0  # a colour alone draws no line
    scene.to_wire()


def test_a_ground_that_is_laid_later_changes_nothing_before_it() -> None:
    scene, earth = _film(lambda e: [e["Japan"].animate.set_opacity(.4), e["Korea"].animate.set_fill(P.RED)])
    before = len(earth._others())
    part = earth.lay(P.GroundField(np.arange(200.).reshape(10, 20)))
    assert earth["Japan"].node.base("fill_opacity") == 1  # from the first frame on
    assert earth["Japan"].get_fill_opacity() == 0 and earth["Korea"].get_fill_opacity() == 1  # from here on
    assert len(earth._others()) == before and part.node.waits is not None
    scene.play(P.FadeIn(part))
    earth["Brazil"].set_fill(P.GREEN)  # asked for after it: under the ground as before
    assert len(earth._others()) == before
    scene.to_wire()


def test_an_author_cuts_a_map_as_any_layer() -> None:
    scene, earth = P.Scene(), P.Globe(radius=3)
    earth.set_clip(P.Circle(radius=2, fill_opacity=1))
    scene.add(earth)
    scene.play(earth.animate.set(look_at="Korea", zoom=1))
    scene.to_wire()


def test_towns_and_lands_are_looked_at_together() -> None:
    earth = P.Globe(look_at=["Seoul", "Tokyo", "China"], zoom=1)
    x, y = drawn(earth, "Seoul", "Tokyo").T
    assert (np.abs(x) < P.config.frame_width / 2).all() and (np.abs(y) < P.config.frame_height / 2).all()
    with pytest.raises(ValueError, match="alone"):
        P.Globe(look_at=["world", "Korea"])
    with pytest.raises(ValueError, match="nothing"):
        P.Globe(look_at=[])


def test_a_copy_has_the_shape_of_what_is_copied() -> None:
    earth = P.Globe(radius=3, look_at="Middle East", ground=P.GroundField(np.arange(200.).reshape(10, 20)), relief=True)
    way = earth.route("Seoul", "Paris").copy()
    assert way.get_num_points() > 100 and way.get_center()[1] > 0
    assert earth.sea.copy().width == pytest.approx(6, abs=.01)
    whole = earth.copy()
    assert whole.width == pytest.approx(6, abs=.05) and len(whole.submobjects) > 5
    scene = P.Scene()
    scene.add(whole)
    scene.to_wire()


def test_a_view_goes_along_a_route_as_near_as_it_was() -> None:
    way = Way([P.Place(n).radians for n in ("Tokyo", "Honolulu", "Mexico City")], 0.0)  # over the 180th meridian
    earth = P.Globe(look_at="Tokyo", zoom=1)
    route = earth.route("Tokyo", "Honolulu", "Mexico City")
    start = dict(earth._shared.last)
    earth.animate.set(along=route)
    to = earth._shared.last
    assert to["size"] == pytest.approx(start["size"])
    along = looking.ways(start, to, "globe", "globe", earth._frame, way)
    for r in (0.0, .3, .5, .8, 1.0):
        lon, lat = float(along["lon"](r)), float(along["lat"](r))
        a, b, _ = way.at(r)
        assert pr.turned(lon - float(a)) == pytest.approx(0, abs=.05) and lat == pytest.approx(float(b), abs=.05), r
    lons = [float(along["lon"](r)) for r in np.linspace(0, 1, 60)]
    assert (np.diff(lons) > 0).all()  # eastwards all the way
    earth.set(look_at=route, zoom=1)  # all of it
    assert (np.abs(drawn(earth, "Tokyo", "Mexico City"))[:, 0] < 64 / 9).all()
    with pytest.raises(ValueError, match="a play of its own"):
        earth.animate.set(along=route, projection="equal earth")
    with pytest.raises(TypeError, match="along a route of the map"):
        earth.animate.set(along="Tokyo")


def test_a_route_is_not_followed_over_the_edge_of_a_flat_map() -> None:
    world = P.WorldMap("mercator", look_at="Tokyo", zoom=.5)
    with pytest.raises(ValueError, match="middle=180"):
        world.animate.set(along=world.route("Tokyo", "Los Angeles"))
    world = P.WorldMap("mercator", look_at="Tokyo", zoom=.5, middle=180)
    world.animate.set(along=world.route("Tokyo", "Los Angeles"))


def test_a_zoom_that_is_said_later_counts() -> None:
    earth = P.Globe(look_at="Seoul", zoom=1)
    a, b = earth.route("Seoul", "Paris"), earth.route("Paris", "Cairo")
    earth.set(along=a)
    kept = earth._shared.last["size"]
    earth.set(along=b, zoom=.5)
    assert earth._shared.last["size"] == pytest.approx(kept / 2, rel=.05)


def test_what_one_animate_says_in_several_words_is_one_way() -> None:
    said = {}
    for words in ("one", "two"):
        earth = P.Globe(look_at="Korea")
        if words == "one":
            earth.animate.set(projection="equal earth", tilt=.2)
        else:
            earth.animate.set(projection="equal earth").set(tilt=.2)
        said[words] = [v["cut"] for v in earth._shared.views[-20:]]
    assert said["one"] == pytest.approx(said["two"])


def test_a_whole_globe_opens_with_what_it_looks_at_in_the_middle() -> None:
    earth = P.Globe(look_at="Korea")
    earth.set(projection="natural earth", look_at=P.Place(lat=0, lon=160))
    assert earth._shared.last["size"] == earth._shared.last["whole"]
    assert drawn(earth, "Honolulu")[0][0] > 0 > drawn(earth, "Seoul")[0][0]
    earth = P.Globe(look_at="Korea")
    earth.set(projection="equal earth", look_at="world")
    assert earth.look_at in (None, "world") and earth._shared.last["size"] == earth._shared.last["whole"]
    earth = P.Globe(look_at="Korea", zoom=1)  # one that is near stays near
    earth.set(projection="equal earth", look_at="Japan")
    assert earth._shared.last["size"] > 3 * earth._shared.last["whole"]


def test_a_land_in_its_true_size_is_as_large_as_it_is() -> None:
    world = P.WorldMap("mercator")
    big, small = world["Greenland"].copy(), world["Greenland"].true_size()
    assert small.width < big.width / 3 and small.height < big.height / 3
    size = world._shared.last["size"]
    greenland = 23.6 * math.pi / 180  # from its southern to its northern end
    assert small.height == pytest.approx(greenland * size, rel=.06)
    assert np.allclose(small.get_center(), world["Greenland"].get_center(), atol=.05)


def test_a_map_is_resized_at_a_line_after_a_play() -> None:
    s = P.Scene()
    earth = P.Globe(look_at="Korea")
    s.add(earth)
    s.play(earth.animate.scale(.8), run_time=.5)
    earth.scale(.5)
    s.wait(.5)
    s.to_wire()


def test_a_land_without_a_number_any_more_shows_the_ground_again() -> None:
    earth = P.Globe(ground=P.GroundField(np.arange(200.).reshape(10, 20)), color_by={"Korea": 1, "Japan": 2})
    earth.set(color_by={"Japan": 2})
    assert earth["Korea"].get_fill_opacity() == 0 and earth["Japan"].get_fill_opacity() == .6


def test_a_map_is_copied_as_the_plays_leave_it() -> None:
    scene, earth = P.Scene(), P.Globe(radius=2).shift(2 * P.LEFT)
    scene.add(earth)
    scene.play(earth["Korea"].animate.set_fill(P.RED), earth.animate.set(look_at="Korea").shift(P.UP))
    scene.play(P.FadeIn(earth.lay(P.GroundField(np.arange(200.).reshape(10, 20)))))
    still = earth.copy()
    assert any("EarthNumbers" in repr(m.get_fill_color()) for m in still.submobjects if m.get_fill_opacity())
    assert np.allclose(still.get_center(), (-2, 1, 0), atol=.02)
    assert any(m.get_fill_color() == P.RED for m in still.submobjects)
    scene.add(still)
    scene.play(still.animate.shift(P.RIGHT), earth.animate.set(look_at="Brazil"))
    scene.to_wire()


def test_many_places_are_one_drawing_whose_dots_come_at_their_time() -> None:
    earth = P.Globe(radius=3, look_at="Seoul")
    dots = earth.dots(["Seoul", "Tokyo", "Lima"], radius=.1, times=[2000, 2010, 2005], grow=2)
    assert len(dots._still()) == 2  # Lima is on the other side
    x, y = drawn(earth, "Seoul")[0]
    ring = dots._still()[0]
    assert np.hypot(*(ring - (x, y)).T) == pytest.approx(.1)
    dots.time.set_value(2000)
    assert len(dots._still()) == 1  # whole at its own time
    dots.time.set_value(2009)
    sizes = [np.ptp(p[:, 0]) / 2 for p in dots._still()]
    assert sizes == pytest.approx([.1, .075])  # half-way to its time
    dots.time.set_value(2000)
    assert dots.last == 2010
    scene = P.Scene()
    scene.add(earth)
    scene.play(P.Create(dots), earth.animate.set(projection="equal earth"), run_time=2)
    scene.play(dots.time.animate.set_value(2004), run_time=1)
    scene.to_wire()
    with pytest.raises(ValueError, match="arrays in degrees"):
        earth.dots(lat=[1, 2])
    with pytest.raises(ValueError, match="as many"):
        earth.dots(lat=[1, 2], lon=[3])
    with pytest.raises(ValueError, match="for each of the 1 places"):
        earth.dots(["Seoul"], radius=[1, 2])


def test_a_drawing_on_a_pin_goes_behind_the_globe() -> None:
    earth = P.Globe(radius=3, look_at="Seoul")
    here, away = earth.pin("Seoul", P.Star(outer_radius=.1)), earth.pin("Lima", P.Star(outer_radius=.1))
    scene = P.Scene()
    scene.add(earth, here, away)
    scene.play(earth.animate.set(look_at="Lima"), P.GrowFromCenter(earth.pin("Quito", P.Dot())), run_time=1)
    scene.to_wire()


def test_what_stands_on_a_map_ends_where_its_room_does() -> None:
    page = P.Area(0, -2, 5, 2)
    world = P.WorldMap("equal earth", within=page, look_at="Japan")
    dots = world.dots(["Tokyo", "Beijing", "Shanghai", "Taipei", "Hong Kong", "Manila"], radius=.1)
    at_ = np.concatenate(dots._still())
    assert at_[:, 0].min() > -.01 and at_[:, 0].max() < 5.01 and len(dots._still()) < 6
    way = np.concatenate(world.route("Tokyo", "Manila", "Delhi")._still())
    assert way[:, 0].min() > -.1
    assert len(world.dots("Tokyo")._still()) == 1
