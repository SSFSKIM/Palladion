"""A painting whose space the camera travels through (`palladion.painting`): where its surfaces are, how it is cut, and what is refused by name."""

from __future__ import annotations

import os
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.glyphs.structure import TypesetToolProvider
from palladion.mobject import planes, set_measure_provider
from palladion.painting import ALONE, OVER, UNDER, _code, _covered, _light, taken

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


def test_a_level_is_as_high_as_said_whoever_asks(shapes) -> None:
    """A table is a ground of its own, with its own feet: a wall on it, a roof over a place of it and a part of a painting that lies on it all find it there."""
    g = ground()
    table = g.level(.8)
    assert stands(table.wall(drawn(0, .8, 6), to=drawn(2, .8, 9)), 1, 3, 7.5) < 1e-6
    assert g.through(table.place(drawn(0, .8, 6)), table.place(drawn(2, .8, 6)), drawn(0, 0, 9)).drawn(*drawn(1, .4, 7.5))[2] == pytest.approx(EYE - 7.5)
    assert stands(g.level(at=drawn(1, .8, 5), on=table), 3, .8, 4) < 1e-6
    view = P.Painting(np.full((90, 160, 3), 9, np.uint8), horizon=HORIZON, below=BELOW, eye=EYE)
    corners = [drawn(x, .8, z) for x, z in ((-1, 5), (1, 5), (1, 8), (-1, 8))]
    top = view.cut(corners).at_distance(on=view.ground.level(.8))
    assert top._ahead()(np.array([drawn(0, .8, 6)])) == pytest.approx(6)


def test_a_plan_on_three_places_goes_from_the_first_to_the_second() -> None:
    g = ground()
    p, q = drawn(-1, 0, 8), drawn(1, 0, 8)
    for r in (drawn(0, 0, 12), drawn(0, 0, 5)):  # on either side of the line
        flat = lies(g.through(p, q, r))
        assert flat.at == pytest.approx((-1, -BELOW, 8)) and flat.u == pytest.approx((1, 0, 0)) and flat.v == pytest.approx((0, 0, 1), abs=1e-9)
    for three in ((p, q, p), (p, p, q), (p, q, q)):
        with pytest.raises(ValueError, match="are one place"):
            g.through(*three)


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
            assert (np.abs(own[..., :3] - thing) * own[..., 3:]).max() < (.035 if light else .15)  # as much of it as is seen
            assert np.abs(own[..., 3] - cover).max() < (.12 if light else .4)


def test_a_thing_as_thin_as_a_hair_is_taken_as_it_is_said() -> None:
    back, wire = np.full((40, 40, 3), .8), np.zeros((40, 40))
    wire[:, 20] = .6
    own, rest = taken(scene_of(wire, np.full((40, 40, 3), .1), back), back, wire)
    assert own[:, 20, 3] == pytest.approx(np.full(40, .6), abs=.2) and np.abs(rest - back).max() < .031


def test_a_painted_gap_is_no_slit_of_the_outline() -> None:
    """Two bars a pixel apart keep apart, whether their edges are looked for or taken as they are; two outlines drawn to one line leave no slit."""
    thing, back, bars = np.full((40, 40, 3), (.1, .1, .15)), np.full((40, 40, 3), (.8, .6, .4)), np.zeros((40, 40))
    bars[5:35, 8:19] = bars[5:35, 20:31] = 1
    for band in (0, 3):
        own, rest = taken(scene_of(bars, thing, back), back, bars, band)
        assert own[8:32, 19, 3].max() < .01 and own[8:32, 18, 3].min() > .99 and own[8:32, 20, 3].min() > .99, band
    wires = np.zeros((40, 40))
    wires[:, 18] = wires[:, 20] = 1
    for band in (0, 3):
        assert taken(scene_of(wires, thing, back), back, wires, band)[0][:, 19, 3].max() < .01, band
    whole, slit = np.maximum(bars, 0), bars.copy()
    whole[5:35, 8:31], slit[5:35, 19] = 1, .7
    assert taken(scene_of(whole, thing, back), back, slit)[0][8:32, 19, 3].min() > .99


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


def pixels(piece) -> np.ndarray:
    return piece.node.fill_paint.node.pixels


def test_what_was_taken_out_shows_what_is_behind_it_in_every_cut(shapes) -> None:
    both, post, empty, (at_post, at_cart) = pictures()
    view = P.Painting(both, behind=P.Painting(post, behind=empty), horizon=.8, below=1.6)
    before = view.cut()
    assert np.array_equal(pixels(before)[..., :3], both)
    cart = view.take_out(at_cart)
    there = at_cart[..., 0] > 0
    for now in (view.rest, pixels(before), pixels(view.cut()), pixels(view.behind.cut())):  # one cut before as well, and one of the painting behind
        assert np.abs(now[there][:, :3].astype(int) - post[there]).max() <= 1 and np.abs(now[~there][:, :3].astype(int) - both[~there]).max() <= 1
    pole = view.behind.take_out(at_post)
    assert np.abs(pixels(before)[..., :3].astype(int) - empty).max() <= 1  # and what is taken out behind it later is gone here too
    own = pixels(pole)
    assert own[own[..., 3] == 255][:, :3] == pytest.approx(np.broadcast_to((20, 30, 40), (int((own[..., 3] == 255).sum()), 3)))  # whole, where the cart hid it
    assert isinstance(cart.copy(), type(cart)) and cart.copy()._of_painting is view and view.at_pixel(80, 45) == pytest.approx((0, 0))
    assert all(np.array_equal(v.picture[..., :3], given) for v, given in zip(view._stack(), (both, post, empty)))  # nothing is written into what was given


def test_a_look_before_the_end_is_of_what_was_said_so_far(shapes) -> None:
    """A colour that is faded, a copy and a part that was cut follow what is taken out after them."""
    both, post, _, (_, at_cart) = pictures()
    view = P.Painting(both, behind=post)
    night, copy = view.cut().fade_to("#000000", .5), view.cut().copy()
    assert pixels(night)[60, 100, 0] == 100
    view.take_out(at_cart)
    assert abs(int(pixels(night)[60, 100, 0]) - post[60, 100, 0] / 2) <= 1 and np.array_equal(pixels(copy), view.rest)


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


def laid_together(view) -> np.ndarray:
    """What a stack of paintings shows from its painter's eye: all that is left, and over it what was taken out, the farthest first."""
    out = _light(view.rest[..., :3] / 255)
    for it in reversed(view._stack()):
        for t in it._things:
            own = view._solved().things[id(t)]
            a = own[..., 3:] / 255
            out[t.about] = _light(own[..., :3] / 255) * a + out[t.about] * (1 - a)
    return np.rint(_code(out) * 255)


def chain_of(rng, seed: int, high=60, wide=80, deep=4) -> tuple[list, list]:
    """Pictures of which each has a thing more than the one before it, and those things: soft, thin and faint ones."""
    base = rng.random((high // 6 + 1, wide // 6 + 1, 3)).repeat(6, 0).repeat(6, 1)[:high, :wide]
    chain, covers = [np.rint((base * .6 + .4 * rng.random((high, wide, 3)) * (seed % 3)).clip(0, 1) * 255).astype(np.uint8)], []
    for _ in range(deep - 1):  # painted over what is behind it, and the painter's hand is never twice the same
        soft, mask = rng.choice([1, 5, 12]), disc(80, rng.choice([1.2, 6, 15]), 1.0)[10:70]
        mask = np.maximum(mask, disc(80, 18, soft, rng.integers(-20, 20, 2))[10:70] * rng.choice([.3, 1]))
        again = np.clip(chain[-1] / 255 + rng.normal(0, .004 * (seed % 2), (high, wide, 3)), 0, 1)
        chain.append(np.rint(scene_of(mask, np.full((high, wide, 3), rng.random(3)), again, bool(rng.integers(2))) * 255).astype(np.uint8))
        covers.append(np.rint(mask[..., None].repeat(3, 2) * 255).astype(np.uint8))
    return chain, covers


@pytest.mark.parametrize("seed", range(24))
def test_whatever_is_taken_out_the_first_frame_is_the_painting(shapes, seed) -> None:
    """Random pictures and random outlines, out of any levels of a chain."""
    rng = np.random.default_rng(seed)
    chain, covers = chain_of(rng, seed, deep=int(rng.integers(2, 5)))
    view = None
    for picture in chain:
        view = P.Painting(picture, behind=view)
    for k, it in enumerate(view._stack()[:-1]):
        for _ in range(rng.integers(3)):
            piece = it.take_out(covers[-1 - k], edge=int(rng.choice([0, 3])))
            thing = piece._thing  # its shape goes round all of it, faint as it may be
            inside = _covered([(piece.node.verbs, piece.node.points)], (-view.width / 2, -4, view.width / 2, 4), chain[0].shape[:2])
            assert inside[thing.about][pixels(piece)[..., 3] > 0].min(initial=1) > .99
            assert np.abs(laid_together(view) - chain[-1]).max() <= 2, k


@pytest.mark.parametrize("seed", range(3))
def test_the_order_in_which_it_is_said_makes_no_difference(shapes, seed) -> None:
    """Every order of a script's lines, as far as what one names is there, gives one and the same package: two things out of the first of three paintings, one out of
    the second, a cut of each, taken before or after the paintings before them are made; and lines between that are refused."""
    both, post, empty, (at_post, at_cart) = pictures()
    first = np.zeros_like(both)
    first[50:75, 10:30], both[50:75, 10:30] = 255, (30, 160, 60)
    first[20:30, 120:140], both[20:30, 120:140] = 90 * seed, (250, 250, 240)
    wall, road = [(-7, 0), (7, 0), (7, 3), (-7, 3)], [(-7, -4), (7, -4), (7, -.5), (-7, -.5)]
    eye = dict(horizon=HORIZON, below=BELOW, eye=EYE)
    on = lambda x, ground, lies=False: x.at_distance(on=ground) if lies else x.stand_on(ground)  # noqa: E731  at one line: the package says which named the ground first
    does = {  # by what they need
        "plate": ((), lambda v: P.Painting(empty)), "middle": (("plate",), lambda v: P.Painting(post, height=8, behind=v["plate"], **eye)), "front": (("middle",), lambda v: P.Painting(both, behind=v["middle"])),
        "cart": (("front",), lambda v: on(v["front"].take_out(at_cart), v["front"].ground)), "bush": (("front",), lambda v: on(v["front"].take_out(first, edge=0), v["front"].ground)),
        "post": (("middle",), lambda v: on(v["middle"].take_out(at_post), v["middle"].ground)), "road": (("middle",), lambda v: on(v["middle"].cut(road), v["middle"].ground, True)),
        "wall": (("front",), lambda v: v["front"].cut(wall).at_distance(on=v["front"].ground.backdrop(40))),
        "wrong": (("middle",), lambda v: refused(lambda: P.Painting(both, height=9, behind=v["middle"]), lambda: v["middle"].take_out(at_post[:9]), lambda: v["plate"].take_out(at_post)))}

    def refused(*what) -> None:
        for one in what:
            with pytest.raises(ValueError):
                one()

    def orders(done: tuple):
        if len(done) == len(does):
            yield done
        for name, (needs, _) in does.items():
            if name not in done and set(needs) <= set(done):
                yield from orders((*done, name))

    every, wires = list(orders(())), set()
    assert len(every) > 1000
    for order in [every[0], every[-1], *(every[k] for k in np.random.default_rng(seed).permutation(len(every))[:60])]:
        v = {}
        for name in order:
            v[name] = does[name][1](v)
        scene = P.Scene()
        scene.camera.stand_where_painted(v["front"])
        scene.add(*(v[k] for k in ("wall", "road", "post", "bush", "cart")))
        wires.add(scene.to_wire())
        assert np.abs(laid_together(v["front"]) - both).max() <= 2
    assert len(wires) == 1


def test_what_is_nearer_is_no_part_of_what_is_behind_it(shapes) -> None:
    """A cart covers a twentieth of a post that is taken out of the painting without the cart: nothing red stays on the post, whichever was said first."""
    _, post, empty, (at_post, _) = pictures()
    both, at_cart = post.copy(), np.zeros_like(post)
    both[60:70, 85:140], at_cart[60:70, 85:140] = (220, 30, 20), 255
    for first in (True, False):
        view = P.Painting(both, behind=P.Painting(post, behind=empty))
        pole = view.behind.take_out(at_post) if first else None
        cart = view.take_out(at_cart)
        own = pixels(pole or view.behind.take_out(at_post))
        assert np.abs(own[own[..., 3] > 0][:, :3].astype(int) - (20, 30, 40)).max() <= 12 and (pixels(cart)[..., 3] > 0).sum() > 500


def test_what_is_faint_is_taken_whole_or_not_at_all(shapes) -> None:
    """Smoke, all of it under half: with its outline as it is said and with its edge looked for, nothing of it is lost; a thing of which nothing is there is refused."""
    empty = np.full((90, 160, 3), 90, np.uint8)
    smoke = disc(160, 30, 40)[35:125] * .4
    both = np.rint(scene_of(smoke, np.ones((90, 160, 3)), empty / 255) * 255).astype(np.uint8)
    mask = np.rint(smoke[..., None].repeat(3, 2) * 255).astype(np.uint8)
    for edge in (0, 3):
        view = P.Painting(both, behind=empty)
        plume = view.take_out(mask, edge=edge)
        assert np.abs(laid_together(view) - both).max() <= 2 and plume.width > 6 * view.width / 16
    view.take_out(mask, edge=3)  # the same once more
    scene = P.Scene()
    scene.add(view.cut())
    with pytest.raises(Exception, match="nothing of it is seen there: .* has all of it") as e:
        scene.to_wire()
    assert "test_painting.py" in str(e.value)


def test_two_wires_a_pixel_apart_carry_nothing_between_them(shapes) -> None:
    back = np.full((90, 160, 3), (200, 150, 100), np.uint8)
    wires, mask = back.copy(), np.zeros_like(back)
    for x in (80, 82):
        wires[10:80, x], mask[10:80, x] = (20, 20, 30), 255
    for edge in (0, 3):
        view = P.Painting(wires, behind=back)
        own, about = (lambda p: (pixels(p), p._thing.about))(view.take_out(mask, edge=edge))
        assert own[20:70, 81 - about[1].start, 3].max() == 0 and own[20:70, 80 - about[1].start, 3].min() == 255, edge


def test_paintings_behind_one_another_are_one_picture(shapes) -> None:
    both, post, empty, (at_post, at_cart) = pictures()
    plate = P.Painting(post, behind=empty)
    view = P.Painting(both, height=9, at=(1, .5), behind=plate, horizon=HORIZON, below=BELOW)
    assert all((v.height, v.middle) == (9, (1, .5)) and v.ground is view.ground for v in view._stack())
    glass = np.dstack([post, np.full(post.shape[:2], 128, np.uint8)])
    for wrong, match in ((lambda: P.Painting(both, behind=P.Painting(post, height=9)), "one picture"), (lambda: P.Painting(both, behind=glass), "see-through"), (lambda: P.Painting(glass, behind=empty), "see-through"),
                         (lambda: P.Painting(both, behind=plate), "already"), (lambda: P.Painting(both, horizon=1, below=2, behind=P.Painting(post, horizon=.5, below=2)), "One eye"),
                         (lambda: P.Painting(both, height=9, behind=P.Painting(post, height=8)), "one picture")):
        with pytest.raises(ValueError, match=match):
            wrong()
    alone = P.Painting(post, behind=empty)
    with pytest.raises(ValueError, match="9 high at|8 high at"):
        alone.cut(), P.Painting(both, height=9, behind=alone)
    assert alone.height == 8 and not alone._fronts  # what was refused has changed nothing
    first, scene = P.Painting(both, behind=P.Painting(post, behind=empty)), P.Scene()
    pole = first.behind.take_out(at_post)
    scene.add(first.cut(), pole)
    with pytest.raises(Exception, match="Take out what stands before it"):
        scene.to_wire()
    first.take_out(at_cart)
    assert pole._holds(np.array([first.at_pixel(75, 30), first.at_pixel(85, 60), first.at_pixel(60, 30)])).tolist() == [True, True, False]
    scene.to_wire()


def test_a_part_of_a_part_is_inside_it(shapes) -> None:
    both, post, _, (_, at_cart) = pictures()
    view = P.Painting(both, behind=post)
    left = view.cut([(-7, -4), (0, -4), (0, 4), (-7, 4)], over=0)
    top = left.cut([(-7, 0), (7, 0), (7, 4), (-7, 4)], over=0)
    assert (top.get_left()[0], top.get_right()[0], top.get_bottom()[1]) == pytest.approx((-7, 0, 0), abs=1e-6)
    assert left.cut([(-3, -9), (9, -9), (9, 9), (-3, 9)], over=0).get_right()[0] == pytest.approx(0, abs=1e-6)
    with pytest.raises(ValueError, match="outside the part that it is cut from"):
        left.cut([(1, 0), (2, 0), (2, 1)])
    cart = view.take_out(at_cart)
    side = cart.cut([(-7, -4), (1.5, -4), (1.5, 4), (-7, 4)])
    assert side.width < 2 and side._holds(np.array([view.at_pixel(90, 60), view.at_pixel(110, 60), view.at_pixel(70, 60)])).tolist() == [True, False, False]
    assert np.array(planes._sides(cart, "", (0, -1), (-1, 0))) == pytest.approx(np.array([view.at_pixel(100, 80), view.at_pixel(80, 62.5)]))  # its foot is where it is painted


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
    assert drawn(-3, 0, 9)[0] - one.get_left()[0] == pytest.approx(ALONE, rel=.2)  # past which nothing else is
    room = P.Painting(pictures()[0], horizon=HORIZON, below=BELOW, eye=EYE)
    g, far = room.ground, 12
    wall = room.cut([drawn(-3, 0, 5), drawn(-3, 0, far), drawn(-3, 3, far), drawn(-3, 3, 5)]).at_distance(on=g.wall(drawn(-3, 0, 5), to=drawn(-3, 0, far)))
    back = room.cut([drawn(-3, 0, far), drawn(3, 0, far), drawn(3, 3, far), drawn(-3, 3, far)]).at_distance(on=g.wall(drawn(-3, 0, far), to=drawn(3, 0, far)))
    x = drawn(-3, 0, far)[0]
    assert wall.get_right()[0] - x == pytest.approx(OVER, rel=.05) and x - back.get_left()[0] == pytest.approx(OVER, rel=.05)


def test_a_side_of_a_thing_leaves_its_edge_whole(shapes) -> None:
    """The edge of what was taken out is in its pixels: its two sides, cut along the same outline, go past that, and meet as two walls do."""
    empty = np.full((1080, 1920, 3), 200, np.uint8)
    view = P.Painting(empty, behind=empty // 2, horizon=HORIZON, below=BELOW, eye=EYE)
    a, b, (left, right) = house(view.ground)
    box = view.take_out(P.Union(P.Polygon(*[(*p, 0) for p in a]), P.Polygon(*[(*p, 0) for p in b])))
    sky, one, two = view.cut().at_distance(on=view.ground.backdrop()), box.cut(a).at_distance(on=left), box.cut(b).at_distance(on=right)
    x, pixel = drawn(0, 0, 6)[0], 8 / 1080
    assert one.get_right()[0] - x == pytest.approx(UNDER, rel=.05) and x - two.get_left()[0] == pytest.approx(UNDER, rel=.05)
    assert drawn(-3, 0, 9)[0] - one.get_left()[0] > 2 * pixel and two.get_right()[0] - drawn(3, 0, 9)[0] > 2 * pixel and sky.width == pytest.approx(128 / 9)


def test_a_room_before_a_sky_keeps_its_seams(shapes) -> None:
    """The sky is all of the painting, laid far away: each part goes on behind the one that is nearest beside it all the same."""
    room = P.Painting(pictures()[0], horizon=HORIZON, below=BELOW, eye=EYE)
    g, far = room.ground, 12
    sky = room.cut().at_distance(on=g.backdrop())
    wall = room.cut([drawn(-3, 0, 5), drawn(-3, 0, far), drawn(-3, 3, far), drawn(-3, 3, 5)]).at_distance(on=g.wall(drawn(-3, 0, 5), to=drawn(-3, 0, far)))
    back = room.cut([drawn(-3, 0, far), drawn(3, 0, far), drawn(3, 3, far), drawn(-3, 3, far)]).at_distance(on=g.wall(drawn(-3, 0, far), to=drawn(3, 0, far)))
    x = drawn(-3, 0, far)[0]
    assert wall.get_right()[0] - x == pytest.approx(OVER, rel=.05) and x - back.get_left()[0] == pytest.approx(OVER, rel=.05)
    assert back.get_right()[0] - drawn(3, 0, far)[0] == pytest.approx(UNDER, rel=.2) and sky.width == pytest.approx(128 / 9)  # past which the sky is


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
    with pytest.raises(Exception, match="was taken out from before .* is behind that"):  # one side of it, too
        film(lambda v, cart, below: [v.cut().at_distance(on=v.ground.backdrop(6)), cart.cut([(-7, -4), (1, -4), (1, 4), (-7, 4)]).at_distance(9)])
    with pytest.raises(Exception, match="is behind that"):  # a strip of a few pixels across it, a thousandth of it
        film(lambda v, cart, below: [v.cut([(-7, -2), (7, -2), (7, -1.8), (-7, -1.8)]).at_distance(on=v.ground.backdrop(6)), cart.at_distance(9)])
    with pytest.raises(Exception, match="is behind that"):  # and one thinner than half a pixel
        film(lambda v, cart, below: [v.cut([(-7, -2), (7, -2), (7, -1.97), (-7, -1.97)], over=0).at_distance(on=v.ground.backdrop(6)), cart.at_distance(9)])
    other = P.Painting(np.full((200, 300, 3), 40, np.uint8), height=6, at=(1, 1))  # one that has nothing to do with it
    assert film(lambda v, cart, below: [other.cut().at_distance(7), v.cut(below).at_distance(on=v.ground), cart.stand_on(v.ground)])
    mark = np.zeros_like(both)
    row = int(np.ceil((4 - HORIZON[1]) / 8 * 90 + .02))
    mark[row:row + 6, 20:60] = 255

    def marked(near):  # a mark on the road that reaches to a row under the horizon
        lit, scene = both.copy(), P.Scene()
        lit[mark[..., 0] > 0] = (250, 250, 250)
        view = P.Painting(lit, behind=both, horizon=HORIZON, below=BELOW, eye=EYE)
        scene.camera.stand_where_painted(view)
        scene.add(view.take_out(mark if near else np.roll(mark, -4, 0)).at_distance(on=view.ground))
        return scene.to_wire()

    assert marked(True)
    with pytest.raises(Exception, match="past its horizon there"):
        marked(False)
    assert film(lambda v, cart, below: [v.cut(below).at_distance(on=v.ground), cart.stand_on(v.ground, foot=(1, -2.5))])  # a floor doesn't cut what stands on it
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
