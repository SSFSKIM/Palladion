"""How a drawn figure's walk begins, ends and goes with others: over as both feet stand, backward, to the side, along another's walk, and where its place goes by a value."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)

from .test_figure import girl, place, values, watched

FPS = 24
D = P.DEGREES


def one(**kw):
    """A figure that is drawn from its side."""
    return P.Rig(joints={"hips": (0, 1.9), "chest": (.03, 2.8), "neck": (0, 3.25), "head": (0, 3.8), "shoulder": (0, 3.0), "elbow": (-.05, 2.4), "hand": (.05, 1.75), "hip": (0, 1.85), "knee": (.05, 1.0), "foot": (0, .12)},
                 chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"), profile="right", **kw)


def ways(s, tmp, pld_ir, *things, of="") -> list[np.ndarray]:  # noqa: F811
    """Where things of figures are on each frame."""
    keys = watched(s, *things, of=of)
    film = values(s, tmp, pld_ir)
    return [np.array([place(f, k) for f in film]) for k in keys]


def slides(at: np.ndarray) -> float:
    """How far a foot goes along the ground in a frame at the most, while it is down."""
    down = at[:, 1] < at[:, 1].min() + 2e-3
    return float(np.abs(np.diff(at[:, 0]))[down[1:] & down[:-1]].max())


@pytest.mark.parametrize("then", ["a walk", "an act"])
def test_a_walk_is_over_as_both_feet_stand_and_the_arms_come_to_rest_under_what_comes_next(then, pld_ir, tmp_path):  # noqa: F811
    s, g = P.Scene(fps=FPS), one()
    s.add(g)
    w = P.Walk(g, by=4, mood="happy")
    assert w._walk.seconds() - w.run_time > .5
    s.play(w)
    assert g["hips"].get_center()[0] == pytest.approx(4, abs=1e-6)
    s.play(P.Walk(g, by=3) if then == "a walk" else P.Act(g, {1.0: {"chest": .2}}))
    s.wait(.5)
    hand, foot = ways(s, tmp_path, pld_ir, g["left hand"], g["left foot"])
    end = round(w.run_time * FPS)
    turns = np.linalg.norm(np.diff(hand, n=2, axis=0), axis=1)
    assert turns[end - 3:end + 4].max() < 1.3 * turns[:end - 4].max()  # it goes on as it went
    assert np.linalg.norm(hand[end + 4] - hand[end]) > .02
    assert slides(foot) < .03


def test_away_from_where_it_looks_a_figure_walks_backward(pld_ir, tmp_path):  # noqa: F811
    s, g = P.Scene(fps=FPS), one()
    s.add(g)
    there, back = P.Walk(g, by=3), P.Walk(g, by=-3)
    assert back.steps > there.steps and back._walk.parts[-1].gaits[0].toes_up < 0 < there._walk.parts[-1].gaits[0].toes_up
    assert P.Walk(g, by=-3, toes_up=.1)._walk.parts[-1].gaits[0].toes_up == .1  # what the author says stays
    assert P.Walk(g, by=-3, facing="left").steps == there.steps
    s.play(back)
    s.wait(.5)
    foot, = ways(s, tmp_path, pld_ir, g["left foot"])
    assert foot[-1, 0] == pytest.approx(-3, abs=1e-3) and slides(foot) < .03


def test_one_who_faces_us_goes_a_short_way_with_side_steps(pld_ir, tmp_path):  # noqa: F811
    s, g = P.Scene(fps=FPS), girl()
    s.add(g)
    w = P.Walk(g, by=1.6)
    assert w._aside and not P.Walk(g, by=1.6, facing="right")._aside and not P.Walk(g, by=6)._aside and P.Walk(g, by=6, facing="us")._aside
    with pytest.raises(ValueError, match="from the side"):
        P.Walk(one(), by=1, facing="us")
    s.play(w)
    s.wait(.5)
    left, right, hand, hips = ways(s, tmp_path, pld_ir, g["left foot"], g["right foot"], g["left hand"], g["hips"])
    assert (left - right)[:, 0].min() > .4  # they never cross
    assert slides(left) < .01 and slides(right) < .01 and hips[-1, 0] == pytest.approx(1.6, abs=1e-4)
    assert np.ptp((hand - hips)[:, 0]) < .5 and (hand - hips)[:, 0].min() > .7  # and no hand comes before the body


def test_two_go_together(pld_ir, tmp_path):  # noqa: F811
    s, a, b = P.Scene(fps=FPS), one(), one().scale(.6, about_point=(0, 0, 0)).shift((2, 0, 0))
    s.add(a, b)
    go = P.Walk(a, by=6)
    with_ = P.Walk(b, along=go)
    assert with_.steps > go.steps
    s.play(with_, go)  # whichever is said first
    assert b["hips"].get_center()[0] == pytest.approx(8, abs=1e-3)
    s.play(back := P.Walk(a, by=-2), P.Walk(b, along=back, late=0))
    s.wait(.8)
    keys = [*watched(s, a["hips"], a["left foot"], of="a"), *watched(s, b["hips"], b["left foot"], of="b")]
    film = values(s, tmp_path, pld_ir)
    x, fa, y, fb = (np.array([place(f, k) for f in film]) for k in keys)
    late, n = round(.25 * FPS), round(go.run_time * FPS)
    assert np.abs((y[late:n, 0] - 2) - x[:n - late, 0]).max() < .35 and slides(fa) < .04 and slides(fb) < .04
    assert y[-1, 0] == pytest.approx(6, abs=1e-3)
    with pytest.raises(ValueError, match="where that one does"):
        P.Walk(b, along=go, by=2)
    with pytest.raises(TypeError, match="another drawn figure"):
        P.Walk(a, along=go)


@pytest.mark.parametrize("long", [None, 3.0])
def test_two_who_set_out_together_do_not_keep_step(long):
    s, a, b, c = P.Scene(fps=FPS), one(), one().shift((2, 0, 0)), one().shift((4, 0, 0))
    s.add(a, b, c)
    walks = [P.Walk(g, by=5, run_time=long) for g in (a, b, c)]
    s.play(*walks)
    at = [np.interp(np.linspace(0, 1, 200), np.linspace(0, 1, len(w._rows["left foot y"])), w._rows["left foot y"]) for w in walks]
    waits = [w._apart_by[0] for w in walks]
    assert waits[0] == 0 and len({round(v, 2) for v in waits}) == 3 and max(waits) < .6
    assert np.abs(at[0] - at[1]).max() > .1
    if long is not None:
        assert {w.run_time for w in walks} == {long}
        s.play(*(told := [P.Walk(g, by=5, late=0) for g in (a, b)]))
        assert [w._apart_by for w in told] == [(0, 0)] * 2


def test_a_figure_walks_on_what_goes_by_a_value(pld_ir, tmp_path):  # noqa: F811
    """On a cart from the beginning, and from a line after a walk on."""
    s, g, cart, boat = P.Scene(fps=FPS), one(), P.ValueTracker(0.0), P.ValueTracker(0.0)
    g.shift((cart.value, 0, 0))
    s.add(g)
    s.play(P.Walk(g, by=2), cart.animate.set_value(1.0))
    assert g["hips"].get_center()[0] == pytest.approx(3)
    g.shift((boat.value, 0, 0))
    s.play(P.Walk(g, to=(0, 0, 0)), boat.animate.set_value(5.0))
    assert g["hips"].get_center()[0] == pytest.approx(5) and g["left hand"].get_center()[0] == pytest.approx(5.05)
    s.play(P.Act(g, {.5: {"chest": .2}}))
    s.wait(.5)
    hips, = ways(s, tmp_path, pld_ir, g["hips"])
    assert hips[-1, 0] == pytest.approx(5, abs=1e-6)
