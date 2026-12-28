"""Hands at places, as poses say it."""

from __future__ import annotations

from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.places import through
from palladion.rig.pose import act

from .test_figure import girl, keys, place, values, watched


def test_a_hand_is_at_its_places_on_their_moments(pld_ir, tmp_path) -> None:  # noqa: F811
    g = girl()
    s = P.Scene(fps=20)
    cup = P.Dot((1.4, 2.6, 0), key="cup")
    s.add(g.shift((.3, .2, 0)), cup)
    hand, = watched(s, g["left hand"])
    a, b = (1.7, 3.1), (.4, 3.4)
    s.play(P.Act(g, {.5: {"left hand": {"at": a}}, 1.0: {"left hand": {"at": b, "turn": .3}}, 1.5: {"left hand": {"at": "right hip", "by": (.1, .1)}}, 2.0: {"left hand": {"at": None}}}))
    assert np.allclose(g.get_pose()["left hand", "reach"], 0)
    s.play(g.animate.set_pose({"left hand": {"at": cup.live.get_center()}}), run_time=.5)
    s.play(cup.animate.shift((.2, .3, 0)), run_time=.5)
    s.wait(.1)
    assert np.allclose(g["left hand"].get_center()[:2], (1.6, 2.9), atol=.02)
    rows = values(s, tmp_path, pld_ir)
    palm = [place(r, hand) for r in rows]
    assert np.allclose(palm[10], a, atol=.01) and np.allclose(palm[20], b, atol=.01)
    hip = np.array(girl()["right hip"].get_center()[:2]) + (.3, .2)
    assert np.allclose(palm[30], hip + (.1, .1), atol=.02)
    assert np.allclose(palm[-1], (1.6, 2.9), atol=.02)
    assert (np.linalg.norm(np.diff(palm, axis=0), axis=1) < .45).all()  # it jumps nowhere
    (x, y), d = np.array(palm[10:21]).T[:2] - np.array(a)[:, None], np.subtract(b, a)
    assert np.abs((d[0] * y - d[1] * x) / np.hypot(*d)).max() > .1 and max(y for _, y in palm[10:21]) < 3.7  # it goes in an arc, and not over the head


def test_a_hand_is_at_the_one_place_of_an_act_from_its_start(pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=20), girl()
    s.add(g)
    hand, = watched(s, g["left hand"])
    s.play(P.Act(g, {0: {"left hand": {"at": (1.4, 2.6)}}, .5: {"left shoulder": .3}}))
    s.wait(.5)
    assert np.allclose([place(r, hand) for r in values(s, tmp_path, pld_ir)], (1.4, 2.6), atol=.02)


def test_one_frame_of_it_is_the_films() -> None:
    g = girl()
    s = P.Scene(fps=10)
    s.add(g)
    s.play(P.Act(g, {.4: {"right hand": {"at": (-1.2, 3)}}, .9: {"right hand": {"at": "chest"}}}))
    assert s.to_wire(at=Fraction(5, 10))


def test_what_shows_nothing_is_where_it_is_needed_next() -> None:
    h = "hand"
    keys, start, jumps = through({1: {(h, "reach"): 1, (h, "at x"): 5, (h, "at y"): 6}, 2: {(h, "reach"): 0}, 3: {(h, "reach"): 1, (h, ("on", "hip")): 1, (h, ("by x", "hip")): .5},
                                  4: {(h, "reach"): 1, (h, "at x"): 7, (h, "at y"): 6}}, {})
    assert start[h, "at x"] == 5 and start[h, "reach"] == 0
    assert keys[2][h, "at x"] == 5 and jumps[h, "at x"] == {3: 7} and jumps[h, ("on", "hip")] == {2: 1}
    assert keys[4][h, ("on", "hip")] == 0 and keys[3][h, ("on", "hip")] == 1


def test_poses_with_places_join_and_mix() -> None:
    g = girl()
    on, cup = g.pose({"left hand": {"at": "right hip"}}), g.pose({"left hand": {"at": (2, 1)}, "left elbow": .2})
    assert (on | cup)["left hand", "at x"] == 2 and ("left hand", ("on", "right hip")) not in on | cup
    half = P.mix(g.rest, cup, .5)
    assert half["left hand", "reach"] == .5 and half["left hand", "at x"] == 2
    assert on.mirrored()["right hand", ("on", "left hip")] == 1


def test_what_can_be_at_no_place_is_said() -> None:
    g = girl()
    with pytest.raises(ValueError, match="goes where it goes"):
        g.set_pose({"left hand": {"at": "left elbow"}})
    with pytest.raises(ValueError, match="takes two bones"):
        g.set_pose({"chest": {"at": (0, 0)}})
    with pytest.raises(ValueError, match="`at` is where a hand"):
        g.pose({"left arm": {"at": (0, 0)}})
    with pytest.raises(KeyError):
        g.set_pose({"left hand": {"at": "nose"}})


def test_a_saved_pose_says_where_the_hands_are() -> None:
    """At a place, on a point of hers or on what moves; above the scene's middle too, where a number of the place is 0."""
    cup, s, made = P.Dot((1.3, 2.4, 0)), P.Scene(fps=10), []
    for at in 2 * ({"at": (1.4, 2.6)}, {"at": (0, 2.6)}, {"at": "right hip"}, {"at": "right hip", "by": (.1, .2)}, {"at": cup.live.get_center()}):
        g = girl()
        s.add(g)
        g.set_pose({"left hand": at})
        made.append((g, g.get_pose(), g["left hand"].get_center(), at))
        for elsewhere in ({"at": (.4, 3.4)}, {"at": "right hip", "by": (0, .4)}):
            g.set_pose({"left hand": elsewhere})
        assert np.linalg.norm(g["left hand"].get_center() - made[-1][2]) > .1
    for g, here, *_ in made[:5]:
        g.set_pose(here)
    s.play(*(P.Act(g, {.5: here}) for g, here, *_ in made[5:]))
    for g, _, there, at in made:
        assert np.allclose(g["left hand"].get_center(), there, atol=1e-6), at
    g = girl().set_pose({"left hand": {"at": (1.4, 2.6)}})
    g.set_pose(g.rest)
    assert dict(g.get_pose()) == dict(g.rest)  # a hand at no place says none


def test_a_hand_on_another_figures_point_stays_on_it(pld_ir, tmp_path) -> None:  # noqa: F811
    """And one on a point of her own is on that by its name, in a copy's pose on the copy's."""
    def two(of):
        g = girl()
        other = of(g).shift((1.6, 0, 0))
        return g, other

    for of in (lambda g: girl(), lambda g: g.copy()):
        for says in (lambda g, at: {"left hand": {"at": at}}, lambda g, at: g.rest | {"left hand": {"at": at}}):
            g, other = two(of)
            g.set_pose(says(g, other["right hand"]))
            assert np.allclose(g["left hand"].get_center(), other["right hand"].get_center(), atol=1e-6)
            other.set_pose({"right elbow": .4})
            assert np.allclose(g["left hand"].get_center(), other["right hand"].get_center(), atol=1e-6)
    g, twin = two(lambda g: g.copy())
    twin.set_pose(g.pose({"left hand": {"at": g["right hip"]}}))
    assert np.allclose(twin["left hand"].get_center(), twin["right hip"].get_center(), atol=1e-6)

    g, boy = two(lambda g: girl())
    for h in boy.get_family():
        if h.node is not None:
            h.node.key = None
    s = P.Scene(fps=10)
    s.add(g, boy)
    hand, his = watched(s, g["left hand"], boy["right hand"])
    s.play(P.Act(g, {.5: {"left hand": {"at": boy["right hand"], "by": (0, .1)}}}))
    s.play(boy.animate.set_pose({"right elbow": .4}), run_time=.5)
    s.wait(.1)
    there = g["left hand"].get_center()[:2]
    rows = values(s, tmp_path, pld_ir)
    for r in rows[-7:]:
        assert np.allclose(place(r, hand), place(r, his) + (0, .1), atol=1e-6)
    assert np.linalg.norm(place(rows[-1], his) - place(rows[5], his)) > .1
    assert np.allclose(there, place(rows[-1], hand), atol=1e-6)
    whole = keys(s, tmp_path, pld_ir)
    for f in (0, 3, 8):
        assert keys(s, tmp_path, pld_ir, "--frames", f"{f}:{f + 1}", at=Fraction(f, 10)) == [whole[f]]


def test_two_hands_each_put_on_the_other_are_refused_in_words() -> None:
    g, boy = girl(), girl()
    P.Scene().add(g, boy.shift((3, 0, 0)))
    g.set_pose({"left hand": {"at": boy["right hand"]}})
    boy.set_pose({"right hand": {"at": g["left hand"]}})
    with pytest.raises(ValueError, match="depends on itself: what it follows follows it"):
        g["left hand"].get_center()


def test_between_two_places_that_move_a_hand_is_between_them(pld_ir, tmp_path) -> None:  # noqa: F811
    """Told the same twice it stands still, and nothing draws it to the plain place that no pose has said, the scene's middle."""
    s, slow = P.Scene(fps=10), P.ValueTracker(0)
    g = girl()
    a, b = P.VectorizedPoint((1.5, 2.8, 0)).shift((slow.value, 0, 0)), P.VectorizedPoint((1.1, 3.4, 0)).shift((0, slow.value, 0))
    same = [{"left hand": {"at": a.live.get_center()}} for _ in range(2)]
    assert g.pose(same[0]) == g.pose(same[1])  # one point, said twice
    s.add(g, a, b, slow)
    hand, = watched(s, g["left hand"])
    s.add(P.Dot(a.live.get_center(), key="a"), P.Dot(b.live.get_center(), key="b"))
    s.play(P.Act(g, {.5: same[0], 1: same[1], 2: {"left hand": {"at": b.live.get_center()}}}, within=float("inf")), slow.animate(run_time=2).set_value(.02))
    back = {"left hand": {"at": a.live.get_center()}}
    s.play(g.animate(run_time=1, rate_func=lambda t: t * (1 + 3 * (1 - t))).set_pose(back))  # and past it
    s.play(g["left hand"].animate.reach(b.live.get_center()))
    s.play(g["left hand"].animate.reach(a.live.get_center()))
    rows = values(s, tmp_path, pld_ir)
    palm, a_, b_ = (np.array([place(r, k) for r in rows]) for k in (hand, "a", "b"))
    way = b_ - a_
    share = ((palm - a_) * way).sum(1) / (way * way).sum(1)  # how far from the one to the other
    aside = np.linalg.norm(palm - a_ - share[:, None] * way, axis=1)
    assert np.allclose(palm[5:11], a_[5:11], atol=1e-6)
    assert np.allclose(share[[15, 20, 30, 40]], (.5, 1, 0, 1), atol=1e-6) and share[21:30].min() < -.05 and .3 < share[35] < .7
    assert aside[5:31].max() < 1e-6 and aside[31:].max() < .05  # straight, and by the angles of the arm while it reaches
    whole = keys(s, tmp_path, pld_ir)
    for f in (7, 15, 24, 38):
        assert keys(s, tmp_path, pld_ir, "--frames", f"{f}:{f + 1}", at=Fraction(f, 10)) == [whole[f]]


def test_what_a_hand_has_of_several_points_comes_to_one() -> None:
    """In an act that passes a pose between two on its way to a third, each share goes its own way."""
    g = girl()
    a, b, c = ({"left hand": {"at": on}} for on in ("right hip", "head", "right shoulder"))
    ways = act({1: g.pose(a), 2: P.mix(g.pose(a), g.pose(b), .5), 3: g.pose(c)}, g.rest)
    on = [w for (_, what), w in ways.items() if what[0] == "on"]
    t = np.linspace(1, 3, 101)
    assert len(on) == 3 and np.allclose(sum(w(t) for w in on), 1, atol=1e-12)
    assert np.allclose([w(2) for w in on], (.5, .5, 0)) and all((w(t) >= 0).all() for w in on)


def test_acts_made_before_the_first_is_played_go_on_from_one_another() -> None:
    hip, other = {"left hand": {"at": "left hip"}}, {"left hand": {"at": "right hip"}}
    for first, then in ((hip, other), (other, hip), (hip, {"left hand": {"at": (1.1, 2.2)}}), ({"left hand": {"at": (1.1, 2.2)}}, other)):
        ends = []
        for how in ("made as played", "made before", "a succession"):
            g = girl()
            s = P.Scene(fps=10)
            s.add(g)
            if how == "a succession":
                s.play(P.Succession(P.Act(g, {.5: first}), P.Act(g, {.5: then})))
            elif how == "made before":
                a, b = P.Act(g, {.5: first}), P.Act(g, {.5: then})
                s.play(a), s.play(b)
            else:
                s.play(P.Act(g, {.5: first}))
                s.play(P.Act(g, {.5: then}))
            ends.append(g["left hand"].get_center()[:2])
            assert s.to_wire()
        assert np.allclose(ends[1], ends[0], atol=1e-3) and np.allclose(ends[2], ends[0], atol=1e-3), (first, then, ends)
        want = (1.1, 2.2) if then["left hand"]["at"] == (1.1, 2.2) else g[then["left hand"]["at"]].get_center()[:2]
        assert np.allclose(ends[0], want, atol=1e-3)
