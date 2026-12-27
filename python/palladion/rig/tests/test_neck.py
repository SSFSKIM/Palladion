"""What a head stands on: a neck that keeps its length, shoulders that follow a large turn, and the inside of its hair behind it."""

from __future__ import annotations

import math
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.acting import Act
from palladion.rig.form import Form
from palladion.rig.lining import DARK
from palladion.rig.reads import now
from palladion.rig.neck import ALONG, Shoulders, Stand, UnderJaw

from .test_figure import FPS, girl, keys
from .test_turnaround import NECK, skull, view

FOOT = (0, NECK[1] - .5)
#: A neck of 4 rows of 2 places from behind the jaw to its foot, and the ends of the shoulders.
ROWS = [(x, NECK[1] - y) for y in (0, .15, .3, .45) for x in (-.3, .3)]
SHOULDERS = [(-1.6, -2.4), (1.6, -2.4)]


def bust():
    """A plain neck that goes on up behind the jaw, and shoulders."""
    return P.Polygon(*((*p, 0) for p in ((-.3, NECK[1] + .3), (-.3, -1.6), (-1.6, -2), (-1.6, -2.8), (1.6, -2.8), (1.6, -2), (.3, -1.6), (.3, NECK[1] + .3))),
                     fill_color="#c08058", fill_opacity=1, stroke_width=0)


def head(**kw):
    return P.Head(view(.6), view(0), view(1.57), body=bust(), collar=FOOT, **kw)


def body_at(h, points) -> np.ndarray:
    """Where places of the body are at this line."""
    p = np.asarray(points, float)
    return h._posed(("body", None), p, h)


@pytest.mark.parametrize("way", [Shoulders((.1, -1), 1.6, .4), Stand(NECK, FOOT, half=1).body(), Shoulders((.1, -1), 1.4, .4, .4), UnderJaw(Form((0, 0), (1, 1.3)), Shoulders((0, -1), 1.6, .4), NECK, FOOT, .3, (0, -1.26))])
def test_a_way_of_bending_knows_its_slopes(way) -> None:
    p = np.random.default_rng(1).uniform((-1.4, -2), (1.4, .4), (80, 2))
    for k in (0, 1):
        d = np.eye(2)[k] * 1e-6
        assert np.allclose(way.slopes(p)[:, k], (way.weights(p + d) - way.weights(p - d)) / 2e-6, atol=1e-5)


@pytest.mark.parametrize("says", [{"nod": .3}, {"nod": -.3}, {"turn": 1.5, "nod": .3}, {"turn": -1.5, "nod": -.25}, {"tilt": .3, "turn": .5}])
def test_a_neck_stays_as_long_and_as_thick_as_it_is_drawn(says) -> None:
    h = head(follows=0).set(**says)
    q = body_at(h, ROWS).reshape(4, 2, 2)
    middle, thick = q.mean(1), np.linalg.norm(q[:, 1] - q[:, 0], axis=1)
    assert np.linalg.norm(np.diff(middle, axis=0), axis=1).sum() == pytest.approx(.45, rel=.06)
    assert np.allclose(thick, .6, rtol=.08)
    assert np.allclose(body_at(h, [FOOT, *SHOULDERS]), [FOOT, *SHOULDERS], atol=1e-6)  # what it stands on stays


def test_the_head_goes_round_the_necks_foot_and_is_never_lifted_off() -> None:
    for turn in (0.0, .6, 1.5):
        h = head(follows=0)
        for nod in (-.3, .3):
            h.set(turn=turn, nod=nod)
            x, y = body_at(h, [NECK])[0]
            assert math.hypot(x - FOOT[0], y - FOOT[1]) == pytest.approx(.5, abs=1e-6)
            assert abs(x) == pytest.approx(.5 * math.sin(.5 * .3 * math.sin(turn)), abs=1e-6)  # from the front it nods only; from the side back and forth
    stiff = head(bends=0, follows=0).set(turn=1.5, nod=.3)
    assert np.allclose(body_at(stiff, [NECK]), [NECK], atol=1e-9)


def test_the_shoulders_follow_a_large_turn_and_a_small_one_hardly() -> None:
    wide = lambda h: float(np.ptp(body_at(h, SHOULDERS)[:, 0]))  # noqa: E731
    h = head()
    seen = [wide(h.set(turn=t)) for t in (0, .35, 1.57)]
    assert seen[0] == pytest.approx(3.2) and seen[1] > 3.19 and seen[2] == pytest.approx(3.2 * math.cos(.3 * math.pi / 2), rel=.01)
    chest = (0, -2.4)
    assert body_at(h, [chest])[0, 0] > .1 and body_at(h.set(turn=-1.57), [chest])[0, 0] < -.1  # to the side it looks to
    assert wide(head(follows=0).set(turn=1.57)) == pytest.approx(3.2) and wide(head(follows=.6).set(turn=1.57)) < seen[2]
    # So does what is drawn in one with a head.
    one = P.Face(P.VGroup(bust(), skull()), round=((0, 0), 2, 2.6), view=0, neck=NECK, collar=FOOT, eyes={"left": ((.36, .12), (.36, .3)), "right": ((-.36, .12), (.36, .3))},
                 brows={"left": [(.62, .4), (.5, .5), (.36, .5), (.24, .46), (.16, .4)], "right": [(-.62, .4), (-.5, .5), (-.36, .5), (-.24, .46), (-.16, .4)]}, mouth=[(-.2, -.45), (0, -.48), (.2, -.45)])
    drawn = one._skin[0][0]
    before = np.ptp(drawn.get_all_points()[:, 0])
    far = one._goes_to()[0][1]
    one.set(turn=far)
    assert np.ptp(drawn.get_all_points()[:, 0]) == pytest.approx(before * math.cos(ALONG * math.pi / 2 * math.sin(far) ** 2), rel=.01) and far > .4


def test_one_neck_is_under_every_view(pld_ir, tmp_path) -> None:  # noqa: F811
    h = head()
    bodies = [v._under[0] for v in h.views]
    assert len(bodies) == 5
    for says in ({"turn": .3}, {"turn": 1.2, "nod": .2, "tilt": .1}, {"turn": -1.4}):
        h.set(**says)
        seen = [b.get_all_points()[:, :2] for b in bodies]
        assert all(np.allclose(p, seen[0], atol=1e-6) for p in seen)
    g = h.copy()
    g.set(turn=0, nod=.3)
    assert np.allclose(bodies[0].get_all_points()[:, :2], seen[0]) and not np.allclose(g.views[0]._under[0].get_all_points()[:, :2], seen[0], atol=.01)
    s = P.Scene(fps=FPS)
    s.add(h)
    s.play(Act(h, {.3: {"turn": 1.5, "nod": .2}, .8: {"turn": -.6}}))
    whole = keys(s, tmp_path, pld_ir)
    for k in range(0, len(whole), 5):  # the shoulders come late, and a frame alone has them where the film does
        assert keys(s, tmp_path, pld_ir, "--frames", f"{k}:{k + 1}", at=Fraction(k, FPS))[0] == whole[k], k


def mop(**kw):
    """Hair round a skull, open below."""
    a = np.linspace(-.25 * math.pi, 1.25 * math.pi, 40)
    ring = [*np.c_[1.35 * np.cos(a), 1.7 * np.sin(a)], *np.c_[.85 * np.cos(a), 1.1 * np.sin(a)][::-1]]
    return P.Polygon(*((x, y, 0) for x, y in ring), fill_color="#905030", fill_opacity=1, stroke_width=0, **kw)


def test_behind_a_head_one_sees_the_inside_of_its_hair() -> None:
    sway = P.Spring(2.4, .3)
    f = view(0).add(mop(), over=1.3, loose=sway)
    inside, = f._behind
    assert np.allclose(now(inside.node.base("fill_color")[:3], "it"), np.array([0x90, 0x50, 0x30]) / 255 * DARK, atol=.01)
    assert inside.width < 1.05 * f._front[0].width and inside.get_bottom()[1] > -1.3  # under it, and none hangs out where there is no hair
    x = lambda m: m.get_all_points()[:, 0].min()  # noqa: E731
    was = x(inside)
    f.set(turn=.4)
    assert x(inside) != pytest.approx(was, abs=.01)
    tuft = P.Triangle(fill_color=P.RED, fill_opacity=1, stroke_width=0).scale(.4).move_to((0, 1.5, 0))
    for bare in (view(0).add(tuft, over=1.3, loose=sway), view(0).add(mop(), over=1.3, loose=sway, lined=False), view(0).add(mop(), over=1.05)):
        assert len(bare._behind) == 0  # no hair, as it is said, and a band that lies close
    assert len(view(0).add(mop(), over=1.05, lined=True)._behind) == 1


def test_painted_hair_has_an_inside_of_its_own_colours() -> None:
    y, x = np.mgrid[-2:2:200j, -2:2:200j]
    r = np.hypot(x / 1.3, y / 1.65)
    pixels = np.zeros((200, 200, 4), np.uint8)
    pixels[(r < 1) & (r > .65)] = (120, 70, 40, 255)
    pixels[(r < 1) & (r > .65) & (x > 0)] = (200, 160, 90, 255)
    f = view(0).add(P.ImageMobject(pixels, height=4), over=1.3, loose=P.Spring(2.4, .3))
    own = f._behind[0].get_pixel_array()
    left, right = own[:, :own.shape[1] // 2 - 3], own[:, own.shape[1] // 2 + 3:]
    assert np.allclose(left[..., :3].mean((0, 1)), np.array([120, 70, 40]) * DARK, atol=3) and np.allclose(right[..., :3].mean((0, 1)), np.array([200, 160, 90]) * DARK, atol=3)
    assert own.size < 1e4 and len(f._behind[0].points) > 100  # its colours are few, and its edge is an outline


def test_the_hair_of_two_views_is_as_wide_where_they_change() -> None:
    def far(scale: float) -> tuple[list, list]:
        hair = lambda k: mop().stretch(k, 0)  # noqa: E731
        views = [view(a).add(hair(k), over=1.3, loose=P.Spring(2.4, .3)) for a, k in ((0, 1.0), (.8, scale))]
        width = lambda: [np.ptp(v._front[0].get_all_points()[:, 0]) for v in views]  # noqa: E731
        alone = width()
        P.Head(*views, mirrored=False).set(turn=.4)
        return alone, width()

    alone, met = far(1.25)
    assert alone[1] - alone[0] > .5 and abs(met[1] - met[0]) < .25 * (alone[1] - alone[0])


def test_it_says_what_cannot_be() -> None:
    with pytest.raises(ValueError, match="follows: a share, 0 to 1"):
        head(follows=2)
    with pytest.raises(ValueError, match="the neck's foot, below"):
        view(0, collar=NECK)
    with pytest.raises(ValueError, match="the body is the head's"):
        P.Head(view(0, body=bust(), collar=FOOT), view(.6))
    with pytest.raises(ValueError, match="draw the views without one"):
        P.Head(view(0, collar=FOOT), view(.6), body=bust())
    g = girl()
    with pytest.raises(ValueError, match="has a body of its own"):
        g.add(view(0, size=.5, body=bust(), collar=(0, -.62)).shift((0, 3.9, 0)), on="head")
