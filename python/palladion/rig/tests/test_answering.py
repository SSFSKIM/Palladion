"""The body of a drawn figure answers its hands, its feet and its head (`rig.answering`, `rig.balance`, `rig.moving`, `rig.waiting`)."""

from __future__ import annotations

import hashlib

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig import balance as B
from palladion.rig import moving
from palladion.rig.reads import now

from .test_figure import girl, place, values
from .test_head import face

J = {"hips": (0, 2.74), "chest": (-.02, 3.34), "neck": (0, 3.72), "head": (.05, 4.08), "right shoulder": (-.05, 3.52), "right elbow": (-.09, 2.62), "right hand": (-.05, 1.76),
     "left shoulder": (.06, 3.52), "left elbow": (.03, 2.62), "left hand": (.08, 1.76), "right hip": (-.03, 2.62), "right knee": (.0, 1.50), "right foot": (-.02, .24), "right toe": (.36, .07),
     "left hip": (.05, 2.62), "left knee": (.08, 1.50), "left foot": (.06, .24), "left toe": (.44, .07)}
FRONT = {"hips": (0, 2.74), "chest": (0, 3.34), "neck": (0, 3.72), "head": (0, 4.08), "right shoulder": (-.27, 3.54), "right elbow": (-.36, 2.64), "right hand": (-.36, 1.78), "left shoulder": (.27, 3.54),
         "left elbow": (.36, 2.64), "left hand": (.36, 1.78), "right hip": (-.14, 2.62), "right knee": (-.15, 1.50), "right foot": (-.15, .24), "right toe": (-.17, .06), "left hip": (.14, 2.62),
         "left knee": (.15, 1.50), "left foot": (.15, .24), "left toe": (.17, .06)}
LEG = 2.38
v = lambda f, l, z: np.array([f, l, z], float)  # noqa: E731
#: A man with long legs, and an old woman with short ones.
LONG = B.Body(v(0, 0, 2.74), v(-.02, 0, 3.34), v(0, 0, 3.72), v(.05, 0, 4.4), np.array([v(0, .27, 3.52), v(0, -.27, 3.52)]), np.array([v(0, .14, 2.62), v(0, -.14, 2.62)]), np.array([v(0, .15, .24), v(0, -.15, .24)]),
              np.array([v(0, .34, 1.76), v(0, -.34, 1.76)]), (.9, .86), (1.12, 1.26), (.24, .10, .42))
SHORT = B.Body(v(0, 0, 1.25), v(0, 0, 2.3), v(0, 0, 2.85), v(.02, 0, 3.6), np.array([v(0, .5, 2.42), v(0, -.5, 2.42)]), np.array([v(0, .3, 1.2), v(0, -.3, 1.2)]), np.array([v(0, .3, .2), v(0, -.3, .2)]),
               np.array([v(0, .55, .82), v(0, -.55, .82)]), (.67, .93), (.48, .52), (.2, .12, .3))
W = {w: i for i, w in enumerate(B.WAYS)}


def man(views=False, **kw) -> P.Rig:
    """A figure of joints alone, from the side, or from the front too."""
    g = P.Rig(joints=J, chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot toe"}, sides=("arm", "leg"), profile="right", **{"answers": 1} | kw)
    if views:
        g.drawn("front", FRONT, turn=0)
    return g


def stout() -> P.Rig:
    """One that has something on his back that can lie on a thing."""
    g = man()
    g.add(P.Rectangle(width=.5, height=1.2, fill_opacity=1, stroke_width=0).move_to((0, 3.2, 0)), on="chest").add(P.Rectangle(width=.5, height=.6, fill_opacity=1, stroke_width=0).move_to((0, 2.7, 0)), on="hips")
    return g


def both(x, y, **k) -> dict:
    return {f"{s} hand": {"at": (x, y, 0), **k} for s in ("left", "right")}


FREE = {f"{s} hand": {"at": None} for s in ("left", "right")}


def seen(g: P.Rig, act: P.Act, times, idles=0.0) -> dict:
    """Where the joints are at the seconds of an act, and how they are turned."""
    g._settle()
    reads = [g._places[j].node.read(*a) for j in J for a in (("translation", 0), ("translation", 1), ("angle",))]
    out = []
    for t in times:
        instead = {g._said[c].node.read("value", 0).owner: float(w(np.array([t]))[0]) for c, w in act._ways.items()}
        if g._idles is not None:
            instead |= {n.node.read("value", 0).owner: x for n, x in zip(g._idles, (t, idles, 0.0))}
        out.append(now(reads, "a test", instead=instead).reshape(-1, 3))
    return dict(zip(J, np.array(out).transpose(1, 0, 2)))


def lifts(act: P.Act, since: float, until: float) -> list:
    """When its feet come down between two seconds, by the steps that they take themselves."""
    return [b for c, w in act._ways.items() if c[0] == "answers" and c[1][1] == "goes y" for a, b, *_ in w.steps if since <= b <= until]


def told(body: B.Body, n=1, **k) -> B.Told:
    t = B.Told.of(body, n)
    for name, x in k.items():
        getattr(t, name)[:] = x
    return t


# -- in balance ----------------------------------------------------------------------------------
@pytest.mark.parametrize("body", (LONG, SHORT), ids=("long legs", "short legs"))
@pytest.mark.parametrize("force", ((.6, 0, 0), (-.6, 0, 0), (0, 0, .4)), ids=("pushes", "pulls", "lifts"))
def test_whoever_works_has_his_weight_and_what_he_works_with_over_his_feet(body, force) -> None:
    far, high = body.hips[0] + .8 * body.A, body.hips[2] if force[2] else body.shoulders[0, 2] - .2 * body.A
    t = told(body, hands=(far, 0, high), on=1.0, force=np.array(force) / 2, steps=1.0)
    looks = np.zeros((1, len(B.WAYS)))  # from where it looks for it: with one foot where it helps
    looks[0, W["left foot f"]] = -.35 * np.sign(force[0])
    got = min((B.solve(body, t, x) for x in (None, looks)), key=lambda b: b.cost[0])
    beyond = np.einsum("nj,rj->nr", got.comes_down, B._ROUND) - B.edges(body, t, got.feet)
    assert beyond.max() < .05 * body.L
    assert np.linalg.norm(got.hands - t.hands, axis=-1).max() < .03 * body.A  # and his hands are where they work
    lean = got.x[0, W["hips nod"]] + got.x[0, W["chest nod"]]
    if force[0]:  # into a push, back into a pull, and one foot far on the other side
        assert lean * force[0] > .1 * abs(force[0])
        side = np.sign(force[0])
        assert (side * (got.feet[0, :, 0] - got.middle[0, 0])).min() < -.35 * body.L


def test_the_harder_he_pushes_the_more_he_leans_and_nothing_asks_nothing_of_him() -> None:
    lean = []
    for k in (0, .15, .35, .7):
        got = B.solve(LONG, told(LONG, hands=(1.4, 0, 3.0), on=1.0, force=(k / 2, 0, 0), steps=1.0))
        lean.append(got.x[0, W["hips nod"]] + got.x[0, W["chest nod"]])
    assert abs(lean[0]) < .15 and lean == sorted(lean) and lean[-1] > .5
    assert np.abs(B.solve(LONG, told(LONG)).x[0, :9]).max() < .05


# -- on its way ----------------------------------------------------------------------------------
def test_on_the_way_down_and_up_what_gathers_speed_is_held_by_the_ground_too() -> None:
    n, step = 40, 1 / 16
    low = np.interp(np.arange(n), (8, 14, 22, 28), (0, 1, 1, 0))
    t = told(LONG, n, on=1.0)
    t.hands[:] = np.stack([np.full(n, .5) + .6 * low, 0 * low, 1.9 - 1.6 * low], -1)[:, None]
    rest = B.solve(LONG, told(LONG)).x[0]
    got = moving.goes(LONG, t, step, rest, 0 * rest, np.tile(rest, (n, 1)))
    assert np.allclose(got.x[0], rest) and got.x[:, W["hips z"]].min() < -.08
    com = got.middle
    going = np.zeros((n, 3))
    going[1:-1] = (com[2:] - 2 * com[1:-1] + com[:-2]) / step ** 2 / (moving.FALLS_AT * LONG.head[2])
    t.going[:] = going
    beyond = np.einsum("nj,rj->nr", B.comes_down(t, got), B._ROUND) - B.edges(LONG, t, got.feet)
    assert beyond.max() < .08 * LONG.L
    assert np.abs(np.diff(got.x[:, W["hips z"]], axis=0)).max() / step < 1.6  # nobody drops


# -- an act --------------------------------------------------------------------------------------
def test_without_answers_a_figure_is_what_it_was() -> None:
    def film(**kw) -> bytes:
        s, g = P.Scene(fps=20), girl(alive=1, **kw)
        s.add(g)
        s.play(P.Act(g, {.4: {"right hand": {"at": (-1, 3, 0)}, "hips": {"shift": (.1, -.2)}}, 1: {"right hand": {"at": None}, "left foot": {"at": (.9, .3, 0)}}}))
        s.play(P.Walk(g, by=1.2))
        return hashlib.md5(s.to_wire()).digest()

    assert film() == film(answers=0)
    g = man(answers=0)
    a = P.Act(g, {.5: {**both(1.5, 2.9, pushes=1), "stands": "tired"}, 1.5: FREE})
    assert not [c for c in a._ways if c[0] == "answers" and c[1][1] in ("x", "y", "turn", "twist", "goes x")]
    assert np.allclose(g["hips"].get_center()[:2], J["hips"]) and g._idles is None


def test_a_push_comes_from_the_ground_up() -> None:
    g = man()
    a = P.Act(g, {.8: both(1.6, 2.7), 2.0: both(1.6, 2.7, pushes=1), 3.4: both(1.6, 2.7, pushes=1), 4.4: FREE})
    t = np.arange(0, 6, 1 / 24)
    at = seen(g, a, t)
    work = (t > .85) & (t < 3.4)
    for s in ("left", "right"):  # what a hand is on it stays on
        assert np.abs(at[f"{s} hand"][work, :2] - (1.6, 2.7)).max() < .02
    pushing = (t > 2.2) & (t < 3.3)
    lean = np.degrees(at["chest"][:, 2] - at["chest"][0, 2])
    assert lean[pushing].max() < -20  # into it
    feet = np.sort(np.stack([at[f"{s} foot"][:, 0] for s in ("left", "right")]), 0)
    assert (at["hips"][pushing, 0] - feet[0, pushing]).min() > .45 * LEG  # one foot far behind
    lands = max(lifts(a, 0, 2.2))
    assert abs(lean[np.searchsorted(t, lands)]) < .8 * abs(lean[pushing].mean())  # that foot is there before he leans all the way into it
    assert abs(lean[-1]) < 3 and abs(at["hips"][-1, 1] - J["hips"][1]) < .06 * LEG  # and he stands again


def test_no_foot_slides() -> None:
    """A foot goes anywhere only while it is off the ground."""
    g = man()
    a = P.Act(g, {.8: both(1.6, 2.8, pulls=.2), 1.8: both(1.6, 2.8, pulls=1), (2.4, 3.4): both(1.0, 2.7, pulls=1), 4.4: FREE, 5: {"left foot": {"at": (1.2, .24, 0)}}, 6: {"left foot": {"at": None}}})
    at = seen(g, a, np.arange(0, 7.5, 1 / 48))
    for s in ("left", "right"):
        x, y = at[f"{s} foot"][:, :2].T
        ground = (y[1:] < .25) & (y[:-1] < .25)
        tips = np.abs(np.diff(at[f"{s} foot"][:, 2])) > 1e-4  # with its heel up the ankle goes round the ball
        assert np.abs(np.diff(x))[ground & ~tips].max() < .02


def test_who_lifts_sets_his_feet_goes_down_and_takes_the_load_before_it_goes_up() -> None:
    g = man()
    a = P.Act(g, {.9: both(1.15, .75), 1.5: both(1.15, .75, lifts=.6), 2.7: both(.85, 2.75, lifts=.6), 3.6: both(.85, 2.75, lifts=.6)})
    t = np.arange(0, 3.6, 1 / 24)
    at = seen(g, a, t)
    hips = at["hips"][:, 1]
    assert hips[(t > .8) & (t < 1.5)].max() < 2.74 - .3 * LEG
    for lands in lifts(a, 0, 1.5):
        assert hips[np.searchsorted(t, lands)] > hips.min() + .1 * LEG  # none from down there
    assert at["hips"][t > 3.3, 1].min() > 2.74 - .2 * LEG


def test_what_gives_way_takes_him_along() -> None:
    g = man()
    a = P.Act(g, {.8: both(1.6, 2.7, pushes=.3), 1.8: both(1.6, 2.7, pushes=1), 2.6: both(1.6, 2.7, pushes=1, gives=1), (2.65, 3.2): FREE})
    t = np.arange(0, 6, 1 / 24)
    at = seen(g, a, t)
    hips = at["hips"][:, 0]
    assert hips[(t > 2.7) & (t < 3.6)].max() > hips[np.searchsorted(t, 2.6)] + .25 * LEG  # after it
    feet = np.stack([at[f"{s} foot"][:, 0] for s in ("left", "right")])
    assert feet.max() > feet[:, :60].max() + .4 * LEG  # a foot catches him
    assert abs(hips[-1] - feet[:, -1].mean()) < .25 * LEG and np.abs(np.diff(at["head"][-6:, 0])).max() < .02  # and he stands


def test_a_hand_stays_on_a_thing_that_goes_and_he_goes_along() -> None:
    s, g = P.Scene(fps=24), man()
    gone = P.ValueTracker(0.0)
    s.add(g, crate := P.Rectangle(width=1, height=3, fill_opacity=1).move_to((2.2 + gone.value, 1.5, 0)))
    hands = lambda **k: {f"{x} hand": {"at": (1.65 + gone.value, 2.7, 0), **k} for x in ("left", "right")}  # noqa: E731
    a = P.Act(g, {.8: hands(pushes=.3), 1.6: hands(pushes=.9), 5: hands(pushes=.9)})
    s.play(a, P.Act(gone, {1.8: 0, 5: 3.4}))
    assert crate.get_center()[0] == pytest.approx(5.6)
    steps = [w for c, w in a._ways.items() if c[0] == "answers" and c[1][1] == "goes x"]
    assert min(w.values[-1] for w in steps) > .5 * LEG and max(len(np.unique(np.round(w.values, 3))) for w in steps) >= 3  # by several steps
    for x in ("left", "right"):
        assert g[f"{x} hand"].get_center()[0] == pytest.approx(1.65 + 3.4, abs=.05)


def test_what_a_pose_says_of_a_part_stays_as_it_says_it() -> None:
    g = man()
    a = P.Act(g, {.8: {**both(1.6, 2.7, pushes=1), "hips": {"turn": .1}}, 2: {**both(1.6, 2.7, pushes=1), "hips": None}, 3: both(1.6, 2.7, pushes=1)})
    turn = a._ways["answers", ("hips", "turn")]
    assert abs(float(turn(np.array([.8]))[0])) < 1e-6 and abs(float(turn(np.array([3.0]))[0])) > .2
    p = g.pose({"hips": None}) | {"hips": .3}
    assert p["hips", "turn"] == .3


def test_a_pose_stays_what_its_author_said() -> None:
    g = man()
    said = g.pose({**both(1.6, 2.7, pushes=1), "stands": {"tired": .5}})
    g.set_pose(said)
    got = g.get_pose()
    assert not [c for c in got if c[0] == "answers" and c[1][1] in ("x", "y", "turn", "twist", "goes x", "goes y", "tips")]
    assert got["answers", ("left hand", "works")] == 1 and g["hips"].get_center()[0] < -.1 * LEG
    g.set_pose({"answers": 0})
    assert np.allclose(g["hips"].get_center()[:2], J["hips"], atol=1e-6)


# -- what lies on something ----------------------------------------------------------------------
def test_who_works_with_his_back_sets_his_feet_away_from_what_he_works_against() -> None:
    s, g = P.Scene(fps=24), stout()
    s.add(crate := P.Rectangle(width=1, height=6, fill_opacity=1).move_to((-1.25, 3, 0)), g)
    a = P.Act(g, {.8: {"body": {"against": crate}}, 2: {"body": {"against": crate, "pushes": 1}}, 3: {"body": {"against": crate, "pushes": 1}}})
    s.play(a)
    hips, feet = g["hips"].get_center()[0], [g[f"{x} foot"].get_center()[0] for x in ("left", "right")]
    assert min(feet) > hips + .15 * LEG and g["hips"].get_center()[1] < 2.74 - .1 * LEG
    assert not g._set_back  # and `against` leaves it to that


# -- turns and looks -----------------------------------------------------------------------------
def test_chest_and_hips_go_after_a_head_that_looks_round_by_itself() -> None:
    s, g, f = P.Scene(fps=24), man(views=True), face()
    g.add(f.scale(.3).move_to(g["head"].get_center()), on="head", name="face")
    s.add(g)
    g.set_pose({"turn": 1.57}), f.set(turn=.5)
    a = P.Act(f, {.6: {"turn": -.5}})
    s.play(a)
    chest = a._ways["answers", ("chest", "view")]
    assert float(chest(np.array([2.0]))[0]) < -.3 and not [c for c in f.get_pose() if c[0] == "answers"]
    b = P.Act(f, {.6: {"turn": .5}})
    s.play(b)
    w = b._ways["answers", ("chest", "view")]
    was, ends = (float(x(np.array([9.0]))[0]) for x in (chest, w))
    assert float(w(np.zeros(1))[0]) == pytest.approx(was, abs=1e-6) and ends > was + .3


def test_who_turns_round_steps_and_has_his_hips_over_the_foot_that_stands() -> None:
    g = man(views=True)
    a = P.Act(g, {1.4: {"turn": -1.57}})
    aside, feet = a._ways["answers", ("hips", "aside")], [a._ways["answers", (f"{x} foot", "goes y")] for x in ("left", "right")]
    t = np.linspace(0, 1.6, 97)
    up, side = np.stack([w(t) for w in feet]), aside(t)
    assert up.max() > .02 * LEG and (np.minimum(*up) < 1e-6).all()  # one after the other
    for k, sign in ((0, -1), (1, 1)):  # over the right one while the left one goes
        mid = up[k] > .8 * up[k].max()
        assert (sign * side[mid]).min() > .03


# -- standing ------------------------------------------------------------------------------------
def test_who_is_told_nothing_stands_on_one_leg_and_then_on_the_other() -> None:
    g = P.Rig(joints=FRONT, chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot toe"}, sides=("arm", "leg"), answers=1)
    g._settle()
    at = lambda t, *of: now([g._places[j].node.read("translation", i) for j in of for i in (0, 1)], "a test", instead={  # noqa: E731
        n.node.read("value", 0).owner: x for n, x in zip(g._idles, (t, 1.0, 0.0))}).reshape(-1, 2)
    hips = np.array([at(t, "hips")[0] for t in np.arange(0, 40, .5)])
    assert np.ptp(hips[:, 0]) > .06 * LEG and np.abs(np.diff(hips[:, 0])).max() < .12 * LEG
    assert hips[:, 0].min() < -.02 * LEG < .02 * LEG < hips[:, 0].max()
    assert np.ptp(hips[:, 1]) < .1 * LEG


def test_a_figure_of_several_sides_stands_so_from_the_front_too() -> None:
    g = man(views=True)
    g.set_pose({"turn": 0, "stands": "tired"})
    g._settle()
    left = np.array([now([g._places["hips"].node.read("translation", 0)], "a test", instead={n.node.read("value", 0).owner: x for n, x in zip(g._idles, (t, 1.0, 0.0))})[0] for t in np.arange(0, 40, 1.0)])
    assert np.ptp(left) > .06 * LEG


@pytest.mark.parametrize(("says", "error"), (("sad", KeyError), ({"tired": .4, "sad": 1}, KeyError), (3, TypeError), ({}, TypeError)))
def test_ways_of_standing_have_names(says, error) -> None:
    with pytest.raises(error, match="stands"):
        man().pose({"stands": says})


# -- one act after another -----------------------------------------------------------------------
PUSH, FEET = both(1.6, 2.7, pushes=1), ("left foot", "right foot")


def goes(g: P.Rig, act: P.Act, foot: str, t) -> np.ndarray:
    """How far a foot is from home over the ground through an act, by itself and where it is put."""
    c = "answers", (foot, "goes x")
    return act._ways[c](t) if c in act._ways else np.full(np.shape(t), act._stay[c].values[0] if c in act._stay else act._start.get(c, 0.0))


@pytest.mark.parametrize("acts", (
    ({1: PUSH}, {1: PUSH}, {1: FREE}, {.6: {"head": .2}}),
    ({1: PUSH, 1.6: both(1.6, 2.7, pushes=1, gives=1)}, {1: FREE}),
    ({1: PUSH}, {0: {"head": .1}, 1: FREE}),
    ({1: PUSH}, {1: {"answers": .5}}, {1: {"answers": 1}}, {1: {"answers": 0}}),
), ids=("work and what comes after it", "what gave way", "a pose at once", "how much of it"))
def test_a_foot_that_is_away_goes_on_from_there(acts) -> None:
    s, g, t = P.Scene(fps=20), man(), np.arange(0, 3, 1 / 48)
    s.add(g)
    was = dict.fromkeys(FEET, 0.0)
    for poses in acts:
        s.play(a := P.Act(g, poses))
        for c, w in a._ways.items():  # as does all else that the body does
            assert c[0] != "answers" or c[1][1] not in ("x", "y", "turn", "tips") or float(w(np.zeros(1))[0]) == pytest.approx(a._start.get(c, 0.0), abs=.003)
        for foot in FEET:
            x = goes(g, a, foot, t)
            assert x[0] == pytest.approx(was[foot], abs=1e-6) and np.abs(np.diff(x)).max() < .2 * LEG  # by a step, and no sooner than one can
            was[foot] = x[-1]


def test_a_foot_that_is_put_where_it_stands_stays_there() -> None:
    s, g = P.Scene(fps=20), man()
    s.add(g)
    s.play(P.Act(g, {1: PUSH, 2: FREE}))
    x = float(g["right foot"].get_center()[0])
    assert x < -.3 * LEG
    a = P.Act(g, {.8: {"right foot": {"at": (x + .02, .24, 0)}}, 1.6: {"head": .2}})
    assert np.abs(seen(g, a, np.arange(0, 1.6, 1 / 24))["right foot"][:, 0] - x).max() < .05


@pytest.mark.parametrize("t", (.4, .6, 1))
def test_a_step_takes_time_also_where_there_is_none(t) -> None:
    for a in (P.Act(man(), {t: PUSH}), P.Act(man(), {t: {"left hand": {"at": (1.8, 3.3, 0), "pushes": 1}}})):
        steps = [(b - a_, a_) for c, w in a._ways.items() if c[0] == "answers" and c[1][1] == "goes y" for a_, b, *_ in w.steps]
        assert steps and min(takes for takes, _ in steps) > .2 and min(begins for _, begins in steps) > -1e-9


def test_who_walks_away_from_work_ends_with_his_feet_together(pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=20), man()
    s.add(g, *(dots := [P.Dot(key=f"at {j}").move_to(g[j].live) for j in FEET]))
    s.play(P.Act(g, {1: PUSH, 2: FREE}))
    s.play(P.Walk(g, by=1.5))
    s.play(P.Wait(.5))
    x = np.array([[place(f, d.key)[0] for d in dots] for f in values(s, tmp_path, pld_ir)])
    assert np.abs(np.diff(x[-14:], axis=0)).max() < .1 * LEG and abs(x[-1, 0] - x[-1, 1]) < .15 * LEG


def test_what_gives_way_does_so_at_the_first_pose_and_at_the_last() -> None:
    P.Act(man(), {0: both(1.6, 2.7, pushes=1, gives=1), 1: FREE})
    a = P.Act(man(), {.8: both(1.6, 2.7, pushes=.3), 1.5: both(1.6, 2.7, pushes=.1, gives=1)})
    assert a.seconds == pytest.approx(1.5)


@pytest.mark.parametrize("poses", ({1: {**both(1.5, 2.7), "face": {"turn": -.5}}}, {1: {**both(1.5, 2.7), "face": {"turn": .5}}, 2: {"face": {"turn": -.5}}}), ids=("at once", "after it"))
def test_hands_stay_where_they_work_while_he_looks_round(poses) -> None:
    s, g, f = P.Scene(), man(views=True), face()
    g.add(f.scale(.3).move_to(g["head"].get_center()), on="head", name="face")
    g.set_pose({"turn": 1.57})
    s.add(g)
    s.play(P.Act(g, poses))
    for x in ("left", "right"):
        assert np.abs(g[f"{x} hand"].get_center()[:2] - (1.5, 2.7)).max() < .02


def test_nobody_throws_his_shoulders_about_for_a_balance_that_a_pose_denies_him() -> None:
    g = man()
    at = seen(g, P.Act(g, {1: {"hips": {"shift": (1, 0)}}}), np.arange(0, 1.8, 1 / 24))
    up = at["right shoulder"][:, 1] - at["chest"][:, 1]
    assert np.ptp(up) < .06 and np.abs(np.diff(at["hips"][:, 0])).max() < .1 * LEG


# -- the words -----------------------------------------------------------------------------------
def test_none_lets_go_of_what_a_hand_did() -> None:
    g = man()
    s = P.Scene()
    s.play(P.Act(g, {1: PUSH}))
    s.play(P.Act(g, {1: dict.fromkeys(FREE)}))
    assert g["left hand"].get_center()[1] < 2 and abs(g["hips"].get_center()[1] - 2.74) < .1


def test_what_a_hand_is_against_goes_on_with_the_words_of_that() -> None:
    g, r = man(answers=0), P.Rectangle(width=1, height=6).move_to((1.6, 3, 0))
    for word in ("press", "rubs", "pushes"):
        assert dict(g.pose({"right hand": {word: .5}})) == {("right hand", word): .5}
    p = man().pose({"right hand": {"against": r, "pushes": .5}})
    assert p["right hand", "pushes"] == .5 and p["right hand", "rests"] == 1


@pytest.mark.parametrize("says", ("side", (1,), P.ValueTracker(1.0), P.ValueTracker(1.0).value, {"up": 1, "sideways": 1}))
def test_a_force_is_a_number_or_a_way(says) -> None:
    with pytest.raises(ValueError, match="'right hand': `pushes`"):
        man().pose({"right hand": {"at": (1, 3, 0), "pushes": says}})


@pytest.mark.parametrize("much", ("a lot", float("nan"), -1, True))
def test_how_much_a_body_answers_is_a_number(much) -> None:
    for make in (lambda: man(answers=much), lambda: P.Act(man(), {1: PUSH}, answers=much)):
        with pytest.raises(TypeError, match="answers="):
            make()


# -- with the rest of the film --------------------------------------------------------------------
def test_the_engine_has_it_as_the_script_reads_it_and_a_walk_begins_there(pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=10), man()
    s.add(g, *(dots := [P.Dot(key=f"at {j}").move_to(g[j].live) for j in ("hips", "left hand", "right foot", "left foot")]))
    s.play(P.Act(g, {.8: both(1.6, 2.7, pushes=.3), 1.6: both(1.6, 2.7, pushes=1), 2.2: both(1.6, 2.7, pushes=1, gives=1), (2.3, 2.8): FREE}))
    here = [g[j].get_center()[:2] for j in ("hips", "left hand", "right foot", "left foot")]
    s.play(P.Walk(g, by=2.0))
    s.play(P.Wait(1))
    frames = values(s, tmp_path, pld_ir)
    walked = np.array([[place(f, d.key) for d in dots] for f in frames])
    assert min(np.abs(row - here).max() for row in walked) < .1  # he stands meanwhile, and that stirs by some hundredths
    went = np.abs(np.diff(walked[:, 2:, 0], axis=0)).max(1)  # no foot jumps, into the walk or out of it: the one that catches him goes fastest
    assert went.max() < .85 * LEG and went[-10:].max() < .02
    assert np.abs(walked[-1, 2] - walked[-1, 3]).max() < .4 * LEG and walked[-1, 0, 0] == pytest.approx(walked[-1, 2:, 0].mean(), abs=.3 * LEG)
