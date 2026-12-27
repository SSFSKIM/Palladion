"""Where a face looks, in poses, acts and chains, for a face, a head of several views and one on a figure; and how long what it does stands still."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)

from .test_figure import girl, place, values, watched
from .test_head import face
from .test_turnaround import head

FPS = 50


def subject(kind: str):
    """What is told, and the face that does it, seen from the front."""
    if kind == "face":
        return (f := face()), f
    if kind == "views":
        h = head()
        h.set(turn=0)
        return h, h
    g, f = girl(), face()
    g.add(f.scale(.3).move_to(g["head"].get_center()), on="head")
    return g, f


class Seen:
    """What the eyes, the head and the lids of a face do over a script's film: how far aside in its eye the iris is, how far the eye has gone with
    the head, and how high it is open, by their first frame."""

    def __init__(self, s, f):
        self.s = s
        v = f.views[1] if isinstance(f, P.Head) else f
        self.eye, = watched(s, v["left eye"])
        white = v["left eye white"].live
        s.add(P.Dot(key="pupil").move_to(v["left eye iris"].live), P.Dot(key="open").move_to((white.get_top()[1] - white.get_bottom()[1], 0, 0)))

    def film(self, tmp, pld_ir) -> "Seen":  # noqa: F811
        rows = values(self.s, tmp, pld_ir)
        eye, pupil = (np.array([place(r, k) for r in rows]) for k in (self.eye, "pupil"))
        self.aside, self.up = ((pupil - eye) - (pupil - eye)[0]).T
        self.turned = (eye - eye[0])[:, 0]
        self.open = np.array([place(r, "open")[0] for r in rows]) / place(rows[0], "open")[0]
        return self


@pytest.mark.parametrize("kind", ["face", "views", "figure"])
def test_a_look_in_an_act_is_held_until_another_pose_says_one(kind, pld_ir, tmp_path) -> None:  # noqa: F811
    """The eyes are on it at its moment, the head sets out after them, and a pose that says nothing of it leaves it."""
    (it, f), s = subject(kind), P.Scene(fps=FPS)
    clock = P.Dot().move_to(f.get_center() + 2 * P.RIGHT)
    s.add(it, clock)
    seen = Seen(s, f)
    s.play(P.Act(it, {.6: {"gaze": {"at": clock, "head": .4}}, 1.4: {"mouth": "oh"}, 2.4: {"gaze": None, "mouth": "rest"}}), P.Wait(3.2))
    seen.film(tmp_path, pld_ir)
    there, k = seen.aside.max(), round(.6 * FPS)
    assert there > .02 * f.width and np.allclose(seen.aside[:k - 6], 0, atol=1e-9) and np.allclose(seen.turned[:k - 4], 0, atol=1e-9)
    assert seen.aside[k] > .88 * there and seen.turned[k] < .25 * seen.turned.max()
    held = slice(round(1.3 * FPS), round(2.2 * FPS))
    assert np.ptp(seen.aside[held]) < 1e-9 and np.ptp(seen.turned[held]) < 1e-9 and seen.turned[held].min() > .02 * f.width
    assert seen.aside[held][0] < there - 1e-4  # they have turned back in the head as it came after
    assert abs(seen.aside[-1]) < 1e-6 and abs(seen.turned[-1]) < 1e-6


@pytest.mark.parametrize("kind", ["face", "views", "figure"])
def test_it_goes_on_looking_at_what_it_was_told(kind, pld_ir, tmp_path) -> None:  # noqa: F811
    """An object it follows, after the act too, and from one to another without a jump; a chain says the same."""
    (it, f), s = subject(kind), P.Scene(fps=FPS)
    a, b = (P.Dot().move_to(f.get_center() + d) for d in (3 * P.LEFT, 3 * P.RIGHT + P.UP))
    s.add(it, a, b)
    seen = Seen(s, f)
    s.play(P.Act(it, {.3: {"gaze": a}, .5: {"gaze": b}}), P.Wait(1.2))
    s.play(b.animate(run_time=.4, rate_func=P.linear).shift(6 * P.LEFT))
    s.play(it.animate(run_time=.6).set_pose({"gaze": {"at": a, "head": 0}}))
    pose = it.get_pose()
    seen.film(tmp_path, pld_ir)
    go = seen.aside + seen.turned
    n = [round(t * FPS) for t in (.3, .5)]
    assert seen.aside[n[0]] < 0 < seen.aside[n[1]] and np.abs(np.diff(go)).max() < .6 * np.ptp(go)
    acted = len(go) - round(1.0 * FPS)
    follows = go[acted:acted + round(.4 * FPS)]
    assert np.all(np.diff(follows) < 0) and follows[0] > 0 > follows[-1]
    assert go[-1] < 0 and abs(seen.turned[-1]) < 1e-6  # the eyes alone
    assert pose["gaze", "at"] == 1 and sum(v for c, v in pose.items() if c[0] == "gaze" and c[1][0] == "eyes") == pytest.approx(1)


def test_it_looks_at_a_hand_by_its_name_and_a_copy_at_its_own(pld_ir, tmp_path) -> None:  # noqa: F811
    s, (g, f) = P.Scene(fps=20), subject("figure")
    s.add(g)
    seen = Seen(s, f)
    s.play(P.Act(g, {.4: {"gaze": {"at": "left hand", "head": .2}}}))
    s.play(P.Act(g, {.8: {"left arm": 2.6}}))
    other = g.copy().shift(4 * P.RIGHT)
    assert np.allclose(other["face"]["left eye iris"].get_center() - other["face"]["left eye"].get_center(), f["left eye iris"].get_center() - f["left eye"].get_center(), atol=1e-6)
    seen.film(tmp_path, pld_ir)
    assert seen.up[8] < -.002 and seen.up[-1] > .002  # up after it, as it goes over the head
    with pytest.raises(ValueError, match="it is on no figure"):
        P.Act(face(), {.4: {"gaze": "left hand"}})
    with pytest.raises(KeyError, match="no joint or chain .left wing."):
        P.Act(g, {.4: {"gaze": "left wing"}})


def test_on_a_large_turn_the_lids_fall(pld_ir, tmp_path) -> None:  # noqa: F811
    def least(at, **more) -> float:
        s, f = P.Scene(fps=FPS), face()
        s.add(f)
        seen = Seen(s, f)
        s.play(P.Act(f, {.3: {"gaze": {"at": at, "head": .3, **more}}}), P.Wait(1))
        assert seen.film(tmp_path, pld_ir).open[-1] == pytest.approx(1, abs=.02)
        return seen.open.min()

    assert least((3, 0, 0)) < .3 and least((3, 0, 0), blink=False) > .95 and least((.3, .1, 0)) > .95


def test_a_look_beside_what_it_looks_at_is_an_amount_more() -> None:
    f, g, h = (face() for _ in range(3))
    f.set_pose({"gaze": {"at": (.4, 0, 0), "head": 0}})
    g.set_pose({"gaze": {"at": (.4, 0, 0), "head": 0}, "look": (.2, 0)})
    h.set(look=(-1, 0))
    h.set_pose({"gaze": {"at": (.4, 0, 0), "head": 0}})
    x = [k["left eye iris"].get_center()[0] for k in (f, g, h)]
    assert x[1] > x[0] + .01 and x[2] == pytest.approx(x[0])  # what was left of an amount before is not of this look
    assert not np.isclose(face().set_pose({"look": (.2, 0)})["left eye iris"].get_center()[0], x[1])


def test_acts_made_before_they_are_played_go_on_from_one_another(pld_ir, tmp_path) -> None:  # noqa: F811
    """In a list made on one line, and made in advance: as when each is made where it is played."""
    a, b = (-3, 0, 0), (3, .5, 0)
    poses = [{.3: {"gaze": a, "mouth": "oh"}, .5: {"brows": "up"}}, {.9: {"gaze": b, "mouth": "smile", "brows": "sad"}}]

    def film(how: str):
        s, f = P.Scene(fps=FPS), face()
        s.add(f)
        seen = Seen(s, f)
        lip = f["mouth inside"].live
        s.add(P.Dot(key="lip").move_to((lip.width, lip.height, 0)))
        if how == "each":
            for p in poses:
                s.play(P.Act(f, p))
        else:
            acts = [P.Act(f, p) for p in poses]
            if how == "list":
                s.play(P.Succession(*acts))
            else:
                for act in acts:
                    s.play(act)
        seen.film(tmp_path, pld_ir)
        return np.c_[seen.aside, seen.turned, [place(r, "lip") for r in values(s, tmp_path, pld_ir)]]

    each, list_, advance = (film(h) for h in ("each", "list", "advance"))
    n = min(map(len, (each, list_, advance)))
    assert abs(len(each) - len(list_)) <= 3 and np.abs(advance[:n] - each[:n]).max() < .02
    assert np.abs(list_[:n] - each[:n]).max() < .1  # it knows no angles of the second look but what it can see before the first
    still = slice(round(.82 * FPS), round(1.0 * FPS))
    assert all(np.ptp(film_[still, 2:], axis=0).max() < 1e-6 for film_ in (each, list_, advance))  # and it stands until the next sets out


def test_a_moment_of_two_is_when_the_eyes_set_out_and_the_head_has_come(pld_ir, tmp_path) -> None:  # noqa: F811
    s, f = P.Scene(fps=FPS), face()
    s.add(f)
    seen = Seen(s, f)
    s.play(P.Act(f, {(.5, 1.6): {"gaze": {"at": (3, 0, 0), "head": .5}}, 2: {"brows": "up"}}))
    seen.film(tmp_path, pld_ir)
    a, b = round(.5 * FPS), round(1.6 * FPS)
    assert np.allclose(seen.aside[:a], 0, atol=1e-9) and seen.aside[a + 7] > .9 * seen.aside.max()
    assert seen.turned[(a + b) // 2] < .95 * seen.turned[-1] and np.ptp(seen.turned[b:]) < 1e-6


#: When what a face's poses say has come, by the seconds of the pose and the lead.
LEADS = {.05: .025, .12: .06, .3: .2, 1.0: .9}


@pytest.mark.parametrize("at", LEADS)
def test_what_leads_is_right_at_every_moment(at) -> None:
    f = face()
    act = P.Act(f, {at: "surprised", at + .8: "calm"}, overlap={"eyes": -.1, "brows": .12, "mouth": .3}, push=0)
    comes = {n: act._ways[n, ("drawing", d)] for n, d in (("left eye", "wide"), ("right brow", "up"), ("mouth", "oh"))}
    first = {n: float(w.times[np.argmax(w.values)]) for n, w in comes.items()}
    assert first == pytest.approx({"left eye": LEADS[at], "right brow": at + .12, "mouth": at + .3})
    assert all(np.all(np.diff(w.times) > 0) and w.times[0] == 0 for w in comes.values())
    assert comes["left eye"].times[-1] == pytest.approx(at + .7)


def test_what_a_face_does_stands_still_until_it_begins() -> None:
    """By part, where the act doesn't say, and a figure's limbs by how far they go (`setting_out`)."""
    f, (g, _) = face(), subject("figure")

    def sets_out(act) -> dict:
        t = np.linspace(0, act.seconds, 2001)
        return {c: float(t[np.argmax(np.abs(w(t) - w(0.0)) > 1e-9)]) for c, w in act._ways.items()}

    pose = {"brows": "up", "eyes": "wide", "mouth": "oh", "turn": .4, "look": (.5, 0)}
    parts = {"brow": ("left brow", ("drawing", "up")), "eye": ("left eye", ("drawing", "wide")), "mouth": ("mouth", ("drawing", "oh")),
             "turn": ("face", ("number", "turn")), "look": ("face", ("number", "look x"))}

    def by_part(of, says, **how) -> dict:
        got = sets_out(P.Act(of, {1.5: says}, push=0, overlap=0, **how))
        return {n: 1.5 - got[c] for n, c in parts.items()}

    usual = {"brow": .30, "eye": .16, "mouth": .40, "turn": .60, "look": .12}
    assert by_part(f, pose) == pytest.approx(usual, abs=.01)
    assert by_part(f, pose, within={"mouth": .1, "face": .5}) == pytest.approx(usual | {"mouth": .1, "turn": .5}, abs=.01)
    assert by_part(f, pose, within=.2) == pytest.approx(dict.fromkeys(usual, .2), abs=.01)
    assert by_part(f, pose, within=math.inf) == pytest.approx(dict.fromkeys(usual, 1.5), abs=.01)
    at = {1.5: {"left arm": 1, "face": pose}, (2.5, 4): {"left arm": 0}, 5: {"left arm": .1, "right hand": {"at": (-1.6, 3)}}}
    arm = {}
    for says, how in ((at, {}), (at, {"within": math.inf}), ({1.5: {"left arm": .2}}, {}), ({1.5: {"left arm": 2.4}}, {}), ({1.5: {"left arm": 9}}, {}), ({.5: {"left arm": 1}, 1: {"left arm": 0}}, {"times": 3})):
        ways = P.Act(g, says, push=0, overlap=0, **how)._ways
        limb = [ways[j, "swing"] for j in ("left shoulder", "left elbow", "left hand")]
        goes = [[(round(float(t), 3), round(float(u), 3)) for t, u, a, b in zip(w.times, w.times[1:], w.values, w.values[1:]) if a != b] for w in limb]
        assert goes[0] == goes[1] == goes[2]
        arm[len(arm)] = goes[0]
        if says is at:
            brow, reach = (ways[c].times for c in (("left brow", ("drawing", "up")), ("right hand", "reach")))
            assert (1.2 in brow) == (4.2 < max(t for t in reach if t < 5)) == (not how)
    first, then, last = arm[0]
    assert .32 < 1.5 - first[0] < .8 and then == (2.5, 4) and 5 - last[0] == pytest.approx(.32, abs=.03)
    assert arm[1] == [(0, 1.5), (2.5, 4), (4, 5)]
    near, far, farthest = (1.5 - arm[k][0][0] for k in (2, 3, 4))
    assert .32 < near < .42 < .8 < far < farthest == pytest.approx(.32 + 2 * .38)
    assert arm[5][0][0] == 0 and all(b[0] == a[1] for a, b in zip(arm[5], arm[5][1:]))  # what goes round and round doesn't stand
    act = P.Act(face(), {.5: {"gaze": (3, 0, 0)}})
    assert act.seconds == .5 and act._whole > .8  # the head comes after its end


@pytest.mark.parametrize("within", [.3, {"left hand": .3}, {"left arm": .3}])
def test_a_hand_stands_where_it_is_until_it_goes_to_the_next_place(within, pld_ir, tmp_path) -> None:  # noqa: F811
    """`within` for a hand at places: from where its limb has it, from one place to another in an arc, onto a point of the figure, and off again."""
    s, g = P.Scene(fps=FPS), girl()
    s.add(g)
    hand, chest = watched(s, g["left hand"], g["chest"])
    a, b = np.array((1.3, 2.6)), np.array((1.3, 3.8))
    s.play(P.Act(g, {.8: {"left hand": {"at": a}}, 1.6: {"left hand": {"at": b}}, 2.4: {"left hand": {"at": "chest"}}, 3.2: {"left hand": {"at": None}}}, within=within, push=0))
    rows = values(s, tmp_path, pld_ir)
    at = np.array([place(r, hand) for r in rows])
    for t, where in ((0, at[0]), (.8, a), (1.6, b), (2.4, place(rows[0], chest)), (3.2, at[0])):
        k, until = round(t * FPS), round((t + (.8 - .3)) * FPS) if t < 3.2 else len(at)
        assert np.allclose(at[k:until - 1], where, atol=2e-3), (t, np.abs(at[k:until - 1] - where).max())
        if t < 3.2:
            assert np.linalg.norm(at[until + 4] - where) > 1e-3
    way = at[round(1.3 * FPS):round(1.6 * FPS)]
    assert np.abs(way[:, 0] - 1.3).max() > .03  # straight up, but for the arc round the shoulder


def test_what_a_gaze_does_not_take_is_said() -> None:
    f = face()
    for wrong, match in (({"at": (1, 0, 0), "head": 1.2}, "a share of the way"), ({"head": .3}, "what it looks `at`"), ({"at": (1, 0, 0), "eyes": 1}, "what it looks `at`")):
        with pytest.raises(ValueError, match=match):
            f.pose({"gaze": wrong})
    with pytest.raises(KeyError):
        girl().pose({"gaze": (1, 0, 0)})
    p, q = f.pose({"gaze": (1, 0, 0), "mouth": "oh"}), f.pose({"gaze": (2, 0, 0)})
    assert sum(c[0] == "gaze" and c[1][0] == "eyes" for c in p | q) == 1 and ("mouth", ("drawing", "oh")) in p | q
    assert not any(c[0] == "gaze" for c in p.only("mouth")) and any(c[0] == "gaze" for c in p.only("gaze"))


def test_the_expressions_are_one_table() -> None:
    from palladion.rig.expressions import EXPRESSIONS
    from palladion.rig.face import EXPRESSIONS as same

    assert same is EXPRESSIONS and set(EXPRESSIONS) <= set(face().expressions)
