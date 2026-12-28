"""Hands on hands: two drawn figures that are joined, and a hand that has hold of somebody's wrist."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import film, pld_ir  # noqa: F401  (fixtures)

from .test_figure import values
from .test_holding import FPS, STANDS, L, R, painted, with_thumbs


def watch(s, **on) -> None:
    """Dots of the scene at places of the figures in it, at every moment."""
    s.add(*(P.Dot(key=k).move_to(p.live) for k, p in on.items()))


def seen(s, tmp, pld_ir, *keys) -> np.ndarray:  # noqa: F811
    """Where the film has nodes, and which way they are turned, frame by frame."""
    w = np.array([[[float.fromhex(v) for v in r[k]["world"]] for k in keys] for r in values(s, tmp, pld_ir)])
    return np.concatenate([w[..., 12:14], np.unwrap(np.arctan2(w[..., 1], w[..., 0]), axis=0)[..., None]], -1)


def where(point) -> np.ndarray:
    return np.array(point.get_center()[:2])


def two(how="as drawn", far=1.9, **hands):
    s, a, b = P.Scene(fps=FPS), with_thumbs("a", **hands), with_thumbs("b", **hands)
    STANDS[how](b).scale(.75, about_point=(0, 0, 0)).shift((far, 0, 0))
    s.add(a, b)
    return s, a, b


def join(s, a, b, one=L, other=R) -> None:
    s.play(P.Act(a, {.8: {one: {"joins": b[other]}}}), P.Act(b, {.8: {other: {"joins": a[one]}}}))


@pytest.mark.parametrize("how", ("as drawn", "mirrored", "turned"))
def test_two_who_are_joined_meet_and_go_on_together(how, pld_ir, tmp_path) -> None:  # noqa: F811
    """Neither goes to where the other's hand is: both to one place, and so while both of them move, each its own way."""
    s, a, b = two(how)
    other = L if how == "mirrored" else R  # whose hand is beside the other one
    palms = a["left palm"], b[f"{other.split()[0]} palm"]
    watch(s, pa=palms[0], pb=palms[1])
    join(s, a, b, L, other)
    assert np.allclose(*map(where, palms), atol=.005)
    s.play(a.animate.shift((.5, 0, 0)), b.animate.shift((.3, .1, 0)))
    script = where(palms[0])
    assert np.allclose(script, where(palms[1]), atol=.005)
    s.play(P.Act(a, {.8: {L: {"at": None}}}), P.Act(b, {.8: {other: {"at": None}}}))
    s.wait(.3)
    x = seen(s, tmp_path, pld_ir, "pa", "pb", "a l thumb", f"b {other[0]} thumb")
    k, n = round(.8 * FPS), round(1.8 * FPS)
    assert np.linalg.norm(x[k:n, 0, :2] - x[k:n, 1, :2], axis=1).max() < .005
    assert np.allclose(x[n - 1, 0, :2], script, atol=.005)
    assert np.linalg.norm(x[-1, 0, :2] - x[-1, 1, :2]) > .3  # and they have let go
    assert np.degrees(np.abs(np.diff(x[:, 2:, 2], axis=0)).max()) < 15  # a hand turns by degrees and never round


def test_joined_hands_lie_across_each_other_and_the_later_one_over_it(film) -> None:  # noqa: F811
    of = "a l palm", "a l thumb", "b r palm", "b r thumb"
    s, a, b = two()
    join(s, a, b)
    s.wait(.3)
    assert painted(film(s), 24, *of) == "a l palm b r palm a l thumb b r thumb"
    for mine, its in (({"lies": "behind"}, {}), ({}, {"lies": "before"})):  # the other's hand behind this one's, or this one's before the other's: the same
        s, a, b = two()
        s.play(P.Act(a, {.8: {L: {"joins": b[R], **mine}}}), P.Act(b, {.8: {R: {"joins": a[L], **its}}}))
        s.wait(.3)
        assert painted(film(s), 24, *of) == "b r palm a l palm b r thumb a l thumb"


def test_a_hand_that_lets_go_of_the_other_opens(film) -> None:  # noqa: F811
    s, a, b = two(drawings=True)
    join(s, a, b)
    s.wait(.2)
    s.play(P.Act(a, {.8: {L: {"at": None}}}), P.Act(b, {.8: {R: {"at": None}}}))
    s.wait(.3)
    draws, of = film(s), ("a l flat", "a l palm", "a l thumb", "b r flat", "b r palm", "b r thumb")
    assert painted(draws, 1, *of) == painted(draws, 46, *of) == "a l flat b r flat"
    assert painted(draws, 22, *of) == "a l palm b r palm a l thumb b r thumb"


def test_a_hand_round_a_wrist_goes_and_turns_with_it(pld_ir, tmp_path) -> None:  # noqa: F811
    s, a, b = two(far=1.6)
    watch(s, palm=a["left palm"], wrist=b["right wrist"])
    s.play(P.Act(b, {.6: {R: {"at": (.9, 2.2)}}}))
    s.play(P.Act(a, {.8: {L: {"at": b["right wrist"], "hold": 1}}}))
    assert np.allclose(where(a["left palm"]), where(b["right wrist"]), atol=.005)
    s.play(P.Act(b, {.8: {R: {"at": (1.3, 2.5)}}}))
    script = where(a["left palm"])
    assert np.allclose(script, where(b[R]), atol=.005)
    s.wait(.8)
    x = seen(s, tmp_path, pld_ir, "palm", "wrist", "a l palm", "left sleeve")
    k = round(1.4 * FPS)
    assert np.linalg.norm(x[k:, 0, :2] - x[k:, 1, :2], axis=1).max() < .005 and np.allclose(x[-1, 0, :2], script, atol=.005)
    assert np.degrees(np.abs(np.diff(x[:, 2, 2])).max()) < 18  # while its own forearm swings by as much


def test_the_palm_lies_behind_a_wrist_and_the_thumb_over_it(film) -> None:  # noqa: F811
    of = "a l flat", "a l palm", "a l thumb", "held sleeve"
    for says, held in (({}, "a l palm held sleeve a l thumb"), ({"lies": "behind"}, "held sleeve a l palm a l thumb")):
        s, a, b = P.Scene(fps=FPS), with_thumbs("a", drawings=True), with_thumbs("b").shift((1.6, 0, 0))
        next(h for h in b.get_family() if h.node is not None and h.node.key == "right sleeve").node.key = "held sleeve"
        s.add(a, b)
        s.play(P.Act(b, {.6: {R: {"at": (.9, 2.2)}}}))
        s.play(P.Act(a, {.8: {L: {"at": b["right wrist"], "hold": 1, **says}}}))
        s.wait(.2)
        s.play(P.Act(a, {.8: {L: {"at": None}}}))
        s.wait(.3)
        draws = film(s)
        assert painted(draws, 36, *of) == held
        assert painted(draws, 1, *of) == painted(draws, 60, *of) == "a l flat held sleeve"  # and it opens as it leaves


def test_a_hand_comes_to_a_wrist_across_it_and_closes_when_it_is_there(film, pld_ir, tmp_path) -> None:  # noqa: F811
    """From beside it, on the side of its own shoulder, and how the two lie on each other is settled before they meet, whoever is painted first."""
    for first in (True, False):
        s, a, b = P.Scene(fps=FPS), with_thumbs("a"), with_thumbs("b").shift((1.6, 0, 0))
        next(h for h in b.get_family() if h.node is not None and h.node.key == "right sleeve").node.key = "held sleeve"
        s.add(*((a, b) if first else (b, a)))
        s.play(P.Act(b, {.6: {R: {"at": (.9, 2.6)}}}))
        watch(s, palm=a["left palm"], wrist=b["right wrist"], elbow=b["right elbow"])
        s.play(act := P.Act(a, {1.0: {L: {"at": b["right wrist"], "hold": 1}}}))
        s.wait(.3)
        x, draws = seen(s, tmp_path, pld_ir, "palm", "wrist", "elbow")[..., :2], film(s)
        way = (x[:, 1] - x[:, 2]) / np.linalg.norm(x[:, 1] - x[:, 2], axis=1)[:, None]
        off = x[:, 0] - x[:, 1]
        across = off[:, 0] * way[:, 1] - off[:, 1] * way[:, 0]
        k = round(1.6 * FPS)
        near = [i for i in range(k - 12, k + 6) if np.linalg.norm(off[i]) < .3]
        assert len(near) > 5 and {painted(draws, i, "a l palm", "a l thumb", "held sleeve") for i in near} == {"a l palm held sleeve a l thumb"}
        along = abs((off * way).sum(1))
        assert abs(across[k - 5]) > 2 * along[k - 5] and all(across[i] * across[k - 5] > 0 for i in near if i < k - 1)
        assert np.abs(across[k:]).max() < .005


def test_one_that_has_hold_of_a_rail_opens_as_it_leaves(film) -> None:  # noqa: F811
    s, g = P.Scene(fps=FPS), with_thumbs("g", drawings=True)
    rail = P.Rectangle(width=.1, height=1.2, key="rail", fill_opacity=1).move_to((-1.3, 2.6, 0))
    s.add(rail, g)
    s.play(P.Act(g, {.8: {R: {"at": (-1.3, 2.6), "round": rail}}}))
    s.play(P.Act(g, {.5: {R: {"round": None}}}))
    s.play(P.Act(g, {.8: {R: {"at": rail, "hold": 1}}}))
    s.play(P.Act(g, {.8: {R: {"at": (-1.2, 3.2)}}}))
    s.wait(.3)
    draws, of = film(s), ("rail", "g r flat", "g r palm", "g r thumb")
    assert painted(draws, 53, *of) == "g r palm rail g r thumb"
    assert painted(draws, 74, *of) == "rail g r flat"


def test_a_hand_has_hold_of_its_own_other_wrist(pld_ir, tmp_path) -> None:  # noqa: F811
    s, a = P.Scene(fps=FPS), with_thumbs("a")
    s.add(a)
    watch(s, palm=a["right palm"], wrist=a["left wrist"])
    s.play(P.Act(a, {.6: {L: {"at": (.3, 2.2)}}, 1.2: {R: {"at": a["left wrist"], "hold": 1}}}))
    s.play(P.Act(a, {.8: {L: {"at": (.2, 2.6)}}}))
    s.wait(.2)
    x = seen(s, tmp_path, pld_ir, "palm", "wrist", "a r palm")
    k = round(1.2 * FPS)
    assert np.linalg.norm(x[k:, 0, :2] - x[k:, 1, :2], axis=1).max() < .005
    assert np.degrees(np.abs(np.diff(x[:, 2, 2])).max()) < 15


def test_what_cannot_be_joined_says_why() -> None:
    _, a, b = two()
    for says, why in (({"joins": P.Dot()}, "hand of another drawn figure"), ({"joins": a[L]}, "not itself"), ({"joins": b[R], "at": (0, 0)}, "say `at` alone"),
                      ({"joins": b["right elbow"]}, "what it joins is a hand"), ({"at": a["left wrist"], "hold": 1}, "not its own")):
        with pytest.raises(ValueError, match=why):
            a.pose({L: says})


def test_the_place_between_two_is_as_low_as_both_reach() -> None:
    tall, small = (0.0, 0.0, 1.4), (.5, 0.0, .8)
    (x, y, z), flat = P.rig.clasp.meeting(tall, small, .7, .4, math.sqrt)
    assert (x, y, flat) == pytest.approx((.25, 0, .5), abs=1e-6)
    assert all(math.dist((x, y, z), p) < long for p, long in ((tall, .7), (small, .4))) and z < .8


def test_whose_chain_is_of_no_side_has_no_hand_to_join() -> None:
    _, a, _ = two()
    one = P.Rig(joints={"shoulder": (0, 2), "elbow": (.4, 1.5), "hand": (.8, 1.2)}, chains={"arm": "shoulder elbow hand"})
    with pytest.raises(ValueError, match="call the chain of its arm"):
        a.pose({L: {"joins": one["hand"]}})


@pytest.mark.parametrize("how", ("joins", "hold"))
def test_two_know_what_a_play_said_of_the_other_for_the_first_time(how, pld_ir, tmp_path) -> None:  # noqa: F811
    """Neither figure is read in between: where a hand goes, and where the script says that it is, go by the other as the last play left that one."""
    from .test_told_places import porter  # which has this file's helpers

    s, a, b = P.Scene(fps=FPS), porter(), porter()
    b.shift((1.4, 0, 0))
    s.add(a, b)
    s.play(P.Walk(a, to=(3, 0)) if how == "joins" else P.Act(b, {.5: {R: {"at": (.9, 1.7)}}}))
    if how == "joins":
        join(s, a, b)
    else:
        s.play(P.Act(a, {.8: {L: {"at": b["right wrist"], "hold": 1}}}))
    one, other = a["left palm"], b["right palm" if how == "joins" else "right wrist"]
    met = where(one), where(other)
    near = .005 if how == "joins" else .05  # an arm that is nearly straight stops a little short
    assert np.allclose(*met, atol=near)
    s.play(P.Act(b, {.5: {"body": .3}}))
    says = where(one)
    watch(s, one=one, other=other)
    s.wait(.3)
    x = seen(s, tmp_path, pld_ir, "one", "other")
    assert np.allclose(x[-1, 0, :2], says, atol=.002) and np.allclose(x[-1, 1, :2], says, atol=near) and np.linalg.norm(says - met[0]) > .002
