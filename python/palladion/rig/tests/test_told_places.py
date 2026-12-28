"""A place of the scene is a place of the scene: where a hand, a foot and the hips are told to be of a figure that is drawn from several sides, whichever way it looks and wherever it
is at that moment."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig import Limb
from palladion.rig.misses import ReachWarning

from . import test_attached
from .test_clasp import seen, watch, where
from .test_figure import values

FPS = test_attached.FPS
R, L, F = "right hand", "left hand", "right foot"
SIDE = {"hips": (0, 2.7), "chest": (0, 3.4), "neck": (0, 3.75), "head": (.05, 4.1), "right shoulder": (-.05, 3.5), "right elbow": (-.09, 2.6), "right hand": (-.05, 1.8), "left shoulder": (.05, 3.5),
        "left elbow": (.02, 2.6), "left hand": (.08, 1.8), "right hip": (-.03, 2.6), "right knee": (0, 1.5), "right foot": (-.02, .24), "left hip": (.05, 2.6), "left knee": (.08, 1.5), "left foot": (.06, .24)}
FRONT = {"hips": (0, 2.7), "chest": (0, 3.4), "neck": (0, 3.75), "head": (0, 4.1)} | {f"{a} {j}": (s * x, y) for a, s in (("left", 1), ("right", -1)) for j, x, y in (
    ("shoulder", .27, 3.5), ("elbow", .36, 2.6), ("hand", .36, 1.8), ("hip", .14, 2.6), ("knee", .15, 1.5), ("foot", .15, .24))}
RIGHT, LEFT = math.pi / 2, -math.pi / 2


def porter() -> P.Rig:
    """One who looks to the right, drawn from the front and from the other side too, with a palm on each hand."""
    g = P.Rig(joints=SIDE, chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, profile="right", sides=("arm", "leg"))
    g.drawn("front", FRONT, turn=0).drawn("other", {j: (-x, y) for j, (x, y) in SIDE.items()}, turn=LEFT)
    for a in ("left", "right"):
        x, y = SIDE[f"{a} hand"]
        g.add(Limb(width=(.2, .16), key=f"{a} sleeve"), on=f"{a} arm")
        g.add(Limb(width=(.26, .2), key=f"{a} trouser"), on=f"{a} leg")
        g.add(P.Rectangle(width=.1, height=.3, key=f"{a} mitten").move_to((x, y - .15, 0)), on=f"{a} hand")
        g.hand(f"{a} hand", palm=(x + .03, y - .15), fingers=(x, y - .3))
    return g


def told(turn, at, more={}, **says):
    s, g = P.Scene(fps=FPS), porter()
    s.add(g)
    s.play(P.Act(g, {.8: {"turn": turn, R: {"at": at, **more}, **says}}))
    return s, g


@pytest.mark.parametrize("turn", (RIGHT, 1.0, .3, 0.0, -.8, LEFT))
def test_a_hand_is_at_a_place_of_the_scene_whichever_way_he_looks(turn, pld_ir, tmp_path) -> None:  # noqa: F811
    for at in ((-.6, 2.9), (.7, 3.2)):
        s, g = told(turn, at)
        watch(s, palm=g["right palm"], hand=g[R], elbow=g["right elbow"], shoulder=g["right shoulder"])
        assert np.allclose(where(g["right palm"]), at, atol=.02)
        s.wait(1)
        x = seen(s, tmp_path, pld_ir, "palm", "hand", "elbow", "shoulder")[-1, :, :2]
        assert np.allclose(x[0], at, atol=.02)
        assert math.dist(x[2], x[3]) < .95 and math.dist(x[1], x[2]) < .85  # and its arm is an arm


@pytest.mark.parametrize("turn, chest, foot", ((RIGHT, -.9, 0), (.2, .9, -.3), (LEFT, .8, .5), (0.0, 0, .7)))
def test_all_are_there_of_one_whose_chest_or_foot_is_turned_farther_and_whose_hips_are_told_too(turn, chest, foot, pld_ir, tmp_path) -> None:  # noqa: F811
    places = {"hips": (-.3, 2.5), R: (.35, 3.1), L: (-.8, 3.0), F: (.3, .5)}
    s, g = P.Scene(fps=FPS), porter()
    s.add(g)
    s.play(P.Act(g, {.8: {"turn": turn, "chest turn": chest, "right foot turn": foot, **{n: {"at": p} for n, p in places.items()}}}))
    them = {"hips": g["hips"], R: g["right palm"], L: g["left palm"], F: g[F]}
    watch(s, **{n.replace(" ", "_"): h for n, h in them.items()}, elbow=g["right elbow"], shoulder=g["right shoulder"])
    for n, h in them.items():
        assert np.allclose(where(h), places[n], atol=.02), n
    s.wait(1)
    x = seen(s, tmp_path, pld_ir, *(n.replace(" ", "_") for n in them), "elbow", "shoulder")[-1, :, :2]
    assert np.allclose(x[:4], [*places.values()], atol=.02) and math.dist(x[4], x[5]) < .95


def test_it_stays_there_while_he_turns_round_and_is_shifted(pld_ir, tmp_path) -> None:  # noqa: F811
    """On a crate that stands still, while his place goes over in the same play."""
    at = .5, 3.0
    s, g = told(RIGHT, at)
    watch(s, palm=g["right palm"], hips=g["hips"])
    s.play(P.Act(g, {1.5: {"turn": LEFT}}), g.animate(run_time=1.5).shift((.7, 0, 0)))
    assert np.allclose(where(g["right palm"]), at, atol=.02)
    s.wait(.6)
    x = seen(s, tmp_path, pld_ir, "palm", "hips")[round(1.4 * FPS):, :, :2]
    assert np.abs(x[:, 0] - at).max() < 1e-3 and x[-1, 1, 0] == pytest.approx(.7, abs=1e-3)


@pytest.mark.parametrize("turn", (RIGHT, 0.0, LEFT))
def test_a_foot_and_the_hips_are_where_they_are_told(turn, pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = told(turn, None, hips={"at": (-.3, 2.4)}, **{F: {"at": (.4, .5)}})
    watch(s, hips=g["hips"], foot=g[F], left=g["left foot"])
    assert np.allclose(where(g["hips"]), (-.3, 2.4), atol=.01) and np.allclose(where(g[F]), (.4, .5), atol=.01)
    s.wait(1)
    x = seen(s, tmp_path, pld_ir, "hips", "foot", "left")[:, :, :2]
    assert np.allclose(x[-1, :2], ((-.3, 2.4), (.4, .5)), atol=.01)


@pytest.mark.parametrize("turn", (RIGHT, 0.0, LEFT))
def test_fingers_point_by_the_picture_or_by_a_word_of_his(turn, pld_ir, tmp_path) -> None:  # noqa: F811
    ways = {"up": 90, "forward": 0 if turn == RIGHT else 180, (-1, .5): math.degrees(math.atan2(.5, -1)), (1, 1): 45}
    for way, angle in ways.items():
        if way == "forward" and not turn:
            continue
        s, g = told(turn, (.5, 3.1), {"fingers": way})
        watch(s, palm=g["right palm"], hand=g[R])
        s.wait(1)
        x = seen(s, tmp_path, pld_ir, "palm", "right mitten", "hand")[-1]
        points = math.atan2(*(x[0, :2] - x[2, :2])[::-1])  # from its joint to its palm, as from the other side too, where its drawing is turned over
        assert math.degrees(math.remainder(points - math.radians(angle), math.tau)) == pytest.approx(0, abs=1), way
        assert math.degrees(math.remainder(math.atan2(-.15, math.copysign(.03, turn)) + x[1, 2] - points, math.pi)) == pytest.approx(0, abs=1), way
        assert np.allclose(x[0, :2], (.5, 3.1), atol=.02), way


@pytest.mark.parametrize("sides", ("three", "his own two"))
@pytest.mark.parametrize("turn", (RIGHT, .4, -.4, LEFT))
def test_what_is_drawn_in_a_hand_is_where_a_mark_on_it_is_from_the_other_side_too(turn, sides, pld_ir, tmp_path) -> None:  # noqa: F811
    """The ring drawn in a fist, and the mark at which a strap ends."""
    j, k, s = SIDE[R], (SIDE[R][0] + .2, SIDE[R][1] - .16), P.Scene(fps=FPS)
    g = porter() if sides == "three" else P.Rig(joints=SIDE, chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, profile="right", sides=("arm", "leg")).drawn("front", FRONT, turn=0)
    hand = lambda n: P.VGroup(P.Circle(.12, key=f"{n} palm").move_to((*j, 0)), P.Circle(.04, key=f"{n} ring").move_to((*k, 0)))  # noqa: E731
    g.add(P.Drawings({"flat": P.Circle(.12).move_to((*j, 0)), "keys": hand("keys")}), on=R)
    g.mark({"held ring": k}, on=R)
    s.add(g)
    watch(s, mark=g["held ring"])
    s.play(P.Act(g, {.5: {"turn": turn, R: {"at": (.5, 3.0), "turn": .3}}, .9: {R: "keys"}}))
    s.wait(.6)
    row = values(s, tmp_path, pld_ir)[-1]
    mark, ring = (np.reshape([float.fromhex(v) for v in row[n]["world"]], (4, 4)).T for n in ("mark", "keys ring"))
    assert np.allclose((ring @ (*k, 0, 1))[:2], mark[:2, 3], atol=.02)


def test_a_thing_goes_where_it_is_told(pld_ir, tmp_path) -> None:  # noqa: F811
    """What he takes, looking to the left, and carries."""
    s, g = P.Scene(fps=FPS), porter()
    cup = P.Square(.2, key="cup").move_to((-.8, 2.6, 0))
    s.add(g, cup)
    watch(s, lies=cup)
    s.play(P.Act(g, {.4: {"turn": LEFT}, 1.0: {R: {"at": cup, "holds": cup}}, 1.8: {R: {"at": (-.5, 3.3)}}}))
    s.play(P.Act(g, {.8: {R: {"at": (-.7, 3.0), "holds": None}}, 1.4: {R: {"at": None}}}))
    s.wait(.5)
    x = seen(s, tmp_path, pld_ir, "lies")[:, 0, :2]
    assert np.allclose(x[round(.9 * FPS)], (-.8, 2.6), atol=1e-6) and np.allclose(x[round(1.8 * FPS)], (-.5, 3.3), atol=.03) and np.allclose(x[-1], (-.7, 3.0), atol=.02)
    assert np.linalg.norm(np.diff(x, axis=0), axis=1).max() < .12


def test_a_palm_that_is_the_wrist_itself_leaves_the_fingers_their_way(pld_ir, tmp_path) -> None:  # noqa: F811
    """`{"with": "fingers"}` of a hand of which its author wants the wrist at places else."""
    for turn, whose in ((RIGHT, 1), (LEFT, -1)):
        s, g = P.Scene(fps=FPS), porter()
        x, y = SIDE[R]
        g.hand(R, palm=g[R], fingers=(x + .02, y - .3))
        s.add(g)
        watch(s, wrist=g[R])
        s.play(P.Act(g, {.8: {"turn": turn, R: {"at": (.4, 3.0), "fingers": "up"}}}))
        s.wait(1)
        x = seen(s, tmp_path, pld_ir, "wrist", "right mitten")[-1]
        assert np.allclose(x[0, :2], (.4, 3.0), atol=.01)
        assert math.degrees(math.remainder(math.atan2(-.3, .02 * whose) + x[1, 2] - math.pi / 2, math.pi)) == pytest.approx(0, abs=1)


def _short_of(*plays, before=()) -> list[str]:
    """What an act says of hands that don't reach."""
    import warnings

    s, g = P.Scene(fps=FPS), porter().shift((-3.0, 0, 0))
    s.add(g)
    for says in before:
        s.play(says(g))
    with warnings.catch_warnings(record=True) as told:
        warnings.simplefilter("always", ReachWarning)
        s.play(*(p(g) for p in plays))
    return [part for w in told if issubclass(w.category, ReachWarning) for part in str(w.message).split(". Take")[0].split(": ", 1)[1].split("; ")]


def test_what_is_out_of_reach_is_said_of_its_own_moment() -> None:
    """One who walks there and puts his hands on a crate is told of none of these, but of the one that he does not reach as he has come there; and one who is shifted meanwhile is as little."""
    lasts = P.Walk(porter(), by=2.6).seconds
    on = lambda *more: lambda g: P.Act(g, {lasts + .2: {R: {"at": (.4, 3.0), "fingers": "up"}, L: {"at": (.3, 2.8)}}, lasts + 1: {"turn": LEFT, R: {"at": (-1.2, 3.1)}}, **dict(more)})  # noqa: E731
    walks = lambda g: P.Walk(g, by=2.6)  # noqa: E731
    assert _short_of(walks, on()) == [] == _short_of(on(), walks)
    far = _short_of(walks, on((lasts + 1.8, {R: {"at": (2.4, 3.0)}})))
    assert len(far) == 1 and f"'right hand' at {lasts + 1.8:g} s stops 0.94 short" in far[0]
    # As he goes past it he still reaches it, and no more when he is there; and what he reached before he went.
    assert _short_of(walks, lambda g: P.Act(g, {.5: {R: {"at": (-2.2, 3.0)}}, 1.2: {R: {"at": None}}})) == []
    assert len(_short_of(walks, lambda g: P.Act(g, {lasts: {R: {"at": (-2.7, 3.0)}}}))) == 1
    # In a play with an edit of his place, by a value too.
    shifts = lambda g: g.animate(run_time=1).shift((2.6, 0, 0))  # noqa: E731
    assert _short_of(shifts, lambda g: P.Act(g, {1.2: {R: {"at": (.4, 3.0)}}})) == []
    assert len(_short_of(shifts, lambda g: P.Act(g, {.1: {R: {"at": (.4, 3.0)}}, .6: {R: {"at": None}}}))) == 1


@pytest.mark.parametrize("first", ("walks", "turns as he walks"))
def test_he_acts_in_the_play_after_a_walk_from_where_that_took_him(first, pld_ir, tmp_path) -> None:  # noqa: F811
    """There, turned round, and on another way, back and down the picture: the script has him where the film does."""
    s, g = P.Scene(fps=FPS), porter().shift((-3.0, 0, 0))
    s.add(g)
    watch(s, palm=g["right palm"], hips=g["hips"], left=g["left foot"])
    says, at = [], []

    def look():
        s.wait(.5)
        says.append([where(g[n]) for n in ("right palm", "hips", "left foot")]), at.append(test_attached.frame(s))

    walk = P.Walk(g, by=2.6)
    s.play(walk, *([P.Act(g, {.5: {}, 1.2: {"turn": .5}})] if first != "walks" else ()))
    look()
    s.play(P.Act(g, {.6: {R: {"at": (.3, 3.0), "fingers": "up"}}, 1.2: {R: {"at": (-1.0, 3.1)}, "turn": LEFT}}))
    look()
    s.play(P.Walk(g, by=1.2), P.Act(g, {.6: {R: {"at": None}}}))
    look()
    s.play(P.Act(g, {.5: {"turn": 0.0}}))
    s.play(P.Walk(g, by=.8), run_time=1.0)
    look()
    s.play(P.Act(g, {.5: {"turn": RIGHT, "hips": {"at": (-1.2, 2.5)}}}))
    look()
    x = seen(s, tmp_path, pld_ir, "palm", "hips", "left")[..., :2]
    for them, k in zip(says, at, strict=True):
        assert np.allclose(x[min(k, len(x) - 1)], them, atol=.025), k  # but for its breath
    assert says[1][0] == pytest.approx((-1.0, 3.1), abs=.01) and says[2][1][0] < says[1][1][0] - 1 and says[3][1][1] < says[2][1][1] - .05


def test_he_walks_there_and_puts_his_hand_on_it_in_one_play(pld_ir, tmp_path) -> None:  # noqa: F811
    """The crate is where it is, and neither his way there nor his turn on it is anything that a place has to be worked out for."""
    s, g = P.Scene(fps=FPS), porter().shift((-3.0, 0, 0))
    s.add(g)
    watch(s, palm=g["right palm"], hips=g["hips"])
    walk = P.Walk(g, by=2.6)
    s.play(walk, P.Act(g, {walk.seconds + .2: {R: {"at": (.4, 3.0), "fingers": "up"}}, walk.seconds + 1: {"turn": LEFT, R: {"at": (-1.2, 3.1)}}}))
    s.wait(.8)
    x = seen(s, tmp_path, pld_ir, "palm", "hips")[:, :, :2]
    assert np.allclose(x[round((walk.seconds + .3) * FPS), 0], (.4, 3.0), atol=.03) and np.allclose(x[-1, 0], (-1.2, 3.1), atol=.01) and x[-1, 1, 0] == pytest.approx(-.4, abs=.02)
