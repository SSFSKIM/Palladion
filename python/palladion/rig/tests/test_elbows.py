"""Where elbows go while the hands go to places: evenly from the one pose to the next, and to the side that a word says."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig import elbows

from .test_clasp import seen, watch, where
from .test_holding import FPS, STANDS, L, R, with_thumbs
from .test_told_places import porter

LONG = 1.6  # both bones of an arm of hers, about


def arm(g, side="right"):
    return {"shoulder": g[f"{side} shoulder"], "elbow": g[f"{side} elbow"], "hand": g[f"{side} palm"]}


def aside(x, frame=-1) -> float:
    """How far the elbow is left of the way from the shoulder to the hand, of a film that has the three."""
    s, e, h = x[frame, :3, :2]
    way = (h - s) / np.linalg.norm(h - s)
    return float(way[0] * (e - s)[1] - way[1] * (e - s)[0])


# By her shoulder, from below it and from above to the other side of it: an elbow that is where it is by itself in each frame shoots half its arm's length within one.
NEAR = {"up beside it": ((-.75, 2.35), (-.8, 3.6)), "from under it to over it": ((-.75, 2.35), (-.2, 3.9)), "down again": ((-.7, 3.6), (-.65, 2.2))}


@pytest.mark.parametrize("how", ("as drawn", "mirrored", "smaller"))
@pytest.mark.parametrize("way", NEAR)
def test_an_elbow_never_shoots_from_one_side_to_the_other(way, how, pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=FPS), STANDS[how](with_thumbs("g"))
    s.add(g)
    size = .6 if how == "smaller" else 1.0
    a, b = (g[R].get_center() * 0 + STANDS[how](P.Dot((*p, 0))).get_center() for p in NEAR[way])
    s.play(P.Act(g, {.6: {R: {"at": a}}}))
    s.wait(.4)
    watch(s, **arm(g))
    began = where(g["right elbow"])
    s.play(P.Act(g, {.7: {R: {"at": b}}}, push=0, overlap=0))
    s.wait(.6)
    ends = where(g["right elbow"]), where(g["right palm"])
    x = seen(s, tmp_path, pld_ir, "shoulder", "elbow", "hand")
    assert np.linalg.norm(np.diff(x[FPS:, 1, :2] - x[FPS:, 0, :2], axis=0), axis=1).max() < .2 * LONG * size
    assert np.allclose(x[-1, 1, :2], ends[0], atol=.002) and np.allclose(x[FPS - 1, 1, :2], began, atol=.002)
    assert np.allclose(x[-1, 2, :2], b[:2], atol=.02) and np.allclose(ends[1], x[-1, 2, :2], atol=.002)
    # The pose is what it is however she came to it.
    t, h = P.Scene(fps=FPS), STANDS[how](with_thumbs("g"))
    t.add(h)
    t.play(P.Act(h, {.6: {R: {"at": b}}}))
    t.wait(.4)
    assert np.allclose(where(h["right elbow"]), ends[0], atol=.002)


def test_a_move_that_goes_well_is_left_as_it_is() -> None:
    s, g = P.Scene(fps=FPS), with_thumbs("g")
    s.add(g)
    s.play(P.Act(g, {.6: {R: {"at": (-1.5, 2.6)}}}))
    s.play(act := P.Act(g, {.7: {R: {"at": (-1.5, 3.4)}}}))
    assert not [c for c in act._ways if c[1] in elbows.SAYS]


def test_poses_at_spoken_words_have_it_too(pld_ir, tmp_path) -> None:  # noqa: F811
    """When the words are spoken is known as the film is made: what was found of the elbow goes along."""
    from palladion.narration.tests.test_narration import FIXTURE, REQUEST, SPEC, fake_store

    s, g = P.Scene(fps=FPS), with_thumbs("g")
    s.lock_dir, s.blob_store = FIXTURE / "riemann.lock", fake_store(tmp_path / "blobs")
    s.add(g)
    a, b = NEAR["down again"]
    s.play(P.Act(g, {.6: {R: {"at": a}}}))
    s.wait(.6)
    watch(s, **arm(g))
    voice = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    s.play(P.Parallel(voice, act := P.Act(g, {voice.cue("curve", 1): {R: {"at": a}}, voice.cue("curve", 1) + .7: {R: {"at": b}}}, push=0, overlap=0)))
    x = seen(s, tmp_path, pld_ir, "shoulder", "elbow", "hand")
    assert [c for c in act._ways if c[1] in elbows.SAYS]
    assert np.linalg.norm(np.diff(x[FPS:, 1, :2], axis=0), axis=1).max() < .2 * LONG and np.linalg.norm(x[-1, 1, :2] - x[FPS, 1, :2]) > .2


@pytest.mark.parametrize("how", ("as drawn", "mirrored"))
@pytest.mark.parametrize("word", ("down", "up", "out", "in"))
def test_a_word_says_where_the_elbow_is(word, how, pld_ir, tmp_path) -> None:  # noqa: F811
    """As far that way as the two bones let it, by an act and as it stands, and while the hand is there."""
    s, g = P.Scene(fps=FPS), STANDS[how](with_thumbs("g"))
    s.add(g)
    to = STANDS[how](P.Dot((-1.1, 2.9, 0) if word in ("down", "up") else (-.45, 2.1, 0))).get_center()
    s.play(P.Act(g, {.6: {R: {"at": to}, "right elbow": word}}))
    s.wait(.6)
    watch(s, **arm(g))
    stands = where(g["right elbow"])
    x = seen(s, tmp_path, pld_ir, "shoulder", "elbow", "hand")
    toward = {"down": (0, -1), "up": (0, 1), "out": (-1, 0), "in": (1, 0)}[word]
    middle = .5 * (x[-1, 0, :2] + x[-1, 2, :2])
    assert np.dot((x[-1, 1, :2] - middle) * (1 if how == "as drawn" or word in ("down", "up") else -1, 1), toward) > .3
    assert np.allclose(x[-1, 2, :2], to[:2], atol=.01) and np.allclose(stands, x[-1, 1, :2], atol=.002)
    h = STANDS[how](with_thumbs("h"))
    P.Scene(fps=FPS).add(h)
    h.set_pose({R: {"at": to}, "right elbow": word})
    assert np.allclose(where(h["right elbow"]), x[-1, 1, :2], atol=.01)


@pytest.mark.parametrize("word", ("up", "in"))
def test_a_word_beside_the_first_place_of_a_hand_takes_the_elbow_there_evenly(word, pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=FPS), with_thumbs("g")
    s.add(g)
    watch(s, **arm(g))
    s.play(P.Act(g, {.8: {R: {"at": (-1.1, 2.9) if word == "up" else (-1.4, 3.3)}, "right elbow": word}}))
    x = seen(s, tmp_path, pld_ir, "shoulder", "elbow", "hand")
    assert np.linalg.norm(np.diff(x[:, 1, :2], axis=0), axis=1).max() * FPS < 2.4 * LONG


def test_a_word_holds_until_the_hand_goes_elsewhere(pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=FPS), with_thumbs("g")
    s.add(g)
    g.set_pose({R: {"at": (-1.1, 2.9)}})
    free = where(g["right elbow"])
    s.play(P.Act(g, {.5: {"right elbow": "up"}}))
    up = where(g["right elbow"])
    s.play(P.Act(g, {.5: {"head": .2}}))
    assert free[1] < 2.9 < up[1] and np.allclose(where(g["right elbow"]), up, atol=.01)
    s.play(P.Act(g, {.5: {R: {"at": (-1.1, 2.95)}}}))
    s.wait(.6)
    stands = where(g["right elbow"])
    assert stands[1] < 2.9
    watch(s, **arm(g))
    x = seen(s, tmp_path, pld_ir, "shoulder", "elbow", "hand")
    assert np.linalg.norm(np.diff(x[:, 1, :2], axis=0), axis=1).max() < .3 and np.allclose(x[-1, 1, :2], stands, atol=.002)


def test_the_two_arms_are_told_alike() -> None:
    g = with_thumbs("g")
    P.Scene(fps=FPS).add(g)
    for word, (x, y) in {"up": (1.1, 2.9), "in": (.45, 2.1), "out": (.45, 2.1)}.items():
        g.set_pose({R: {"at": (-x, y)}, L: {"at": (x, y)}, "right elbow": word, "left elbow": word})
        assert np.allclose(where(g["left elbow"]), where(g["right elbow"]) * (-1, 1), atol=.001)
    assert g.pose({"right elbow": "in"}).mirrored() == g.pose({"left elbow": "in"})


@pytest.mark.parametrize("turn, words", ((math.pi / 2, ("back", "forward")), (-math.pi / 2, ("back", "forward")), (0.0, ("out", "in")), (.5, ("up", "down"))))
def test_a_word_is_of_the_picture_whichever_way_the_figure_looks(turn, words, pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=FPS), porter()
    s.add(g)
    g.set_pose({"turn": turn})
    look = 1 if turn > 0 else -1
    at = where(g["right shoulder"]) + ((.75 * look, .1) if "up" in words else (.5 * look, -.9))
    toward = {"back": (-look, 0), "forward": (look, 0), "out": (-1, 0), "in": (1, 0), "up": (0, 1), "down": (0, -1)}
    x, frames = [], []
    for word in words:
        s.play(P.Act(g, {.5: {R: {"at": (*at, 0)}, "right elbow": word}}))
        s.wait(.4)
        x.append((where(g["right shoulder"]) + at) / 2)
        frames.append((where(g["right elbow"]), where(g["right palm"])))
    for word, middle, (elbow, palm) in zip(words, x, frames):
        assert np.allclose(palm, at, atol=.02) and np.dot(elbow - middle, toward[word]) > .2
    watch(s, **arm(g))
    assert np.allclose(seen(s, tmp_path, pld_ir, "shoulder", "elbow", "hand")[-1, 1, :2], frames[-1][0], atol=.005)


def test_what_no_elbow_can_do_is_said() -> None:
    g = with_thumbs("g")
    P.Scene(fps=FPS).add(g)
    with pytest.raises(ValueError, match="an elbow goes 'up', 'down', 'out', 'in', 'forward' or 'back', not 'left'"):
        g.pose({R: {"at": (-1.1, 2.9)}, "right elbow": "left"})
    with pytest.raises(ValueError, match="'forward', which nobody sees of a figure that faces us just then: say 'out' or 'in', 'up' or 'down'"):
        g.set_pose({R: {"at": (-1.1, 2.9)}, "right elbow": "forward"})
    with pytest.raises(ValueError, match="while its hand is at a place"):
        with_thumbs("h").set_pose({"right elbow": "up"})
