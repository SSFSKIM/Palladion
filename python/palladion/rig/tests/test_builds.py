"""What holds for every way of building a head: drawn or painted, its neck and shoulders drawn in one with it, by themselves or not at all, alone, as
views of one head or on a figure, with hair of any length and in any paint."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.light import covered
from palladion.rig.lining import DARK, _drawn, _lies
from palladion.rig.neck import ALONG
from palladion.rig.parts import map_of, outlines
from palladion.rig.reads import now

from .test_figure import girl, values
from .test_turnaround import NECK, skull, view

FOOT, SWAY = (0, NECK[1] - .5), P.Spring(2.4, .3)
#: Where a front view, one from three quarters and one from the side are drawn from.
SIDES = {"front": 0.0, "quarter": .6, "side": 1.57}


def bust(turned: float = 0.0):
    """A plain neck that goes on up behind the jaw, and shoulders, as they are seen so far round."""
    k = math.cos(turned)
    return P.Polygon(*((x * (k if abs(x) > 1 else 1), y, 0) for x, y in ((-.3, NECK[1] + .3), (-.3, -1.6), (-1.6, -2), (-1.6, -2.8), (1.6, -2.8), (1.6, -2), (.3, -1.6), (.3, NECK[1] + .3))),
                     fill_color="#c08058", fill_opacity=1, stroke_width=0)


def ring(outer, inner, begins, ends, n=60) -> list:
    """Between two ellipses, from one angle to another, a full turn being 2."""
    a = np.linspace(begins * math.pi, ends * math.pi, n)
    return [*np.c_[outer[0] * np.cos(a), outer[1] * np.sin(a)], *np.c_[inner[0] * np.cos(a), inner[1] * np.sin(a)][::-1]]


def flat(points, colour="#905030", **kw):
    return P.Polygon(*((x, y, 0) for x, y in points), fill_color=colour, **{"fill_opacity": 1, "stroke_width": 0} | kw)


#: Hair: a cap close to the skull that ends over the ears, one cut straight at the jaw, one that comes down on the shoulders in two locks.
HAIR = {"cap": lambda **kw: flat(ring((1.12, 1.45), (.86, .98), .02, .98), **kw),
        "bob": lambda **kw: flat([(-1.28, -.75), *ring((1.28, 1.6), (0, 0), 1, 0)[:60][::1], (1.28, -.75), (.86, -.75), (.84, .3), (.5, .78), (0, .88), (-.5, .78), (-.84, .3), (-.86, -.75)], **kw),
        "long": lambda **kw: P.VGroup(flat(ring((1.2, 1.55), (.82, 1.0), 0, 1), **kw), flat([(-1.2, .1), (-1.35, -1.3), (-1.1, -2.2), (-.72, -1.7), (-.86, -.6), (-.82, .1)], **kw),
                                      flat([(1.2, .1), (1.35, -1.3), (1.1, -2.2), (.72, -1.7), (.86, -.6), (.82, .1)], **kw))}


def painted(drawn, size=(5.2, 6.0), at=(0, -.4), fine: int = 60):
    """A picture of it."""
    rows, columns = round(size[1] * fine), round(size[0] * fine)
    box = (at[0] - size[0] / 2, at[1] - size[1] / 2, at[0] + size[0] / 2, at[1] + size[1] / 2)
    out = np.zeros((rows, columns, 4))
    for h in outlines(drawn):
        there = covered([lies(h)], box, (rows, columns))[..., None]
        out = out * (1 - there) + np.r_[h.node.base("fill_color"), 1.0] * there
    out[..., :3] /= np.maximum(out[..., 3:], 1e-9)
    return P.ImageMobject(np.rint(255 * out).astype(np.uint8), height=size[1]).shift((*at, 0))


def lies(h) -> tuple:
    M, t = map_of(h, None)
    return h.node.verbs, np.asarray(h.node.points, float).reshape(-1, 2) @ M.T + t


def build(side="front", by="drawn", stands="none", hair=None, **kw) -> P.Face:
    """One view. `stands`: "none", "body" (by itself), or in one with it: "given" with the head, "added" after, "behind" after and behind it, "one" as one
    outline or picture with it, "group" as one drawing of two outlines."""
    paint, yaw = {"drawn": lambda m: m, "painted": painted}[by], SIDES[side]
    more = {"none": {}, "body": {"body": bust(), "collar": FOOT}}.get(stands, {"collar": FOOT})
    art = {"given": lambda: [paint(bust()), paint(skull())], "group": lambda: [P.VGroup(paint(bust()), paint(skull()))], "one": lambda: [paint(P.VGroup(bust(), skull())) if by == "painted" else whole()]}.get(stands, lambda: [paint(skull())])()
    f = _view_of(yaw, art, **more | kw)
    if stands in ("added", "behind"):
        f.add(paint(bust()), behind=stands == "behind")
    if hair is not None:
        f.add(paint(HAIR[hair]()) if isinstance(hair, str) else hair, over=1.3, loose=SWAY)
    return f


def whole():
    """A head and all below it as one outline."""
    a = np.linspace(-.40 * math.pi, 1.40 * math.pi, 60)
    ends = [(-.3, -1.6), (-1.6, -2), (-1.6, -2.8), (1.6, -2.8), (1.6, -2), (.3, -1.6)]
    return P.Polygon(*((x, y, 0) for x, y in [*np.c_[np.cos(a), 1.3 * np.sin(a)], *ends]), fill_color="#eab38a", fill_opacity=1, stroke_width=0)


def _view_of(yaw, art, **kw):
    from . import test_turnaround as T

    was, T.skull = T.skull, lambda: art[0]
    try:
        return view(yaw, *art[1:], **kw)
    finally:
        T.skull = was


def placed(f, where: str):
    """A view alone, as one of a head's, or on a figure; and what is told to turn."""
    if where == "alone":
        return f, f, None
    if where == "views":
        h = P.Head(f, mirrored=False)
        return h, h, None
    g = girl()
    g.add(f.scale(.3).move_to(g["head"].get_center()), on="head")
    return g, f, g


def moved(f) -> dict:
    """How far each drawing on a view is from how it was drawn, at this line."""
    return {(how, k): f._posed(("art", how), shape.points, h) - shape.points for how, them in f._art.items() for k, (h, shape, *_) in enumerate(them)}


def goes(h, yaw: float) -> float:
    """That turn, or as far to that side as the drawing goes."""
    return float(np.clip(yaw, *h._goes_to()[0]))


def bodies(f) -> list:
    """The ways of a view's shoulders to bend, each with a path."""
    if f._body is not None:
        return [(("body", None), f._body[2][0])]
    return [(("art", how), them[0][0]) for how, them in f._art.items() if how[2] == "body" or how[0] == 1 and them and min(s.points[:, 1].min() for _, s, *_ in them) < -2]


ENDS, CHEST = [(-1.6, -2.4), (1.6, -2.4)], [(0, -2.4)]
STANDS = ("none", "body", "given", "added", "behind", "one", "group")
VIEWS = [(side, by, stands) for side in SIDES for by in ("drawn", "painted") for stands in STANDS]


@pytest.mark.parametrize("where", ["alone", "views", "figure"])
@pytest.mark.parametrize("by", ["drawn", "painted"])
@pytest.mark.parametrize("side", SIDES)
def test_at_its_own_side_a_view_is_as_it_was_drawn(side, by, where) -> None:
    for stands, hair in zip(STANDS, ("bob", "long", "cap", None, "long", "bob", "cap")):
        if where != "alone" and stands == "body":
            continue  # it is the head's or the figure's
        f = build(side, by, stands, hair)
        whole_, _, _ = placed(f, where)
        s = P.Scene()
        s.add(whole_)
        assert all(np.abs(d).max() < 1e-6 for d in moved(f).values()), stands


@pytest.mark.parametrize("by", ["drawn", "painted"])
@pytest.mark.parametrize("side, stands", [(side, stands) for side in SIDES for stands in STANDS[1:]])
def test_shoulders_follow_a_turn_by_one_share_however_they_are_built(side, stands, by) -> None:
    round_ = lambda yaw: ALONG * math.pi / 2 * math.sin(yaw) * abs(math.sin(yaw))  # noqa: E731
    wide = lambda f, how, path: float(np.ptp(f._posed(how, np.array(ENDS), path)[:, 0]))  # noqa: E731
    own = SIDES[side]
    f = build(side, by, stands)
    assert bodies(f)
    for yaw in (goes(f, y) for y in (0.0, .6, 1.57)):
        f.set(turn=yaw)
        for how, path in bodies(f):
            assert wide(f, how, path) / 3.2 == pytest.approx(math.cos(round_(yaw)) / math.cos(round_(own)), abs=.004), (yaw, how)
    if stands == "body":  # which is one under all views, seen from the front
        h = P.Head(build(side, by), body=bust(), collar=FOOT, mirrored=False)
        for yaw in (goes(h, 0.0), goes(h, 1.57)):
            assert wide(h.set(turn=yaw), ("body", None), h._body[2][0]) / 3.2 == pytest.approx(math.cos(round_(yaw)), abs=.004)
        return
    h = P.Head(f := build(side, by, stands), mirrored=False)
    for yaw in (own, goes(h, 1.57)):
        h.set(turn=yaw)
        for how, path in bodies(f):
            assert wide(f, how, path) / 3.2 == pytest.approx(math.cos(round_(yaw)) / math.cos(round_(own)), abs=.004), (yaw, how)


@pytest.mark.parametrize("stands", STANDS[1:])
def test_a_neck_keeps_its_length_and_its_foot_stays(stands) -> None:
    rows = [(x, NECK[1] - y) for y in (0, .15, .3, .45) for x in (-.3, .3)]
    for says in ({"nod": .3}, {"nod": -.3}, {"tilt": .3, "turn": .4}, {"turn": -.4}):
        f = build("front", "drawn", stands, follows=0).set(**says)
        for how, path in bodies(f):
            assert np.allclose(f._posed(how, np.array([FOOT, *ENDS, *CHEST]), path), [FOOT, *ENDS, *CHEST], atol=1e-6), (how, says)
            q = f._posed(how, np.array(rows), path).reshape(4, 2, 2).mean(1)
            if stands not in ("one", "group"):  # of which what lies so high is the jaw
                assert np.linalg.norm(np.diff(q, axis=0), axis=1).sum() == pytest.approx(.45, rel=.06), (how, says)


def test_what_lies_side_by_side_in_one_drawing_goes_one_way() -> None:
    """The shadow on a neck and the skin about it, of a tracer: or they come apart."""
    for stands in ("one", "group"):
        assert len(build("front", "drawn", stands)._art) == 1
    assert len(build("front", "drawn", "given")._art) == 2


def test_a_hood_behind_a_head_stays_on_the_shoulders() -> None:
    """One outline round the head and down on them."""
    for says in ({"turn": .4}, {"tilt": .3}):
        f = build("front", "drawn", "given", follows=0)
        f.add(flat([(-1.6, -2.8), (-1.5, .2), *ring((1.5, 1.9), (0, 0), 1, 0)[:60], (1.5, .2), (1.6, -2.8)], "#445566"), behind=True)
        how, h = next((how, them[0][0]) for how, them in f._art.items() if how[1])
        f.set(**says)
        low, high = [(-1.5, -2.6), (1.5, -2.6), (0, -2)], [(0, 1.7), (.4, .5)]
        assert np.allclose(f._posed(("art", how), np.array(low), h), low, atol=1e-6)
        assert np.abs(f._posed(("art", how), np.array(high), h) - high).max() > .1


def test_shoulders_in_one_with_a_view_do_not_pull_at_its_hair() -> None:
    def hair(stands, high) -> np.ndarray:
        """The hair of a front view and a side view half way between them."""
        views = [build("front", "drawn", stands, "bob"), build("side", "drawn", stands, HAIR["bob"]().stretch(high, 1))]
        P.Head(*views, mirrored=False).set(turn=.78)
        return [v._front[0].get_all_points()[:, :2] for v in views]

    for a, b in zip(hair("none", 1.2), hair("given", 1.2)):
        assert np.abs(a - b).max() < .03


@pytest.mark.parametrize("stands", STANDS)
def test_a_chin_goes_with_its_mouth_and_with_its_head(stands) -> None:
    """Whatever it is drawn in one with."""
    f = build("front", "drawn", stands)
    how, h = next((how, h) for how, them in f._art.items() for h, s, *_ in them if s.points[:, 1].max() > 1.2)
    chin = lambda: f._posed(("art", how), np.array([(0, -1.25), (0, -.4)]), h)[0]  # noqa: E731
    was = chin()
    f.set("laughing")
    assert was[1] - chin()[1] > .1
    turned = {k: build("front", "drawn", k).set(turn=.4) for k in ("none", stands)}
    x = [t._posed(("art", w), np.array([(0, -1.25)]), p)[0, 0] for t in turned.values() for w, p in [next((how, h) for how, them in t._art.items() for h, s, *_ in them if s.points[:, 1].max() > 1.2)]]
    assert x[-1] == pytest.approx(x[0], abs=.03)


def seen_of_the_inside(f, *also) -> float:
    """How large what is seen of the inside of the hair is, as the head is drawn, in the drawing's units."""
    box, size = (-2, -3, 2, 2), (500, 400)
    y, x = np.mgrid[:size[0], :size[1]] + .5
    at = np.stack([box[0] + x / 100, box[3] - y / 100], -1)
    there = lambda paths: _drawn(paths, [_lies(h) for h in paths], at, box)[1]  # noqa: E731
    before = [h for part in (f._under, f._skin, f._front, *also) for h in outlines(part)]
    return float(((covered([_lies(s) for s in insides(f)], box, size, apart=True) > .5) & ~there(before)).sum()) / 1e4


def insides(f) -> list:
    return [s for inside, _ in f._linings for s in inside.shapes]


@pytest.mark.parametrize("hair", HAIR)
@pytest.mark.parametrize("by", ["drawn", "painted"])
@pytest.mark.parametrize("side", SIDES)
def test_nothing_dark_is_seen_at_rest_that_was_not_drawn(side, by, hair) -> None:
    for stands in STANDS:
        f = build(side, by, stands, hair)
        assert insides(f), stands
        assert seen_of_the_inside(f) < .003, stands


def test_the_inside_of_short_hair_ends_with_it_in_one_piece() -> None:
    for hair, low in (("cap", .02), ("bob", -.75)):
        f = build("front", "drawn", "given", hair)
        s, = insides(f)
        p = s.points[::4, :2]
        assert low - .02 < p[:, 1].min() < low + .3
        way = np.diff(np.r_[p, p[:1]], axis=0)
        turns = np.abs(np.angle(np.exp(1j * np.diff(np.unwrap(np.arctan2(way[:, 1], way[:, 0]))))))
        assert turns.sum() < 8 * math.pi  # no teeth: twice round for a band, and once more for each of its ends


BROWN = np.array([0x90, 0x50, 0x30]) / 255


def with_hair(hair, **kw) -> P.Face:
    return build("front", "drawn", "given", hair, **kw)


def tone(f) -> np.ndarray:
    f._settle()
    return now(insides(f)[0].node.base("fill_color"), "its colour") / DARK


def much(f) -> list:
    f._settle()
    return [round(float(now([s.node.base("fill_opacity")], "how much there is of it")[0]), 6) for s in insides(f)]


@pytest.fixture
def _theme():
    before = P.current_theme()
    yield
    P.set_theme(before)


def test_the_inside_has_the_colour_of_its_hair_whatever_says_that(_theme, pld_ir, tmp_path) -> None:  # noqa: F811
    P.set_theme(P.Theme(coat="#905030"))
    told = [with_hair(HAIR["bob"](colour="coat")), with_hair(HAIR["bob"](colour=P.LinearGradient({0: "coat", 1: "coat"}))),
            with_hair(P.VGroup(HAIR["bob"](colour="#112233")).recolor({"#112233": "coat"}))]
    s = P.Scene(fps=10)
    for i, f in enumerate(told):
        assert np.allclose(tone(f), BROWN, atol=.01)
        insides(f)[0].node.key = f"inside {i}"
        s.add(f)
    s.wait(.1)
    s.play(s.animate(run_time=.3).set_theme(P.Theme(coat="#205080")))
    s.wait(.1)
    last = values(s, tmp_path, pld_ir)[-1]
    for i in range(3):
        assert np.allclose([float.fromhex(v) for v in last[f"inside {i}"]["properties"]["fill_color"]], np.array([0x20, 0x50, 0x80]) / 255 * DARK, atol=.01), i
    P.set_theme(P.DEFAULT_THEME)
    for paint in ("#205080", P.LinearGradient({0: "#104070", 1: "#306090"})):
        f = with_hair(hair := HAIR["bob"]())
        hair.set_fill(paint)
        P.Scene().add(f)
        assert np.allclose(now(insides(f)[0].node.base("fill_color"), "it") / DARK, np.array([0x20, 0x50, 0x80]) / 255, atol=.01)


def test_the_inside_is_there_as_its_hair_is() -> None:
    v = P.ValueTracker(.4)
    f = with_hair(HAIR["bob"](fill_opacity=v.value))
    assert much(f) == [.4] and np.allclose(tone(f), BROWN, atol=.01)
    v.set_value(.7)
    assert much(f) == [.7]
    f = with_hair(hair := HAIR["long"]())  # of three outlines
    hair[0].set_opacity(.3)
    assert much(f) == [1]
    hair.set_opacity(.3)
    assert much(f) == [.3]
    hair.visible = False
    assert much(f) == [0]
    long, short = HAIR["long"](), HAIR["bob"]()
    f = with_hair(long).add(short, over=1.3, loose=SWAY)
    short.visible = False
    assert much(f) == [1, 0]
    short.visible, long.visible = True, False
    assert much(f) == [0, 1]
    twin = f.copy()
    long.visible = True
    assert much(f) == [1, 1] and much(twin) == [0, 1]
    f.remove(long)
    assert len(f._behind) == 1 and much(f)[1] == 1
    P.Scene().add(f, twin)


@pytest.mark.parametrize("by", ["drawn", "painted"])
def test_hair_that_goes_takes_its_inside_along_in_the_film(by, pld_ir, tmp_path) -> None:  # noqa: F811
    def film(goes) -> list:
        f, s = build("front", by, "given", hair := {"drawn": lambda m: m, "painted": painted}[by](HAIR["bob"]())), P.Scene(fps=10)
        insides(f)[0].node.key = "inside"
        s.add(f)
        s.wait(.2)
        goes(s, hair)
        s.wait(.2)
        return [float.fromhex(frame["inside"]["properties"]["fill_opacity"][0]) for frame in values(s, tmp_path, pld_ir)]

    seen = film(lambda s, hair: s.play(P.FadeOut(hair, run_time=.4)))
    assert seen[0] == 1 and 0 < seen[3] < 1 and seen[-1] == 0
    assert film(lambda s, hair: s.remove(hair))[-1] == 0 and film(lambda s, hair: s.wait(.1))[-1] == 1


@pytest.mark.parametrize("where", ["alone", "views", "figure"])
def test_every_build_builds(where) -> None:
    s = P.Scene()
    for i, (side, by, stands) in enumerate(VIEWS):
        if where != "alone" and stands == "body":
            continue
        it, told, on = placed(build(side, by, stands, (*HAIR, None)[i % 4]), where)
        s.add(it)
        if on is None:
            s.play(told.animate(run_time=.1).set("happy", turn=.2 + SIDES[side]))
        else:
            s.play(on.animate(run_time=.1).set_pose({"face": {"happy": 1, "turn": .2}}))
    assert s.to_wire()
