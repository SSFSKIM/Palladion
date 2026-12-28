"""A body that rests on something with a part of it (`rig.against`)."""

from __future__ import annotations

import math
import warnings
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.light.form import flattened
from palladion.rig.against import PLACES, Against, face_of, farthest, least, straight
from palladion.rig.misses import ReachWarning
from palladion.rig.places import through
from palladion.rig.pose import mix

from .test_figure import girl, keys, place, values, watched
from .test_turnaround import view

#: A pixel of a film 1080 high, of a scene 8 high.
PIXEL = 8 / 1080


def wall(x: float, width=1.0, **kw):
    return P.Rectangle(width=width, height=12, key="wall", **kw).move_to((x + width / 2, 2, 0))


def drawn(g, *names) -> np.ndarray:
    """All along the outlines on some chains or joints, in the scene as they are at this line."""
    out = []
    for name in names:
        for part in g[name] if name in g.skeleton.chains else [m for h in g.get_family() if getattr(getattr(h, "_joint", None), "name", None) == name for m in h.submobjects]:
            for h in part.get_family():
                if h.node is not None and h._has_own_points() and not h._owns_members():
                    out.append(along(h))
    return np.concatenate(out)


def along(h) -> np.ndarray:
    """All along an outline, in the scene."""
    c, t = np.asarray(h.get_all_points(), float)[:, :2].reshape(-1, 4, 2), np.linspace(0, 1, 24)[:, None]
    return np.concatenate([(1 - t) ** 3 * a + 3 * t * (1 - t) ** 2 * b + 3 * t * t * (1 - t) * d + t ** 3 * e for a, b, d, e in c])


def at_shoulder(g, side="left") -> np.ndarray:
    p, at = drawn(g, f"{side} arm", "body"), np.array(g[f"{side} shoulder"].get_center()[:2], float)
    return p[np.linalg.norm(p - at, axis=1) < .22]


@pytest.mark.parametrize("x", (.45, .6, .9, 1.3))
def test_a_shoulder_lies_on_a_wall_and_not_in_it(x) -> None:
    g, w = girl(), wall(x)
    P.Scene().add(w, g)
    before = {n: np.array(g[n].get_center()[:2], float) for n in ("left foot", "right foot")}
    g.set_pose({"left shoulder": {"against": w}, "left elbow": -.4})
    assert abs(at_shoulder(g)[:, 0].max() - x) < PIXEL and drawn(g, "left arm", "left hand")[:, 0].max() < x + PIXEL
    assert all(np.allclose(g[n].get_center()[:2], p, atol=1e-3) for n, p in before.items())  # her feet stay
    lean = g["head"].get_center()[0]
    assert lean < 0 if x < .5 else lean > 0 or x < .9  # to it, or out of its way


def test_the_other_side_is_its_mirror_picture() -> None:
    out = []
    for side, s in (("left", 1), ("right", -1)):
        g, w = girl(), P.Rectangle(width=1, height=12).move_to((s * 1.6, 2, 0))
        P.Scene().add(w, g)
        g.set_pose({f"{side} shoulder": {"against": w, "pushes": .5}})
        out.append([(s * p[0], p[1]) for p in (g[n].get_center() for n in ("hips", "chest", "head", f"{side} shoulder"))])
    assert np.allclose(*out, atol=PIXEL)


def test_it_goes_with_a_wall_that_turns_and_moves(pld_ir, tmp_path) -> None:  # noqa: F811
    g, w, s = girl(), wall(1.0), P.Scene(fps=12)
    s.add(w, g.shift((-.4, .1, 0)))
    g.set_pose({"left shoulder": {"against": w}})
    on, *feet, edge, up = watched(s, g["left shoulder"], g["left foot"], g["right foot"])
    s.play(w.animate.shift((.35, 0, 0)).rotate(-.12), run_time=1)
    rows = values(s, tmp_path, pld_ir)
    assert len(rows) >= 12 and all(np.allclose(place(r, f), place(rows[0], f), atol=1e-3) for r in rows for f in feet)
    assert place(rows[-1], on)[0] > place(rows[0], on)[0] + .2
    assert np.abs(np.diff([place(r, on) for r in rows], axis=0)).max() < .15


def test_the_script_reads_what_the_film_shows(pld_ir, tmp_path) -> None:  # noqa: F811
    g, w, s = girl(), wall(.9), P.Scene(fps=20)
    s.add(w, g)
    names = [g[n] for n in ("hips", "head", "left shoulder", "right foot")]
    dots = watched(s, *names)
    s.play(P.Act(g, {.5: {"left shoulder": {"against": w}}, 1: {"left shoulder": {"against": w, "pushes": .8}}}))
    here = [n.get_center()[:2] for n in names]
    s.wait(.4)
    there = values(s, tmp_path, pld_ir)
    assert min(np.abs([place(r, d) - h for d, h in zip(dots, here)]).max() for r in there[19:21]) < 5e-3


def test_one_frame_of_it_is_the_films(pld_ir, tmp_path) -> None:  # noqa: F811
    def film():
        g, w, s = girl(alive=1), wall(.9), P.Scene(fps=10)
        s.add(w, g)
        s.play(P.Act(g, {.5: {"left shoulder": {"against": w}}, 1: {"left shoulder": {"against": None}}}), w.animate.shift((.3, 0, 0)))
        return s
    whole = keys(film(), tmp_path, pld_ir)
    for k in (3, 6, 9):
        assert keys(film(), tmp_path, pld_ir, "--frames", f"{k}:{k + 1}", at=Fraction(k, 10)) == [whole[k]]


def test_what_overshoots_does_not_go_through(pld_ir, tmp_path) -> None:  # noqa: F811
    """An act goes past its poses and settles, a body breathes: the part stays on the face whatever that does."""
    g, w, s = girl(alive=2), wall(.8), P.Scene(fps=24)
    s.add(w, g)
    g.set_pose({"left shoulder": {"against": w}})
    reach, = [d for d in watched(s, g["left shoulder"])]
    s.play(P.Act(g, {.4: {"chest": -.35}, .8: {"chest": .2, "hips": {"shift": (.3, 0)}}, 1.2: g.rest.only("body")}, push=1.5))
    s.wait(1)
    from palladion.rig.reads import now  # what the figure itself says of how deep it is
    from palladion.rig.skeleton import Placed

    rows = values(s, tmp_path, pld_ir)
    assert np.ptp([place(r, reach)[0] for r in rows]) < .2 and np.abs(np.diff([place(r, reach) for r in rows], axis=0)).max() < .12
    g._settle()
    placed = {j: Placed(*(g._places[j].node.read("translation", i) for i in (0, 1)), g._places[j].node.read("angle")) for j in g.skeleton.rest}
    assert abs(now([g._touch(g._contacts()[0], placed)[0]], "how deep")[0]) < PIXEL


def test_from_what_goes_away_it_comes_to_stand_by_itself() -> None:
    at = []
    for x in np.linspace(.6, 4, 60):
        g, w = girl(), wall(float(x))
        P.Scene().add(w, g)
        g.set_pose({"left shoulder": {"against": w}})
        at.append(float(g["hips"].get_center()[0]))
    assert abs(at[-1]) < 1e-3 and max(at) > .5 and np.abs(np.diff(at)).max() < .25


def test_an_act_says_that_it_does_not_come_there() -> None:
    g, near, far, s = girl(), wall(1.2), wall(4), P.Scene()
    s.add(near, far, g)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        s.play(P.Act(g, {.5: {"left shoulder": {"against": near}}, 1: {"left shoulder": {"against": None}}}))
    with pytest.warns(ReachWarning, match="'left shoulder' at 0.5 s stops .* short of what it is against"):
        s.play(P.Act(g, {.5: {"left shoulder": {"against": far}}}))


def test_who_pushes_goes_down_and_sets_a_foot_back() -> None:
    g, w = girl(), wall(.9)
    P.Scene().add(w, g)
    g.set_pose({"left shoulder": {"against": w}})
    calm = {n: np.array(g[n].get_center()[:2], float) for n in ("hips", "left foot", "right foot")}
    g.set_pose({"left shoulder": {"pushes": 1}})
    works = {n: np.array(g[n].get_center()[:2], float) for n in calm}
    assert works["hips"][1] < calm["hips"][1] - .15 and works["right foot"][0] < calm["right foot"][0] - .5
    assert np.allclose(works["left foot"], calm["left foot"], atol=1e-3) and abs(works["right foot"][1] - calm["right foot"][1]) < .02
    assert abs(at_shoulder(g)[:, 0].max() - .9) < PIXEL


@pytest.mark.parametrize("arm", ({}, {"left arm": .9}, {"left arm": -.4, "left elbow": 2.4}))
def test_her_head_and_her_arm_keep_off_what_she_leans_on(arm) -> None:
    g, w = girl(), wall(1.4)
    P.Scene().add(w, g)
    g.set_pose({"left shoulder": {"against": w, "pushes": .6}, **arm})
    assert drawn(g, "head")[:, 0].max() < 1.4 + PIXEL
    assert drawn(g, "left arm", "left hand")[:, 0].max() < 1.4 + PIXEL


def test_what_hangs_loose_lies_down_and_holds_nobody_off() -> None:
    def one(hem):
        g = girl()
        g.mark({"collar": (0, 3.0), "belly": (0, 2.2)}, on="chest").mark({"hem": (.9, 1.6), "other hem": (-.9, 1.6)}, on="hips", loose=P.Spring(3))
        coat = P.Polygon((-.3, 3.1, 0), (.3, 3.1, 0), (hem, 1.5, 0), (-hem, 1.5, 0), fill_opacity=1)
        return g.add(coat, on=("collar", "belly", "hem", "other hem"), name="coat")

    at = []
    for hem in (.5, 1.1):
        g, w = one(hem), wall(1.4)
        P.Scene().add(w, g)
        g.set_pose({"left shoulder": {"against": w}})
        at.append(at_shoulder(g)[:, 0].max())
        assert np.asarray(g["coat"].get_all_points(), float)[:, 0].max() < 1.4 + (.06 if hem > 1 else PIXEL)
    assert at[0] == pytest.approx(1.4, abs=PIXEL) and at[1] == pytest.approx(1.4, abs=PIXEL)


def side(**kw):
    """One who looks to the right."""
    g = P.Rig(joints={"hips": (0, 1.9), "chest": (.02, 2.75), "neck": (0, 3.2), "head": (.08, 3.7), "shoulder": (0, 2.95), "elbow": (-.05, 2.3), "hand": (.05, 1.65), "hip": (0, 1.8), "knee": (.05, 1.0),
                      "foot": (0, .15), "toe": (.3, .08)},
              chains={"back": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot toe"}, sides=("arm", "leg"), profile="right", **kw)
    for s in ("left", "right"):
        g.add(P.Limb(width=(.36, .3, .2, .16)), on=f"{s} leg").add(P.Limb(width=(.28, .24, .17)), on=f"{s} arm")
    return g.add(P.Limb(width=(.62, .7, .4, .24)), on="back").add(P.Circle(.45).move_to((.1, 3.85, 0)), on="head")


@pytest.mark.parametrize("more", ({}, {"hips": {"shift": (0, -.6)}}, {"hips": {"shift": (0, -1.4)}}, {"chest": .3, "head": .4, "left arm": -.9}))
def test_a_back_lies_along_a_wall_with_its_hips_and_its_shoulders(more) -> None:
    g, w = side(), wall(-1.85)
    P.Scene().add(w, g)
    feet = [np.array(g[f"{s} foot"].get_center()[:2], float) for s in ("left", "right")]
    g.set_pose({"back": {"against": w}, **more})
    back = drawn(g, "back")
    hips, chest = (np.array(g[n].get_center()[:2], float) for n in ("hips", "chest"))
    for at in (hips, chest):
        assert abs(back[np.abs(back[:, 1] - at[1]) < .3][:, 0].min() + .85) < PIXEL
    assert min(drawn(g, "back", "head", "left arm", "right arm")[:, 0]) > -.85 - PIXEL  # and nothing beside it goes in
    assert all(np.allclose(g[f"{s} foot"].get_center()[:2], p, atol=1e-3) for s, p in zip(("left", "right"), feet))


def test_an_inside_corner_is_two_parts() -> None:
    """She sits down on what is there: how low that is no pose says."""
    g, w = side(), wall(-1.6)
    floor = P.Rectangle(width=8, height=1).move_to((0, -.42, 0))
    P.Scene().add(w, floor, g)
    g.set_pose({"back": {"against": w}, "hips": {"against": floor, "shift": (0, -1.5)}, "right foot": {"at": (.75, .15)}, "left foot": {"at": (.9, .15)}})
    back = drawn(g, "back")
    assert abs(back[:, 0].min() + .6) < PIXEL and abs(back[:, 1].min() - .08) < PIXEL


def test_what_a_pose_says_of_it() -> None:
    g, w, v = girl(), wall(1), wall(3)
    P.Scene().add(w, v, g)
    a = g.pose({"left shoulder": {"against": w, "press": .5, "turn": .2}})
    assert a["left shoulder", "rests"] == 1 and a["left shoulder", ("against", Against(w))] == 1 and a["left shoulder", "press"] == .5 and a["left shoulder", "turn"] == .2
    b = a | {"left shoulder": {"against": v}}  # what it rests on is said as a whole
    assert ("left shoulder", ("against", Against(w))) not in b and b["left shoulder", "press"] == .3 and b["left shoulder", "turn"] == .2
    assert (a | {"left shoulder": {"pushes": .4}})["left shoulder", ("against", Against(w))] == 1
    assert a.mirrored()["right shoulder", ("against", Against(w))] == 1
    half = mix(g.rest, a, .5)
    assert half["left shoulder", "rests"] == .5 and half["left shoulder", ("against", Against(w))] == 1  # half as much there, not half of the place
    assert g.pose({"left shoulder": {"against": None}})["left shoulder", "rests"] == 0
    g.set_pose(a)
    assert g.get_pose()["left shoulder", ("against", Against(w))] == 1
    g.set_pose(b)
    assert g.get_pose()["left shoulder", ("against", Against(w))] == 0 and g.get_pose()["left shoulder", ("against", Against(v))] == 1


def test_an_act_leaves_a_face_and_comes_back_to_it() -> None:
    g, w = girl(), wall(1)
    P.Scene().add(w, g)
    lies, off = g.pose({"left shoulder": {"against": w}}), g.pose({"left shoulder": {"against": None}})
    keys_, start, _ = through({1: lies, 2: off, 3: g.pose({"left shoulder": {"pushes": .5}})}, g.rest)
    face = "left shoulder", ("against", Against(w))
    assert start[face] == 1 and [k[face] for k in keys_.values()] == [1, 1, 1] and [k["left shoulder", "rests"] for k in keys_.values()] == [1, 0, 0]


@pytest.mark.parametrize("says, error, told", (
    ({"against": 3}, TypeError, "an object of the scene"), ({"against": "wall"}, TypeError, "an object of the scene"), ({"press": 1.4}, ValueError, "from 0 to 1"),
    ({"pushes": -1}, ValueError, "from 0 to 1")))
def test_what_it_does_not_take(says, error, told) -> None:
    with pytest.raises(error, match=told):
        girl().pose({"left shoulder": says})


def test_a_film_without_it_has_the_nodes_it_had() -> None:
    g = girl(alive=1)
    s = P.Scene()
    s.add(g)
    s.play(P.Act(g, {.5: {"left shoulder": .5}}))
    assert not g._leant and s.to_wire()


# -- skins and faces ---------------------------------------------------------------------------------------------------
@pytest.mark.parametrize("shape", ("round", "long", "box", "star"))
def test_a_few_places_go_as_far_as_the_outline_every_way(shape) -> None:
    t = np.linspace(0, 2 * math.pi, 400, endpoint=False)
    r = 1 + .3 * np.cos(5 * t) if shape == "star" else 1
    line = {"long": np.c_[2 * np.cos(t), .5 * np.sin(t)], "box": np.array([(x, y) for x in np.linspace(-1, 1, 40) for y in (-.6, .6)] + [(x, y) for y in np.linspace(-.6, .6, 24) for x in (-1, 1)])}.get(
        shape, np.c_[r * np.cos(t), r * np.sin(t)])
    these, u = farthest(line), np.stack([np.cos(t), np.sin(t)])
    assert len(these) <= PLACES[0] and np.abs((line[these] @ u).max(0) - (line @ u).max(0)).max() < .0065 * np.ptp(line, axis=0).max()


def test_the_side_of_a_thing_that_is_towards_it() -> None:
    w = P.Rectangle(width=1, height=6).move_to((3, 0, 0))
    left = face_of(w, (0, 0), .5, "it")
    assert left.a[0] == left.b[0] == -.5 or abs(left.a[0] - left.b[0]) < 1e-12
    assert left.out[0] < left.a[0]
    box = P.Rectangle(width=4, height=2).move_to((3, -1, 0))
    assert face_of(box, (-.5, .5), .5, "it").out[0] < 1 and face_of(box, (.5, 1.5), .5, "it").out[1] > 1  # of the two that meet at a corner the one it is before
    line = P.Line((1, -3, 0), (1, 3, 0))
    assert face_of(line, (0, 0), .5, "it").out[0] < 1 < face_of(line, (2, 0), .5, "it").out[0]
    with pytest.raises(NotImplementedError, match="no side"):
        face_of(P.Square(.2), (0, 0), .5, "it")


def test_the_straight_pieces_of_an_outline() -> None:
    square = np.array([(0, 0), (.5, 0), (1, 0), (1, 1), (0, 1), (0, .5), (0, 0)], float)
    assert straight(square) == [(0, 2), (2, 3), (3, 4), (4, 6)]
    begun = np.roll(square[:-1], 1, 0)  # in the middle of a side
    assert len(straight(np.r_[begun, begun[:1]])) == 4
    round_ = flattened(*(lambda n: (n.verbs, n.points))(P.Circle(1).node))[0]
    assert all(b - a <= 2 for a, b in straight(round_))


def test_the_least_that_does_it() -> None:
    rows, costs, short = [[1.0, 2.0, 0.0], [0.0, 1.0, 1.0]], [1.0, 3.0, 2.0], [.3, -.2]
    x = np.array(least(rows, costs, short))
    a, w = np.array(rows), np.diag(1 / np.array(costs))
    assert np.allclose(a @ x, short, atol=1e-6) and np.allclose(x, w @ a.T @ np.linalg.solve(a @ w @ a.T, short), atol=1e-6)


# -- what goes along ---------------------------------------------------------------------------------------------------
def test_a_crate_goes_before_him_and_stays_where_he_leaves_it(pld_ir, tmp_path) -> None:  # noqa: F811
    g, crate, s = girl(), wall(1.4), P.Scene(fps=10)
    s.add(crate, g)
    s.play(P.Act(g, {.6: {"left shoulder": {"against": crate, "pushes": .7, "moves": True}}}))
    first = crate.get_center()[0]
    assert first == pytest.approx(1.9, abs=1e-6)  # it goes with what he does from there
    s.play(g.animate(run_time=1).shift((.8, 0, 0)))
    assert crate.get_center()[0] == pytest.approx(2.7, abs=1e-6)
    s.play(P.Act(g, {.4: {"left shoulder": {"against": None}}}))
    s.play(g.animate(run_time=.5).shift((-.5, 0, 0)))
    assert crate.get_center()[0] == pytest.approx(2.7, abs=1e-6)
    dot = P.Dot(key="there").move_to(crate.live.get_center())
    s.add(dot)
    film = [place(f, "there")[0] for f in values(s, tmp_path, pld_ir) if "there" in f]
    assert film[-1] == pytest.approx(2.7, abs=1e-6)


def test_he_who_pushes_keeps_his_lean(pld_ir, tmp_path) -> None:  # noqa: F811
    g, crate, s = girl(), wall(1.4), P.Scene(fps=10)
    s.add(crate, g)
    there, edge = watched(s, g["left shoulder"]), P.Dot(key="edge").move_to(crate.live.get_left())
    s.add(edge)
    s.play(P.Act(g, {.5: {"left shoulder": {"against": crate, "moves": True}}}))
    s.play(g.animate(run_time=1).shift((.8, 0, 0)))
    film = values(s, tmp_path, pld_ir)
    apart = [place(f, "edge")[0] - place(f, there[0])[0] for f in film]
    went = [place(f, "edge")[0] for f in film]
    assert went[-1] == pytest.approx(2.2, abs=1e-5) and all(b >= a - 1e-9 for a, b in zip(went, went[1:]))
    assert np.ptp(apart[7:]) < 1e-4  # from where he has come to it


@pytest.mark.parametrize("first", (True, False))
def test_a_head_that_lay_on_a_thing_keeps_off_it_when_only_the_back_does(first) -> None:
    """The poses that come after leave its neck bent towards the wall, and its own contact has gone."""
    g, w = side(), P.Rectangle(width=2, height=6).move_to((-1.85, 2.5, 0))
    before = lambda: g.set_pose({"head": {"turn": .5, "against": w}})  # noqa: E731
    if first:
        before()
    g.set_pose({"back": {"against": w}, "neck": .9})
    if not first:
        before()
    g.set_pose({"head": {"turn": .2, "against": None}})
    assert abs(min(drawn(g, "back")[:, 0]) + .85) < 2 * PIXEL and min(drawn(g, "head")[:, 0]) > -.85 - PIXEL
    alone = side()
    alone.set_pose({"back": {"against": w}, "neck": .9, "head": .2})
    assert np.abs(drawn(g, "back", "head", "leg") - drawn(alone, "back", "head", "leg")).max() < PIXEL


@pytest.mark.parametrize("turn", (0.0, .5, 1.05, 1.57, -.8))
def test_a_cheek_lies_on_a_wall_by_the_side_of_the_head_that_is_seen(turn) -> None:
    g = P.Rig(joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.8), "hip": (.2, 1.8), "knee": (.24, 1.0), "foot": (.22, .12)},
              chains={"body": "hips chest neck head", "leg": "hips hip knee foot"}, sides=("leg",))
    h, w = P.Head(*map(view, (0, .5, 1.05, 1.57))).scale(.35), wall(.8)
    g.add(P.Limb(width=(.5, .5, .3), color=P.RED), on="body").add(h.move_to((0, 3.9, 0)), on="head", name="face")
    P.Scene().add(w, g)
    g.set_pose({"face": {"turn": turn}, "head": {"against": w}})
    seen = min(h._sides, key=lambda s: abs(s.at - turn)).view
    firm = [along(m)[:, 0].max() for m in seen.get_family() if m.node is not None and m._has_own_points() and not m._owns_members()]
    assert abs(max(firm) - .8) < 2 * PIXEL and abs(g["head"].get_center()[0]) > .05


def test_an_act_finds_the_side_that_is_towards_it_where_it_has_the_part_by_then(pld_ir, tmp_path) -> None:  # noqa: F811
    """She stands with her head higher than the crate and comes down beside it: it is the crate's side that her shoulder lies on, not its top."""
    g, crate, s = girl(), P.Rectangle(width=2, height=2, key="crate").move_to((2.2, 1, 0)), P.Scene(fps=12)
    s.add(crate, g)
    on, = watched(s, g["left shoulder"])
    down = {"hips": {"shift": (0, -1.1)}, "left foot": {"at": (.2, .12, 0)}, "right foot": {"at": (-.2, .12, 0)}}
    s.play(P.Act(g, {.5: {**down, "left shoulder": {"against": crate}}, 1: down}))
    last = place(values(s, tmp_path, pld_ir)[-1], on)
    assert last[1] < 2.2 and .9 < last[0] + .14 < 1.35


def apart(a: np.ndarray, b: np.ndarray) -> float:
    """How far two outlines are from each other, below 0 for how far one is in the other's hull, along the way that parts them best."""
    u = np.linspace(0, 2 * math.pi, 360, endpoint=False)
    u = np.stack([np.cos(u), np.sin(u)])
    return float(((a @ u).min(0) - (b @ u).max(0)).max())


def test_a_head_lies_on_anothers_shoulder_and_goes_with_it(pld_ir, tmp_path) -> None:  # noqa: F811
    he, she, s = girl(), girl(alive=1), P.Scene(fps=12)
    s.add(she, he.shift((-1.3, 0, 0)))
    he.set_pose({"head": {"turn": -.5, "against": she["right shoulder"]}, "body": -.1})
    assert abs(apart(drawn(he, "head"), at_shoulder(she, "right"))) < 3 * PIXEL
    before = he["head"].get_center()[:2]
    head, on = watched(s, he["head"], she["right shoulder"])
    s.play(P.Act(she, {.6: {"chest": .25}}))
    rows = values(s, tmp_path, pld_ir)
    assert np.allclose(place(rows[0], head), before, atol=.02)
    assert np.linalg.norm(place(rows[-1], on) - place(rows[0], on)) > .04 < np.linalg.norm(place(rows[-1], head) - place(rows[0], head))


def test_two_back_to_back_meet_in_the_middle() -> None:
    a, b = girl(), girl()
    P.Scene().add(a.shift((-.75, 0, 0)), b.shift((.75, 0, 0)))
    a.set_pose({"chest": {"against": b["chest"]}, "right arm": .3})
    b.set_pose({"chest": {"against": a["chest"]}, "left arm": .3})
    x, y = (g["chest"].get_center()[0] for g in (a, b))
    assert abs(x + y) < PIXEL and x > -.7 and abs(apart(at_shoulder(a), at_shoulder(b, "right"))) < 3 * PIXEL


def test_heads_on_a_shoulder_and_on_that_head() -> None:
    """He lies on her shoulder and she on his head: he goes by her as she sits, and she by him."""
    for first in (0, 1):
        he, she = girl(), girl()
        P.Scene().add(she, he.shift((-1.3, 0, 0)))
        says = [lambda: he.set_pose({"head": {"turn": -.6, "against": she["right shoulder"]}}), lambda: she.set_pose({"head": {"turn": .5, "against": he["head"]}})]
        for say in says[::-1] if first else says:
            say()
        assert abs(apart(drawn(she, "head"), drawn(he, "head"))) < 4 * PIXEL and -.08 < apart(drawn(he, "head"), at_shoulder(she, "right")) < .08


def test_nobody_rests_on_himself() -> None:
    g = girl()
    P.Scene().add(g)
    with pytest.raises(NotImplementedError, match="same figure"):
        g.set_pose({"head": {"against": g["left shoulder"]}})


def film_of(s, g, w, names, pld_ir, tmp_path) -> list:  # noqa: F811
    """Where some joints of a figure and an edge of a thing are on every frame."""
    ks = watched(s, *(g[n] for n in names))
    s.add(P.Dot(key="edge").move_to(w.live.get_left()))
    return lambda: [[place(f, k) for k in (*ks, "edge")] for f in values(s, tmp_path, pld_ir)]


def test_an_act_leans_a_back_on_a_wall(pld_ir, tmp_path) -> None:  # noqa: F811
    """What says how far it falls short is a deep sum, and no circle."""
    g, w, s = side(), wall(-1.75), P.Scene(fps=12)
    s.add(w, g)
    rows = film_of(s, g, w, ("chest",), pld_ir, tmp_path)
    s.play(P.Act(g, {.5: {"back": {"against": w}}}))
    assert abs(drawn(g, "back")[:, 0].min() + .75) < PIXEL
    there = g["chest"].get_center()[:2]
    assert np.allclose(rows()[-1][0], there, atol=.02)


@pytest.mark.parametrize("edit", (lambda w: w.shift((-.3, 0, 0)), lambda w: w.move_to((1.1, 2, 0)), lambda w: w.rotate(.05), lambda w: w.scale(1.3), lambda w: P.VGroup(w).shift((-.3, 0, 0)),
                                  lambda w: w.stretch(1.5, 0)))
def test_what_is_done_to_the_thing_before_the_first_play_counts(edit, pld_ir, tmp_path) -> None:  # noqa: F811
    g, w, s, twin, there = girl(), wall(1.0), P.Scene(fps=12), girl(), wall(1.0)
    s.add(w, g)
    rows = film_of(s, g, w, ("chest", "left shoulder"), pld_ir, tmp_path)
    g.set_pose({"left shoulder": {"against": w}})
    edit(w)
    edit(there)
    P.Scene().add(there, twin)
    twin.set_pose({"left shoulder": {"against": there}})
    goal = [twin[n].get_center()[:2] for n in ("chest", "left shoulder")]
    assert np.allclose([g[n].get_center()[:2] for n in ("chest", "left shoulder")], goal, atol=1e-6)
    s.wait(.2)
    assert np.allclose(rows()[0][:2], goal, atol=1e-5)


@pytest.mark.parametrize("by_acts", (True, False))
def test_who_comes_back_from_the_other_side_lies_on_that(by_acts, pld_ir, tmp_path) -> None:  # noqa: F811
    g, w, s = girl(), wall(1.1), P.Scene(fps=12)
    s.add(w, g)
    rows = film_of(s, g, w, ("head",), pld_ir, tmp_path)

    def says(pose):
        s.play(P.Act(g, {.5: pose})) if by_acts else (g.set_pose(pose), s.wait(.25))

    on, off = {"chest": {"against": w}}, {"chest": {"against": None}}
    says(on)
    assert abs(drawn(g, "body", "left arm")[:, 0].max() - 1.1) < PIXEL
    says(off)
    s.play(g.animate(run_time=.5).shift((3.2, 0, 0)))
    says(on)
    assert abs(drawn(g, "body", "right arm")[:, 0].min() - 2.1) < PIXEL and g["head"].get_center()[0] > 2.1
    head = g["head"].get_center()[:2]
    says(off)
    s.play(g.animate(run_time=.5).shift((-3.2, 0, 0)))
    says(on)  # on the first one again, and no third
    assert abs(drawn(g, "body", "left arm")[:, 0].max() - 1.1) < PIXEL and len(g._leant) == 2
    last = g["head"].get_center()[:2]
    film = [r[0] for r in rows()]
    assert np.allclose(film[-1], last, atol=.02) and min(np.linalg.norm(np.array(p) - head) for p in film) < .02


def test_the_script_reads_a_thing_that_is_shoved_where_the_film_has_it(pld_ir, tmp_path) -> None:  # noqa: F811
    """By a pose set at once, by plays that are no acts, and where the thing is moved besides."""
    g, crate, s, read = girl(), wall(1.4), P.Scene(fps=12), []
    s.add(crate, g)
    rows = film_of(s, g, crate, ("chest",), pld_ir, tmp_path)
    said = lambda: read.append((len(read), float(crate.get_left()[0])))  # noqa: E731
    times = []

    def play(*what, **how):
        s.play(*what, **how) if what else s.wait(.25)
        said(), times.append(s.time if hasattr(s, "time") else None)

    g.set_pose({"left shoulder": {"against": crate, "moves": True}})
    play()
    play(g.animate(run_time=.5).shift((.5, 0, 0)))
    play(g.animate(run_time=.5).shift((-.4, 0, 0)))  # it stays where he has brought it
    play(g.animate(run_time=.5).shift((.6, 0, 0)))
    play(crate.animate(run_time=.5).shift((.3, 0, 0)))  # somebody else moves it on
    play(g.animate(run_time=.5).shift((.5, 0, 0)))
    assert read[1][1] == pytest.approx(1.9, abs=1e-3) and read[2][1] == pytest.approx(1.9, abs=1e-3) and read[3][1] == pytest.approx(2.1, abs=1e-3)
    assert read[4][1] == pytest.approx(2.4, abs=1e-3) and read[5][1] == pytest.approx(2.6, abs=1e-3)
    film = [r[-1][0] for r in rows()]
    ends = np.cumsum([3, 6, 6, 6, 6, 6]) - 1
    assert np.allclose([film[min(k, len(film) - 1)] for k in ends], [v for _, v in read], atol=.03) and film[-1] == pytest.approx(read[-1][1], abs=2e-3)


@pytest.mark.parametrize("who, on, x, arm, end", ((girl, "left shoulder", 1.0, "left arm", 2.6), (side, "back", -1.85, "right arm", -2.8)))
def test_an_arm_that_is_raised_on_the_side_of_the_wall_passes_before_it(who, on, x, arm, end) -> None:
    """It keeps out of the wall below and above, and goes from the one to the other in some frames and not in one."""
    g, w, hand = who(), wall(x), arm.replace("arm", "hand")
    P.Scene().add(w, g)
    g.set_pose({on: {"against": w}})
    went = []
    for a in np.linspace(.3, 1, 36) * end:  # some .05 of a turn a frame
        g.set_pose({arm: float(a)})
        went.append(g[hand].get_center()[:2].copy())
    step = np.linalg.norm(np.diff(went, axis=0), axis=1)
    assert step.max() < 1 and all((p[0] < x if x > 0 else p[0] > x + 1) for p in (went[0], went[-1]))
