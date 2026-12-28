"""A painting whose space the camera travels through (`palladion.painting`): where its surfaces are, how it is cut, and what is refused by name."""

from __future__ import annotations

import os
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.glyphs.structure import TypesetToolProvider
from palladion.mobject import planes, set_measure_provider
from palladion.painting import OVER, UNDER, _code, _light, taken

ROOT = Path(__file__).resolve().parents[3]


@pytest.fixture
def shapes():
    tool = next((p for p in (ROOT / "build" / d / "bin" / "pld-measure" for d in ("release", "debug")) if p.exists()), None)
    if tool is None:
        if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL"):
            pytest.fail("pld-measure is not built")
        pytest.skip("pld-measure is not built")
    previous = set_measure_provider(TypesetToolProvider(tool))
    yield
    set_measure_provider(previous)


# -- where the surfaces are -------------------------------------------------------------------------------------------------
HORIZON, EYE, BELOW = (.4, .8), 9.0, 1.6


def drawn(x, y, z) -> tuple:
    """Where a place of the world is painted: x to the right of the painter, y over the ground and z ahead."""
    return HORIZON[0] + EYE * x / z, HORIZON[1] + EYE * (y - BELOW) / z


def ground(**more) -> P.Ground:
    return P.Ground(below=BELOW, horizon=HORIZON, eye=EYE, **more)


def stands(surface, x, y, z) -> float:
    """How far a place of the world is from a surface."""
    space = surface.ground.space()
    return abs(float(surface.plane.n @ (space.eye.x + x, space.eye.y + y - BELOW, 1 / space.eye.k - z)) + surface.plane.r)


def test_surfaces_are_found_by_what_is_drawn_on_them() -> None:
    """A room of 7 by 9 with a slanting wall, a ceiling at 3, a roof: each as far away as it was when it was painted."""
    g = ground()
    left, slant = g.wall(drawn(-3, 0, 4), to=drawn(-3, 0, 13)), g.wall(drawn(1, 0, 10), to=drawn(4, 0, 6))
    ceiling, roof = g.level(at=drawn(-3, 3, 5), on=left), g.through(left.place(drawn(-3, 3, 5)), left.place(drawn(-3, 3, 9)), drawn(4, 0, 7))
    back, table = g.wall(drawn(0, 0, 13)[1]), g.level(.8)
    for on, places in ((g, [(2, 0, 7)]), (left, [(-3, 2, 6)]), (slant, [(2.5, 1, 8)]), (ceiling, [(2, 3, 8)]), (roof, [(-3, 3, 12), (.5, 1.5, 7)]), (back, [(2, 1, 13)]),
                       (g.wall(drawn(1, 0, 10), turn=90 * P.DEGREES), [(1, 2, 4)]), (table, [(1, .8, 5)]), (g.backdrop(40), [(3, 5, 40)]), (g.wall(drawn(1, 0, 10)), [(4, 1, 10)])):
        for at in places:
            assert stands(on, *at) < 1e-6, (on, at)
    assert table.below == pytest.approx(.8) and table.is_painted and table.space().eye.y == HORIZON[1]
    assert P.Ground(above=2, horizon=HORIZON, eye=EYE).wall(drawn(-3, 3.6, 4), to=drawn(-3, 3.6, 13)).drawn(*drawn(-3, 2, 6))[2] == pytest.approx(EYE - 6)


def test_a_painters_distance_is_known_by_two_vanishing_places() -> None:
    """The sides of a house at right angles go to two places of the horizon, wherever it is turned."""
    a = .6
    sides = [HORIZON[0] + EYE * np.tan(v) for v in (a, a - np.pi / 2)]
    assert 1 / P.Ground(below=1, horizon=HORIZON, eye=sides).space().eye.k == pytest.approx(EYE)
    with pytest.raises(ValueError, match="one on each side"):
        P.Ground(below=1, horizon=HORIZON, eye=(1, 5))


def lies(surface, *, plan=False) -> planes.Flat:
    """How a drawing on a surface lies before the camera, right, up and ahead of it, as the film is compiled."""
    scene, x = P.Scene(), P.Square(.5).move_to((*drawn(0, 0, 8), 0))
    scene.camera.stand_where_painted(surface.ground)
    x.lay_on(surface) if plan else x.at_distance(on=surface)
    scene.add(x)
    scene.to_wire()
    return planes.Planes(scene).flat(x)


def test_a_drawing_is_laid_before_the_camera_where_its_surface_was_painted() -> None:
    g = ground()
    for on, at, u, v in ((g.wall(drawn(-3, 0, 4), to=drawn(-3, 0, 13)), (-3, -BELOW, 4), (0, 0, 1), (0, 1, 0)), (g.wall(drawn(3, 0, 4), to=drawn(3, 0, 13)), (3, -BELOW, 4), (0, 0, -1), (0, 1, 0)),
                         (g.backdrop(50), (0, 0, 50), (1, 0, 0), (0, 1, 0)), (g.level(at=drawn(-3, 3, 5), on=g.wall(drawn(-3, 0, 4), to=drawn(-3, 0, 13))), (0, 3 - BELOW, 0), (1, 0, 0), (0, 0, 1))):
        flat = lies(on)
        assert (flat.at, abs(flat.u), flat.v) == (pytest.approx(at, abs=1e-6), pytest.approx(np.abs(u), abs=1e-6), pytest.approx(v, abs=1e-6)), on
        lies(on, plan=True)  # a poster on it
    # Read from the side the eye sees: on the wall at the left it goes away from us, on that at the right it comes to us.
    assert lies(g.wall(drawn(-3, 0, 13), to=drawn(-3, 0, 4))).u[2] == pytest.approx(1) and lies(g.wall(drawn(3, 0, 4), to=drawn(3, 0, 13))).u[2] == pytest.approx(-1)


def test_the_camera_stands_where_the_painter_did() -> None:
    scene = P.Scene()
    scene.camera.stand_where_painted(horizon=HORIZON, eye=EYE)
    eye = planes.Eye.of(scene)
    assert tuple(eye.horizon) == pytest.approx(HORIZON) and eye.lens / eye.zoom == pytest.approx(EYE)
    other = P.Scene()
    other.add(P.Square().shift(2 * P.DOWN).at_distance(on=ground()))
    with pytest.raises(Exception, match=r"scene.camera.stand_where_painted\(horizon=\(0.4, 0.8\), eye=9\)"):
        other.to_wire()
    for wrong, match in ((lambda c: c.stand_where_painted(), "where its painter stood"), (lambda c: c.stand_where_painted(P.Ground(below=1)), "does not say it"),
                         (lambda c: c.stand_where_painted(P.Ground(-2, tilt=.5)), "infinitely far"), (lambda c: c.stand_where_painted(P.Painting(np.zeros((4, 4, 4), np.uint8))), "does not say it")):
        with pytest.raises(ValueError, match=match):
            wrong(P.Scene().camera)


def test_what_a_ground_says_no_to() -> None:
    g, wall = ground(), ground().wall(drawn(-3, 0, 4), to=drawn(-3, 0, 13))
    for wrong, error, match in ((lambda: P.Square().stand_on(wall), ValueError, "nobody stands on a wall"), (lambda: P.Ground(below=1).wall((0, -1), to=(1, -1)), NotImplementedError, "is no picture"),
                                (lambda: P.Ground(below=1).through((0, -1), (1, -1), (0, 0)), NotImplementedError, "is no picture"), (lambda: g.wall((0, -1), to=(0, 2)), ValueError, "short of the horizon"),
                                (lambda: g.wall((0, -1), to=(0, -1)), ValueError, "one apart"), (lambda: g.wall((0, -1), .3, to=(1, -1)), ValueError, "one of the two"),
                                (lambda: g.through((0, -1), (1, -1), (2, -1)), ValueError, "on one line"), (lambda: g.level(1, at=(0, 0)), TypeError, "one of the two"),
                                (lambda: g.level(at=(0, 3)), TypeError, "on= is the surface"), (lambda: g.backdrop(0), ValueError, "more than 0"),
                                (lambda: P.Ground(below=1, eye=3), ValueError, "don't go together"), (lambda: P.Ground(below=1, above=2, horizon=1), ValueError, "don't go together")):
        with pytest.raises(error, match=match):
            wrong()


# -- what a thing is by itself ----------------------------------------------------------------------------------------------
def disc(size=64, r=20.0, soft=1.0, off=(0, 0)) -> np.ndarray:
    y, x = np.mgrid[:size, :size] + .5
    return np.clip(.5 - (np.hypot(x - size / 2 - off[0], y - size / 2 - off[1]) - r) / soft, 0, 1)


def scene_of(cover, thing, back, light=True) -> np.ndarray:
    a = cover[..., None]
    return _code(_light(thing) * a + _light(back) * (1 - a)) if light else thing * a + back * (1 - a)


def laid(thing, rest) -> np.ndarray:
    return _code(_light(thing[..., :3]) * thing[..., 3:] + _light(rest) * (1 - thing[..., 3:]))


def test_what_is_taken_out_and_the_rest_are_the_painting_whatever_it_holds() -> None:
    """Laid back they give every pixel again: of any colours, any outline, any picture behind, one that has nothing to do with it too."""
    rng = np.random.default_rng(1)
    for k in range(12):
        shown, back = rng.random((64, 64, 3)), rng.random((64, 64, 3)) * (k % 3 > 0)
        for cover in (disc(), disc(soft=9), disc(r=1.2), rng.random((64, 64)), (disc() > .5) * 1.0):
            for band in (0, 3):
                thing, rest = taken(shown, back, cover, band)
                assert np.abs(laid(thing, rest) - shown).max() < 1e-6 and 0 <= min(thing.min(), rest.min()) and max(thing.max(), rest.max()) <= 1


@pytest.mark.parametrize("light", [True, False])
@pytest.mark.parametrize("thing, back", [((0, 0, 0), (1, 1, 1)), ((1, 1, 1), (0, 0, 0)), ((.7, .2, .1), (.2, .5, .8)), ((.5, .5, .5), (.55, .5, .5))])
def test_a_thing_takes_none_of_its_old_background_along(thing, back, light) -> None:
    """Its colour goes to its very edge, however the painter's program mixed that, and nothing of it stays behind."""
    thing, back, cover = np.full((64, 64, 3), thing, float), np.full((64, 64, 3), back, float), disc()
    shown = scene_of(cover, thing, back, light)
    for outline, band in ((cover, 0), ((cover > .5) * 1.0, 3), (disc(r=19), 3), (disc(r=21, off=(.7, 0)), 3)):
        own, rest = taken(shown, back, outline, band)
        assert np.abs(rest - back).max() < .031
        clear = np.abs(thing - back).max() > .2
        if clear and (light or band):
            assert (np.abs(own[..., :3] - thing) * own[..., 3:]).max() < (.02 if light else .15)  # as much of it as is seen
            assert np.abs(own[..., 3] - cover).max() < (.12 if light else .4)


def test_a_thing_as_thin_as_a_hair_is_taken_as_it_is_said() -> None:
    back, wire = np.full((40, 40, 3), .8), np.zeros((40, 40))
    wire[:, 20] = .6
    own, rest = taken(scene_of(wire, np.full((40, 40, 3), .1), back), back, wire)
    assert own[:, 20, 3] == pytest.approx(np.full(40, .6), abs=.2) and np.abs(rest - back).max() < .031


# -- the painting -----------------------------------------------------------------------------------------------------------
def pictures(high=90) -> tuple:
    """A cart before a post before an empty street, and each painting without the nearest."""
    wide, rng = high * 16 // 9, np.random.default_rng(2)
    empty = (90 + 60 * rng.random((high, wide, 3))).astype(np.uint8)
    post, both = empty.copy(), None
    post[20:70, 70:90] = (20, 30, 40)
    both = post.copy()
    both[45:80, 80:120] = (200, 40, 30)
    mask = np.zeros((2, high, wide, 3), np.uint8)
    mask[0, 20:70, 70:90] = mask[1, 45:80, 80:120] = 255
    return both, post, empty, mask


def test_what_was_taken_out_shows_what_is_behind_it_in_every_cut(shapes) -> None:
    both, post, empty, (at_post, at_cart) = pictures()
    view = P.Painting(both, behind=P.Painting(post, behind=empty), horizon=.8, below=1.6)
    before = view.cut()
    cart = view.take_out(at_cart)
    assert np.array_equal(before.node.fill_paint.node.pixels[..., :3], view.rest[..., :3])  # one cut before as well
    there = at_cart[..., 0] > 0
    assert np.abs(view.rest[there][:, :3].astype(int) - post[there]).max() <= 1 and np.abs(view.rest[~there][:, :3].astype(int) - both[~there]).max() <= 1
    pole = view.behind.take_out(at_post)
    assert np.abs(view.rest[..., :3].astype(int) - empty).max() <= 1  # and what is taken out behind it later is gone here too
    own = pole.node.fill_paint.node.pixels
    assert own[own[..., 3] == 255][:, :3] == pytest.approx(np.broadcast_to((20, 30, 40), (int((own[..., 3] == 255).sum()), 3)))  # whole, where the cart hid it
    assert isinstance(cart.copy(), type(cart)) and cart.copy()._of_painting is view and view.at_pixel(80, 45) == pytest.approx((0, 0))


def test_a_painting_is_as_large_as_said_and_its_parts_lie_where_they_are_painted(shapes) -> None:
    both, post, empty, _ = pictures()
    view = P.Painting(both, height=9, at=(1, .5))
    part = view.cut([(0, 0), (2, 0), (2, 1)], over=0)
    assert (part.width, part.height) == pytest.approx((2, 1)) and part.get_corner(P.DL)[:2] == pytest.approx((0, 0))
    use, whole = part.node.fill_paint.node, P.Rectangle(width=16, height=9, fill_color=P.ImagePaint(both, width=16), fill_opacity=1).shift((1, .5, 0)).node.fill_paint
    assert use.scale[:2] == pytest.approx((16, 9)) and whole.node.pixels.shape == use.pixels.shape
    assert view.cut([(-99, -99), (99, -99), (99, 99), (-99, 99)], over=0).width == pytest.approx(16)  # nothing is painted past its edge
    hole = view.cut(P.Difference(P.Square(4), P.Square(2)), over=.02)
    assert hole.width == pytest.approx(4.04) and len(hole.get_subpaths()) == 2 and min(np.ptp(np.array(q)[:, 0]) for q in hole.get_subpaths()) == pytest.approx(1.96)


def house(g) -> tuple:
    """Two sides of a house whose corner comes towards us, and its floor's edges: the outlines."""
    corner, left, right = (0, 6), (-3, 9), (3, 9)
    side = lambda a, b: [drawn(a[0], 0, a[1]), drawn(b[0], 0, b[1]), drawn(b[0], 3, b[1]), drawn(a[0], 3, a[1])]  # noqa: E731
    return side(left, corner), side(corner, right), [g.wall(drawn(a[0], 0, a[1]), to=drawn(b[0], 0, b[1])) for a, b in ((left, corner), (corner, right))]


def test_a_surface_goes_on_behind_what_is_before_it_and_not_before_that(shapes) -> None:
    """Two sides of a house meet at a corner that comes towards us: each ends there. In a room it goes away from us: each goes on behind the other."""
    _, view = P.Scene(), P.Painting(pictures()[0], horizon=HORIZON, below=BELOW, eye=EYE)
    a, b, (left, right) = house(view.ground)
    one, two = view.cut(a).at_distance(on=left), view.cut(b).at_distance(on=right)
    x = drawn(0, 0, 6)[0]
    assert one.get_right()[0] - x == pytest.approx(UNDER, rel=.05) and x - two.get_left()[0] == pytest.approx(UNDER, rel=.05)
    assert drawn(-3, 0, 9)[0] - one.get_left()[0] == pytest.approx(UNDER, rel=.2)  # past which nothing else is
    room = P.Painting(pictures()[0], horizon=HORIZON, below=BELOW, eye=EYE)
    g, far = room.ground, 12
    wall = room.cut([drawn(-3, 0, 5), drawn(-3, 0, far), drawn(-3, 3, far), drawn(-3, 3, 5)]).at_distance(on=g.wall(drawn(-3, 0, 5), to=drawn(-3, 0, far)))
    back = room.cut([drawn(-3, 0, far), drawn(3, 0, far), drawn(3, 3, far), drawn(-3, 3, far)]).at_distance(on=g.wall(drawn(-3, 0, far), to=drawn(3, 0, far)))
    x = drawn(-3, 0, far)[0]
    assert wall.get_right()[0] - x == pytest.approx(OVER, rel=.05) and x - back.get_left()[0] == pytest.approx(OVER, rel=.05)


def test_a_film_that_is_no_longer_the_painting_from_its_eye_is_refused(shapes) -> None:
    both, post, _, (_, at_cart) = pictures()

    def film(lay):
        view, scene = P.Painting(both, behind=post, horizon=HORIZON, below=BELOW, eye=EYE), P.Scene()
        scene.camera.stand_where_painted(view)
        cart, below = view.take_out(at_cart), [(-7, -4), (7, -4), (7, -.5), (-7, -.5)]
        scene.add(*lay(view, cart, below))
        scene.play(scene.camera.animate.travel(1))
        return scene.to_wire()

    assert film(lambda v, cart, below: [v.cut(below).at_distance(on=v.ground), cart.stand_on(v.ground)])
    with pytest.raises(Exception, match="is behind that: 9 from the painter's eye against"):
        film(lambda v, cart, below: [v.cut(below).at_distance(on=v.ground.backdrop(6)), cart.at_distance(9)])
    with pytest.raises(Exception, match="past its horizon there"):
        film(lambda v, cart, below: [v.cut([(-7, -4), (7, -4), (0, 3)]).at_distance(on=v.ground)])
    scene, view = P.Scene(), P.Painting(both, behind=post, horizon=HORIZON, below=BELOW, eye=EYE)
    scene.camera.stand_where_painted(view)
    cart = view.take_out(at_cart).stand_on(view.ground)
    road, lamp = view.cut([(-7, -4), (7, -4), (7, -.5), (-7, -.5)]).at_distance(on=view.ground), P.Lamp(direction=(.4, .8, .5))
    road.set_light(lamp, casts=cart)  # light on a painting, by the drawings' own words
    scene.add(road, cart)
    assert scene.to_wire()


def test_what_a_painting_says_no_to(shapes) -> None:
    both, post, _, (_, at_cart) = pictures()
    view = P.Painting(both)
    for wrong, match in ((lambda: P.Painting(both, horizon=1), "how far the eye was over the ground"), (lambda: P.Painting(both, height=3, width=4), "keeps its proportions"),
                         (lambda: P.Painting(both, behind=post[:50]), "as large to the pixel"), (lambda: view.take_out(at_cart), "nothing is painted behind it"),
                         (lambda: view.cut([(0, 0), (1, 1)]), "three corners"), (lambda: view.cut([(90, 0), (91, 0), (91, 1)]), "outside the painting"),
                         (lambda: P.Painting(both, behind=post).take_out(at_cart[:40]), "light where the thing is"), (lambda: P.Painting(P.Square(), behind=post), "is drawn there"),
                         (lambda: P.Painting(P.Square()).take_out(P.Circle()), "Its parts are its own shapes")):
        with pytest.raises(ValueError, match=match):
            wrong()
    art = P.VGroup(P.Square(2, fill_opacity=1), P.Circle(1))
    assert P.Painting(art).cut([(0, 0), (1, 0), (1, 1)]).clip is not None and len(P.Painting(art).cut()) == 2
