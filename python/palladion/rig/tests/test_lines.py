"""What a line of a script does to a figure: it acts from there, on the frames after it and not on those before, and what the script
then reads is what is drawn."""

from __future__ import annotations

from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.ir.diagnostics import DiagnosticError

from .test_figure import FPS, girl, keys, place, values, watched
from .test_head import face

REST = {"left hand": (.95, 1.7), "right hand": (-.95, 1.7)}


def went(scene, key, tmp, pld_ir) -> np.ndarray:  # noqa: F811
    return np.array([place(f, key) for f in values(scene, tmp, pld_ir)])


def staged(**kw):
    g, s = girl(**kw), P.Scene(fps=FPS)
    s.add(g)
    return g, s


# -- 1: after a play --------------------------------------------------------------------------------
LINES = {
    "set_pose": lambda g: g.set_pose({"left shoulder": 1.0}),
    "rotate": lambda g: g["left shoulder"].rotate(1.0),
    "set_angle": lambda g: g["left shoulder"].set_angle(1.0),
    "reach": lambda g: g["left hand"].reach((1.1, 2.6, 0)),
}


@pytest.mark.parametrize("line", LINES.values(), ids=list(LINES))
@pytest.mark.parametrize("play", [lambda s, g: s.wait(.5), lambda s, g: s.play(g["right elbow"].animate(run_time=.5).rotate(.3)),
                                  lambda s, g: s.play(P.FadeIn(P.Dot(), run_time=.5))], ids=["wait", "another joint", "another object"])
def test_a_line_after_a_play_acts_from_there(line, play, pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged()
    hand, = watched(s, g["left hand"])
    play(s, g)
    line(g)
    there = g["left hand"].get_center()[:2]
    assert np.linalg.norm(there - REST["left hand"]) > .5
    s.wait(.5)
    at = went(s, hand, tmp_path, pld_ir)
    assert np.allclose(at[:5], REST["left hand"], atol=1e-9) and np.allclose(at[5:], there, atol=1e-6)


def test_a_line_ends_what_a_play_did_and_leaves_what_it_drew(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged()
    hand, = watched(s, g["left hand"])
    s.play(g.animate(run_time=.5).set_pose({"left shoulder": 1.0}))
    up = g["left hand"].get_center()[:2]
    g.set_pose({"left shoulder": 0.0})
    s.wait(.2)
    s.play(g["left shoulder"].animate(run_time=.5).rotate(1.0))
    g["left shoulder"].rotate(-.5)
    half = g["left hand"].get_center()[:2]
    s.wait(.2)
    at = went(s, hand, tmp_path, pld_ir)
    assert np.allclose(at[0], REST["left hand"]) and np.all(np.diff(at[:5, 1]) > 0) and np.linalg.norm(at[4] - up) < .3
    assert np.allclose(at[5:7], REST["left hand"], atol=1e-9) and np.allclose(at[-2:], half, atol=1e-6) and half[1] < up[1] - .3


def test_a_reach_said_again_after_a_release(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged()
    hand, = watched(s, g["left hand"])
    s.play(g["left hand"].animate(run_time=.3).reach((1.1, 2.6, 0)))
    s.play(g["left hand"].animate(run_time=.3).release())
    g["left hand"].reach((1.2, 2.2, 0))
    assert np.allclose(g["left hand"].get_center(), (1.2, 2.2, 0), atol=1e-6)
    s.wait(.2)
    g["left hand"].release()
    s.wait(.2)
    at = went(s, hand, tmp_path, pld_ir)
    assert np.allclose(at[3], (1.1, 2.6), atol=1e-6) and np.allclose(at[6:8], (1.2, 2.2), atol=1e-6)
    assert np.allclose(at[0], REST["left hand"]) and np.allclose(at[-2:], REST["left hand"], atol=1e-6)


def test_drawings_and_marks_after_a_play(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=FPS)
    mouth = P.Drawings({"shut": P.Rectangle(width=2, height=.2), "open": P.Rectangle(width=2, height=1.0)})
    fox = P.Drawings({"front": P.Circle(1), "side": P.Ellipse(width=1, height=2)}, marks={"front": {"nose": (0, 0), "chin": (0, -1)},
                                                                                         "side": {"nose": (.3, 0), "chin": (.2, -1)}})
    s.add(mouth, fox)
    nose, = watched(s, fox["nose"])
    height = P.Dot(key="height").move_to(mouth.live.get_top())
    s.add(height)
    s.wait(.5)
    mouth.set(open=1)
    fox["nose"].shift(.5 * P.UP)
    assert mouth.get_top()[1] == pytest.approx(.5) and np.allclose(fox["nose"].get_center(), (0, .5, 0))
    s.wait(.5)
    f = values(s, tmp_path, pld_ir)
    top, up = np.array([place(x, "height")[1] for x in f]), np.array([place(x, nose)[1] for x in f])
    assert np.allclose(top[:5] - top[0], 0) and np.allclose(top[5:] - top[0], .4, atol=1e-6)
    assert np.allclose(up[:5], 0) and np.allclose(up[5:], .5, atol=1e-6)


def test_what_turned_about_the_figures_middle_stays_where_it_was(pld_ir, tmp_path) -> None:  # noqa: F811
    """A line that raises an arm makes the figure's box another one: the plays before it keep theirs."""
    g, s = staged()
    hand, foot = watched(s, g["left hand"], g["left foot"])
    s.play(g.animate(run_time=.5).scale(.5))
    before = g["left foot"].get_center()[:2]
    g["left hand"].reach((.2, 3.4, 0))
    there = g["left hand"].get_center()[:2]
    s.wait(.2)
    f = values(s, tmp_path, pld_ir)
    assert np.allclose(place(f[5], foot), before, atol=1e-6) and np.allclose(place(f[-1], hand), there, atol=1e-6)


def fox() -> P.Drawings:
    return P.Drawings({"front": P.Circle(1), "side": P.Ellipse(width=1, height=2)}, marks={"front": {"nose": (.2, 0), "chin": (0, -1)},
                                                                                           "side": {"nose": (.5, 0), "chin": (.2, -1)}})


def corners(scene, thing, key: str) -> list[str]:
    """Dots of the scene on two corners of what is drawn of a thing, by their keys."""
    dots = [P.Dot(key=f"{key} {i}").move_to(thing.live.get_corner(c)) for i, c in enumerate((P.UR, P.DL))]
    scene.add(*dots)
    return [d.key for d in dots]


FIGURES = {
    "rig": (girl, lambda g: g["left elbow"].animate(run_time=.3).rotate(1.0), ("left hand", "right foot")),
    "face": (face, lambda f: f.animate(run_time=.3).set("happy", turn=.2), ("left eye", "chin")),
    "drawings": (fox, lambda d: d.animate(run_time=.3).set(side=.5), ("nose", "chin")),
}
SIZED = {
    "scale": lambda g, s: g.scale(.5),
    "rotate": lambda g, s: g.rotate(.7),
    "flip": lambda g, s: g.flip(),
    "stretch": lambda g, s: g.stretch(1.5, 0),
    "set_height": lambda g, s: g.set_height(1.5),
    "in a group": lambda g, s: P.Group(g).scale(.5, about_edge=P.DOWN),
    "played at once": lambda g, s: s.play(g.animate(run_time=0).scale(.5)),
}


@pytest.mark.parametrize("how", SIZED)
@pytest.mark.parametrize("figure", FIGURES)
def test_a_line_that_turns_or_sizes_a_figure_after_a_play(figure, how, pld_ir, tmp_path) -> None:  # noqa: F811
    make, play, names = FIGURES[figure]
    g, s = make(), P.Scene(fps=FPS)
    s.add(g)
    seen, box = watched(s, *(g[n] for n in names)), corners(s, g, "corner")

    def reads():
        return np.array([g[n].get_center()[:2] for n in names]), np.array([g.get_corner(c)[:2] for c in (P.UR, P.DL)])

    s.play(play(g))
    s.wait(.1)
    before, was = reads()
    SIZED[how](g, s)
    after, large = reads()
    s.wait(.2)
    f = values(s, tmp_path, pld_ir)
    at = lambda i, keys: np.array([place(f[i], k) for k in keys])  # noqa: E731
    assert np.abs(after - before).max() > .05 and np.allclose(at(3, seen), before, atol=1e-6) and np.allclose(at(3, box), was, atol=1e-6)
    for i in (4, -1):
        assert np.allclose(at(i, seen), after, atol=1e-6)
        assert how == "rotate" or np.allclose(at(i, box), large, atol=1e-6)
    assert keys(s, tmp_path, pld_ir, "--frames", "5:6", at=Fraction(5, FPS)) == keys(s, tmp_path, pld_ir, "--frames", "5:6")


def test_a_line_that_turns_or_sizes_a_part_of_a_figure_after_a_play(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged()
    sleeve, palm = g["right arm"][0], next(h for h in g.get_family() if h.node is not None and h.node.key == "left palm")
    seen = [corners(s, m, k) for m, k in ((sleeve, "sleeve"), (palm, "palm"))]
    s.play(g.animate(run_time=.3).set_pose({"left elbow": .5, "right elbow": .5}))
    sleeve.rotate(.3)
    palm.scale(2).rotate(.3)
    reads = [[m.get_corner(c)[:2] for c in (P.UR, P.DL)] for m in (sleeve, palm)]
    s.wait(.2)
    f = values(s, tmp_path, pld_ir)[-1]
    for dots, there in zip(seen, reads):
        assert np.allclose([place(f, k) for k in dots], there, atol=5e-3)


# -- 2: copies --------------------------------------------------------------------------------------
def test_a_copy_made_later_has_the_pose_of_its_line(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged()
    s.play(g.animate(run_time=.2).shift(P.LEFT))
    s.play(P.Act(g, {.3: {"left shoulder": 1.0}}, push=0))
    g["right hand"].reach((-1.6, 2.6, 0))
    s.play(P.Walk(g, by=1.0, run_time=.5))
    g["right elbow"].bend = 1
    twin = g.copy().shift(3 * P.RIGHT)
    assert twin.get_pose()["left shoulder", "turn"] == pytest.approx(1.0) and twin["right elbow"].bend == 1
    s.add(twin)
    names = ("left hand", "left elbow", "left foot", "hips")
    mine, its = watched(s, *(g[n] for n in names)), watched(s, *(twin[n] for n in names), of="twin")
    lines = [twin[n].get_center()[:2] for n in names]
    s.wait(.2)
    s.play(twin.animate(run_time=.3).set_pose({"left shoulder": 0.0}))
    s.wait(.1)
    f = values(s, tmp_path, pld_ir)
    k = len(f) - 5
    for a, b, line in zip(mine, its, lines):
        assert np.allclose(place(f[k], b) - place(f[k], a), (3, 0), atol=1e-6) and np.allclose(place(f[k], b), line, atol=1e-6)
    assert np.linalg.norm(place(f[-1], its[0]) - place(f[k], its[0])) > .5 and np.allclose(place(f[-1], mine[0]), place(f[k], mine[0]), atol=1e-9)


def test_a_copy_of_moved_marks_and_drawings(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=FPS)
    fox = P.Drawings({"front": P.Circle(1), "side": P.Ellipse(width=1, height=2)}, marks={"front": {"nose": (0, 0), "chin": (0, -1)},
                                                                                         "side": {"nose": (.3, 0), "chin": (.2, -1)}})
    s.add(fox)
    s.play(fox.animate(run_time=.2).shift(P.LEFT))
    s.play(fox["nose"].animate(run_time=.2).shift(P.UP), fox.animate(run_time=.2).set(side=.25))
    twin = fox.copy().shift(2 * P.RIGHT)
    assert np.allclose(twin["nose"].get_center() - fox["nose"].get_center(), 2 * P.RIGHT, atol=1e-6) and twin["nose"].get_center()[1] == pytest.approx(1)
    assert twin.get_height() == pytest.approx(fox.get_height(), abs=1e-6)
    s.add(twin)
    a, b = watched(s, fox["nose"], twin["nose"], of="noses")
    s.wait(.2)
    f = values(s, tmp_path, pld_ir)
    assert np.allclose(place(f[-1], b) - place(f[-1], a), (2, 0), atol=1e-6) and place(f[-1], b)[1] == pytest.approx(1)


# -- 3, 4: made ahead -------------------------------------------------------------------------------
def test_acts_made_ahead_go_from_where_the_figure_is(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged()
    hand, other = watched(s, g["left hand"], g["right hand"])
    up = {"left shoulder": 1.0}
    s.play(P.Succession(P.Act(g, {.4: up}, push=0), P.Act(g, {.4: g.rest}, push=0), P.Act(g, {.4: up}, push=0), P.Act(g, {.4: g.rest}, push=0)))
    assert np.allclose(g["left hand"].get_center()[:2], REST["left hand"], atol=1e-6)
    a, b = P.Act(g, {.4: {"right shoulder": 1.0}}, push=0), P.Act(g, {.4: g.rest}, push=0)
    s.play(a)
    high = g["right hand"].get_center()[1]
    s.play(b)
    assert np.allclose(g["right hand"].get_center()[:2], REST["right hand"], atol=1e-6)
    f = values(s, tmp_path, pld_ir)
    y = np.array([place(x, hand)[1] for x in f])
    top = y[4]
    assert top > 2.7 and np.allclose(y[[0, 8, 16]], 1.7, atol=1e-6) and y[12] == pytest.approx(top, abs=1e-6) and np.abs(np.diff(y)).max() < .6
    r = np.array([place(x, other)[1] for x in f])
    assert r[20] == pytest.approx(high, abs=1e-6) and r[-1] == pytest.approx(1.7, abs=1e-6)


def test_an_act_that_ends_half_way_is_read_where_it_is_drawn(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged()
    hand, = watched(s, g["left hand"])
    s.play(P.Act(g, {.5: {"left shoulder": 1.2}}, push=0, rate_func=lambda t: .5 * t))
    half = g["left hand"].get_center()[:2]
    s.wait(.2)
    g["left shoulder"].rotate(-.2)
    less = g["left hand"].get_center()[:2]
    s.wait(.2)
    s.play(P.Act(g, {.5: {"left shoulder": 1.2}}, push=0, rate_func=P.there_and_back))
    assert np.allclose(g["left hand"].get_center()[:2], less, atol=1e-6)
    s.wait(.1)
    at = went(s, hand, tmp_path, pld_ir)
    stands = [np.flatnonzero(np.abs(at - v).max(axis=1) < 1e-6) for v in (half, less)]
    assert 2 < half[1] < 2.8 and len(stands[0]) == 2 and np.all(np.diff(stands[0]) == 1) and stands[1][0] == stands[0][-1] + 1
    assert len(stands[1]) >= 3 and stands[1][-1] == len(at) - 1


def test_a_figure_that_breathes_with_marks_and_drawings_is_copied_whole(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged(alive=1.0, loose={"arm": P.Spring(2.0, .4)})
    g.mark({"tuft": (0, 4.6)}, on="head", loose=P.Spring(3, .4))
    g.add(P.Drawings({"shut": P.Square(.1), "open": P.Circle(.1)}).move_to((0, 3.7, 0)), on="head", name="mouth")
    s.play(P.Act(g, {.3: {"mouth": "open", "chest": .1}}, push=0))
    s.play(P.Walk(g, by=1.0, run_time=.6), g["tuft"].animate(run_time=.3).shift(.2 * P.UP))
    twin, tuft = g.copy().shift(3 * P.RIGHT), g.get_pose()["tuft", "y"]
    g.set_pose({"mouth": "shut", "tuft": (0, 0)})
    assert tuft > .19 and twin.get_pose()["mouth", ("drawing", "open")] == pytest.approx(1) and twin.get_pose()["tuft", "y"] == pytest.approx(tuft)
    assert g.get_pose()["mouth", ("drawing", "open")] == pytest.approx(0)
    s.add(twin)
    a, b = watched(s, g["hips"], twin["hips"], of="hips")
    s.wait(.4)
    f = values(s, tmp_path, pld_ir)
    assert np.allclose(place(f[-1], b) - place(f[-1], a), (3, 0), atol=1e-3)  # her springs still come to rest


def test_an_act_leaves_alone_what_only_stands_in_it(pld_ir, tmp_path) -> None:  # noqa: F811
    """A pose of the whole figure in which one arm rests, beside a play that moves that arm."""
    g, s = staged()
    left, = watched(s, g["left hand"])
    s.play(P.Act(g, {.5: g.rest | {"right shoulder": 1.0}}, push=0), g["left shoulder"].animate(run_time=.5).rotate(1.0))
    there = g["left hand"].get_center()[:2]
    assert there[1] > 2.7
    assert len(g._said) == 2  # nothing is a value of its own that nobody moves
    assert np.allclose(went(s, left, tmp_path, pld_ir)[-1], there, atol=.2)


def test_walks_made_ahead_and_in_a_timeline(pld_ir, tmp_path) -> None:  # noqa: F811
    def ahead(g, s):
        s.play(P.Succession(P.Walk(g, by=2), P.Walk(g, by=2)))
        assert g["hips"].get_center()[0] == pytest.approx(4, abs=1e-6)

    def by_hand(g, s):
        a, b = P.Walk(g, by=2), P.Walk(g, to=(4, 0, 0))
        s.play(a)
        s.play(b)
        assert g["hips"].get_center()[0] == pytest.approx(4, abs=1e-6)

    def in_a_timeline(g, s):
        s.timeline = P.Sequential(P.Walk(g, by=2), P.Walk(g, by=2))

    def in_another_order(g, s):
        b, a = P.Walk(g, by=3), P.Walk(g, by=1)
        s.timeline = P.Sequential(a, b)

    for play in (ahead, by_hand, in_a_timeline, in_another_order):
        g, s = girl(), P.Scene(fps=24)
        s.add(g)
        hips, foot = watched(s, g["hips"], g["left foot"])
        play(g, s)
        f = values(s, tmp_path, pld_ir)
        x, feet = np.array([place(k, hips)[0] for k in f]), np.array([place(k, foot) for k in f])
        assert x[0] == pytest.approx(0, abs=1e-6) and x[-1] == pytest.approx(4, abs=1e-4)  # its weight is still coming to rest over its feet
        assert np.diff(x).min() > -.05 and np.abs(np.diff(x)).max() < .25, play.__name__
        assert np.abs(np.diff(feet, axis=0)).max() < .5


def test_a_walk_goes_on_from_one_that_broke_off(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=24)
    s.add(g)
    hips, left, right = watched(s, g["hips"], g["left foot"], g["right foot"])
    s.play(P.Walk(g, by=5, rate_func=lambda t: .55 * t))
    at = g["hips"].get_center()[0]
    assert 3 < at < 4.5
    s.play(P.Walk(g, to=(6, 0, 0)))
    assert g["hips"].get_center()[0] == pytest.approx(6, abs=1e-6)
    f = values(s, tmp_path, pld_ir)
    x = np.array([place(k, hips)[0] for k in f])
    assert np.abs(x - at).min() < .05
    assert np.abs(np.diff(x)).max() < .25 and x[-1] == pytest.approx(6, abs=1e-6)
    for k in (left, right):
        assert np.abs(np.diff([place(v, k) for v in f], axis=0)).max() < .5


# -- 5, 7: what can't be said of a joint ---------------------------------------------------------------
def test_an_animation_that_places_a_joint_is_refused(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged()
    s.play(P.MoveAlongPath(g["left hand"], P.Line((.95, 1.7, 0), (2.5, 4, 0))))
    with pytest.raises(NotImplementedError, match=r"'left hand'.*reach"):
        s.to_wire()
    g, s = staged()
    d = P.Dot(fill_opacity=0).move_to(g["left hand"])
    s.add(d)
    hand, = watched(s, g["left hand"])
    g["left hand"].reach(d.live.get_center())
    s.play(P.MoveAlongPath(d, P.Line((.95, 1.7, 0), (1.3, 2.6, 0)), run_time=.5))
    s.wait(.1)
    assert np.allclose(went(s, hand, tmp_path, pld_ir)[-1], (1.3, 2.6), atol=1e-6)


def test_an_updater_of_a_joint_says_what_to_write() -> None:
    g, s = staged()
    with pytest.raises(NotImplementedError, match=r"set_angle\(v\)"):
        g["left shoulder"].add_updater(lambda j, dt: j.rotate(dt))
    g.add_updater(lambda m, dt: m["left shoulder"].rotate(dt))
    s.wait(.3)
    with pytest.raises(Exception, match=r"set_angle\(v\)"):
        s.to_wire()


# -- 6, 10: two plays at once --------------------------------------------------------------------------
def test_a_hand_that_goes_where_another_is_on_its_way() -> None:
    """What it starts from is not known at the script's line, so nothing is read wrongly."""
    g, s = staged()
    s.play(P.Parallel(P.Act(g, {.5: {"right shoulder": 1.0}}, push=0), g["left hand"].animate(run_time=.5).reach(g["right hand"]).at(.3)))
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN|not known"):
        g["left hand"].get_center()


def test_two_plays_of_one_joint_are_refused_by_its_name() -> None:
    for two in (lambda g: (P.Act(g, {.5: {"left shoulder": 1.0}}), P.Act(g, {.5: {"left shoulder": -1.0}})),
                lambda g: (g["left shoulder"].animate.rotate(1.0), P.Act(g, {.5: {"left shoulder": -1.0}}).at(.3))):
        g, s = staged()
        s.timeline = P.Parallel(*two(g))
        with pytest.raises(DiagnosticError, match="'left shoulder turn' of .*at the same time.* one act"):
            s.to_wire()


# -- 8, 9 ------------------------------------------------------------------------------------------------
def test_a_hand_on_a_rail_stays_there_while_she_moves(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged()
    hand, = watched(s, g["left hand"])
    g["left hand"].reach((1.0, 2.5, 0))
    s.wait(.2)
    s.play(g.animate(run_time=.4).shift(.3 * P.UP))
    assert np.allclose(g["left hand"].get_center(), (1.0, 2.5, 0), atol=1e-6)
    s.play(g.animate(run_time=.4).scale(.95))
    s.play(P.Rotate(g, .2, run_time=.4))
    s.play(g["right hand"].animate(run_time=.4).reach((-.6, 2.9, 0)), g.animate(run_time=.4).shift(.1 * P.RIGHT))
    assert np.allclose(g["right hand"].get_center(), (-.6, 2.9, 0), atol=1e-6)
    assert np.allclose(went(s, hand, tmp_path, pld_ir), (1.0, 2.5), atol=1e-6)


def test_the_side_of_an_elbow_holds_from_its_line(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = staged()
    elbow, hand = watched(s, g["right elbow"], g["right hand"])
    s.play(g["right hand"].animate(run_time=.3).reach((-.7, 2.2, 0)))
    s.wait(.3)
    one = g["right elbow"].get_center()[:2]
    assert g["right elbow"].bend is None
    g["right elbow"].bend = 1
    two = g["right elbow"].get_center()[:2]
    assert g["right elbow"].bend == 1
    s.wait(.3)
    g["right elbow"].bend = None
    s.wait(.2)
    f = values(s, tmp_path, pld_ir)
    at = np.array([place(x, elbow) for x in f])
    assert np.linalg.norm(one - two) > .3
    assert np.allclose(at[3:6], one, atol=1e-6) and np.allclose(at[6:9], two, atol=1e-6) and np.allclose(at[9:], one, atol=1e-6)
    assert np.allclose([place(x, hand) for x in f[3:]], (-.7, 2.2), atol=1e-6)
