"""`P.Head`: a head drawn from several sides that turns all the way and acts as one face."""

from __future__ import annotations

import math
import warnings
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.ir.schema_fb import PathVerb as V
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.acting import Act
from palladion.rig.face import EXPRESSIONS
from palladion.rig.form import Form
from palladion.rig.head import LAGS
from palladion.rig.light import covered
from palladion.rig.reads import now
from palladion.rig.turnaround import OVER

from .test_figure import FPS, girl, keys, place, values, watched
from .test_head import PLACES

NECK = (0, -.74 * 1.3)
EYE = np.array([(-1, -.25), (-.84, .42), (-.08, 1), (.72, .66), (1, .02), (-.70, -.76), (-.02, -1), (.72, -.74)])


def skull(**kw):
    return P.Ellipse(width=2, height=2.6, fill_color="#eab38a", fill_opacity=1, stroke_width=0, **kw)


def view(yaw: float, *more, size: float = 1.0, **kw) -> P.Face:
    """The head of `test_head` as it is drawn from `yaw`: with its near eye alone from the side, and nothing of a face from behind."""
    form = Form((0, 0), (1, 1.3, .85), view=(yaw, 0), neck=NECK)
    see = lambda p: [tuple(size * q) for q in form.seen(p)]  # noqa: E731
    given = {}
    if abs(yaw) < 1:
        given = dict(eyes={s: see(EYE * (k * w / 2, h / 2) + at) for (s, (at, (w, h))), k in zip(PLACES["eyes"].items(), (1, -1))},
                     brows={s: see(b) for s, b in PLACES["brows"].items()}, mouth=see(PLACES["mouth"]))
    elif abs(yaw) < 2:
        way = math.copysign(1, yaw)
        near = lambda *p: [(size * way * x, size * y) for x, y in p]  # noqa: E731
        side, mouth = ("right", 1) if way > 0 else ("left", -1), near((.62, -.45), (.70, -.48), (.80, -.46))
        given = dict(eyes={side[0]: near(*(EYE * (.09, .15) + (.72, .1)))}, brows={side[0]: near((.56, .36), (.62, .46), (.70, .5), (.76, .48), (.80, .44))}, mouth=mouth[::side[1]])
    return P.Face(skull(), *more, round=((0, 0), 2 * size, 2.6 * size), view=yaw, neck=np.multiply(NECK, size), **given, **kw)


def head(**kw) -> P.Head:
    return P.Head(view(.6), view(0), view(1.57), **kw)


def spots(h, *names) -> np.ndarray:
    return np.array([h[n].get_center()[:2] for n in names])


def test_it_is_told_once_and_every_view_does_it() -> None:
    h = head()
    still = [v["mouth inside"].height for v in h.views]
    assert h.get_pose()["face", ("number", "turn")] == pytest.approx(.6)  # as its first view was drawn
    h.set("laughing", turn=1.1)
    assert all(v["mouth inside"].height > s + .3 for v, s in zip(h.views, still)) and len(h.views) == 5
    assert h.get_pose()["mouth", ("drawing", "laugh")] == pytest.approx(1)
    lids = [v["right eye white"].height for v in h.views[:3]]
    h.set("calm", blink=1)
    assert all(v["right eye white"].height < .5 * high for v, high in zip(h.views[:3], [.3] * 3)) and max(lids) < .25
    assert h["teeth"][0] is h.views[0]["teeth"] and len(h["left eye iris"]) == 4  # in all that show it
    g = h.copy()
    g.set("sad", turn=-1)
    assert h.get_pose()["mouth", ("drawing", "frown")] == 0 and g.views[0] is not h.views[0] and not np.allclose(spots(g, "mouth"), spots(h, "mouth"))


@pytest.mark.parametrize("made", [view, lambda yaw: P.Head(view(yaw), mirrored=False)], ids=["a face", "a head"])
@pytest.mark.parametrize("yaw", [0, .4, -.4, 1.57])
def test_a_turn_counts_from_the_front_however_it_is_drawn(yaw, made) -> None:
    f, names = made(yaw), ("mouth", "chin", *(["left eye", "right eye"] if abs(yaw) < 1 else []))
    drawn = spots(f, *names)
    assert f.get_pose()["face", ("number", "turn")] == pytest.approx(yaw)
    assert np.allclose(spots(f.set(turn=yaw, nod=0), *names), drawn, atol=1e-6)
    to = .1 if abs(yaw) < 1 else 1.3
    f.set(turn=to)
    assert np.allclose(spots(f, *names), spots(view(yaw).set(turn=to), *names), atol=.02) and spots(f, "mouth")[0, 0] > .03
    if abs(yaw) < 1:
        assert np.allclose(spots(f.set(turn=0), "mouth", "chin")[:, 0], 0, atol=.03)
    f.set_pose(f.rest)
    assert np.allclose(spots(f, *names), drawn, atol=1e-6)


@pytest.mark.parametrize("made", [lambda: view(.75), lambda: view(-.75), lambda: view(0), lambda: P.Head(view(.75)), lambda: P.Head(view(0), view(.75), mirrored=False)])
def test_a_gaze_takes_a_head_no_farther_than_it_shows_both_its_eyes(made) -> None:
    """A turn that somebody says goes on as far as its drawings hold; one that sees a side goes to that."""
    for way in (1, -1):
        f = made()
        f.look_at((40 * way, 0, 0), head=1)
        turned = now([f._decide().turn.yaw], "turn")[0]
        assert abs(turned) <= .95 and turned * way > -.35
        assert np.abs(spots(f, "left eye", "right eye", "mouth")[:, 0]).max() < .95
        said = min(1.3, max(way * v for v in f._goes_to()[0]))
        with warnings.catch_warnings(record=True) as told:
            warnings.simplefilter("always")
            f.set(turn=1.3 * way)
        assert now([f._decide().turn.yaw], "turn")[0] * way == pytest.approx(said) and said >= way * turned - 1e-6 and len(told) == (said < 1.3)
    h = P.Head(view(0), view(.75), view(1.57)).look_at((400, 0, 0), head=1)
    assert now([h._decide().turn.yaw], "turn")[0] > 1.5


def test_the_nearest_view_is_seen_and_the_eyes_go_on_from_one_to_the_next(pld_ir, tmp_path) -> None:  # noqa: F811
    h, s, t = head(), P.Scene(fps=50), P.ValueTracker(-1.9)
    h.set(turn=t.value)
    for v, side in zip(h.views, h._sides):
        next(o for o in h if o[0] is v).node.key = f"from {side.at:.2f}"
    s.add(h)
    names = watched(s, *(h[n] for n in ("right eye", "left eye", "mouth")))
    s.play(t.animate(run_time=1.9, rate_func=P.linear).set_value(1.9))
    out = values(s, tmp_path, pld_ir)
    sides = [side.at for side in h._sides]
    for f, turn in zip(out, np.linspace(-1.9, 1.9, len(out), endpoint=False)):
        seen = [at for at in sides if f[f"from {at:.2f}"]["properties"].get("visible", [1])[0] not in (0, False, "0x0p+0")]
        near, change = min(abs(at - turn) for at in sides), min(abs(at - turn) for at, *_ in h._met)
        assert len(seen) in ({1} if change > OVER + .05 else {2} if change < OVER - .05 else {1, 2}) and min(abs(at - turn) for at in seen) < near + .05, (turn, seen)  # to a frame
    for n in names:
        at = np.array([place(f, n) for f in out])
        steps = np.linalg.norm(np.diff(at, axis=0), axis=1)
        assert steps.max() < .075, n  # at 2 degrees a frame: nowhere does a feature jump


def test_a_frame_alone_is_the_films(pld_ir, tmp_path) -> None:  # noqa: F811
    tuft = lambda: P.Triangle(fill_color=P.RED, fill_opacity=1, stroke_width=0).scale(.4).move_to((0, 1.5, 0))  # noqa: E731
    views = [view(a).add(tuft(), over=1.3, loose=P.Spring(2.4, .3)) for a in (.6, 0, 1.57)]
    h, bird, s = P.Head(*views, alive=1), P.Dot(key="bird").move_to((-6, 1, 0)), P.Scene(fps=FPS)
    s.add(h, bird)
    s.play(Act(h, {.3: {"happy": 1, "turn": 1.5}, .8: {"angry": 1, "turn": -.4, "nod": -.1}}))
    s.play(h.animate(run_time=.3).look_at(bird, head=.9))
    s.play(bird.animate.move_to((6, 1, 0)), h.animate.set("surprised"))
    whole = keys(s, tmp_path, pld_ir)
    for k in range(0, len(whole), 4):
        assert keys(s, tmp_path, pld_ir, "--frames", f"{k}:{k + 1}", at=Fraction(k, FPS))[0] == whole[k], k


def test_it_turns_after_what_it_looks_at_from_one_side_to_the_other(pld_ir, tmp_path) -> None:  # noqa: F811
    h, bird, s = head(), P.Dot(key="bird").move_to((-6, 0, 0)), P.Scene(fps=20)
    s.add(h, bird)
    chin, = watched(s, h["mouth"])
    h.look_at(bird, head=1)
    s.play(bird.animate(rate_func=P.linear).move_to((6, 0, 0)))
    assert h["mouth"].get_center()[0] > .6
    s.play(h.animate(run_time=.2).look_at(None))
    assert h["mouth"].get_center()[0] == pytest.approx(head()["mouth"].get_center()[0], abs=1e-6)
    x = np.array([place(f, chin)[0] for f in values(s, tmp_path, pld_ir)])[:20]
    assert x[0] < -.55 and x[-1] > .55 and np.all(np.diff(x) > -.01)  # his face goes round with it, never back


def test_a_head_that_has_gone_all_the_way_round_looks_at_the_same_thing_as_before() -> None:
    def seen(turn, head_=.45):
        h = P.Head(view(.6), view(0), view(1.57), view(2.4), view(3.14))
        h.set(turn=turn).look_at((1.5, 0, 0), head=head_)
        P.Scene().add(h)
        return [next(k for k, v in enumerate(h.views) if now([v.node.base("visible")], "it")[0]), *spots(h, "mouth", "right eye").ravel(),
                *(h.views[1][f"{s} eye iris"].get_center()[0] for s in ("right", "left"))]

    for head_ in (.45, 0):
        for turn in (0, .4, -1):
            assert np.allclose(seen(turn, head_), seen(turn + 2 * math.pi, head_), atol=1e-6), (turn, head_)


def test_a_head_copied_after_a_play_is_one_head_and_reads_so() -> None:
    s = P.Scene(fps=FPS)
    g, h, dot = girl(), head(), P.Dot((1.5, .4, 0))
    on = head()
    g.add(on.scale(.3).move_to(g["head"].get_center()), on="head")
    s.add(h, g, dot)
    s.play(h.animate.set("happy", turn=1.5, mouth="oh"), g.animate.set_pose({"face": {"turn": 1.2}, "mouth": "oh"}))
    twin, other = h.copy(), g.copy()
    assert all(v._head() is twin for v in twin.views) and all(v._head() is other["face"] for v in other["face"].views)
    assert twin.views[0]["mouth inside"].height == pytest.approx(h.views[0]["mouth inside"].height) and h.views[0]["mouth inside"].height > .2
    assert np.allclose(twin.get_left(), h.get_left()) and np.allclose(spots(other["face"], "mouth"), spots(on, "mouth"))
    with pytest.raises(Exception, match="head"):
        twin.views[0].set("happy")
    s.play(h.animate.look_at(dot), twin.animate.look_at(dot))  # what it looks at is read after it
    assert np.all(np.isfinite(spots(h, "mouth", "left eye"))) and s.to_wire()


def test_the_other_side_is_the_mirror_picture_and_left_stays_left() -> None:
    h = head()
    h.set(turn=1.3, left_eye={"wide": .5}, right_brow="up", look=(.4, 0), tilt=.1)
    there = spots(h, "left eye", "right eye", "mouth", "chin")
    near = h.views[2]["right brow"].get_center()
    h.set(turn=-1.3, right_eye={"wide": .5}, left_eye="rest", left_brow="up", right_brow="rest", look=(-.4, 0), tilt=-.1)
    assert np.allclose(spots(h, "right eye", "left eye", "mouth", "chin") * (-1, 1), there, atol=1e-6)
    side = h.views[4]
    assert np.allclose(side["right brow"].get_center() * (-1, 1, 1), near, atol=1e-6)  # the mirrored view's right one is the head's left
    assert h["left brow"][0] is h.views[0]["left brow"] and any(m is side["right brow"] for m in h["left brow"])
    assert len(head(mirrored=False).views) == 3 and len(P.Head(view(0), view(.6), view(-.6)).views) == 3


def test_views_drawn_anywhere_stand_on_one_neck_and_one_drawn_larger_meets_the_rest() -> None:
    there, moved = (P.Head(view(0), view(1.57).shift(by)).set(turn=1.3) for by in ((0, 0, 0), (5, 1, 0)))
    assert np.allclose(spots(there, "right eye", "mouth"), spots(moved, "right eye", "mouth"), atol=1e-9) and moved.get_center()[0] < .2
    h = P.Head(view(0), view(.9, size=1.1)).set(turn=.45)
    for part in ("right eye white", "left brow", "upper lip"):
        a, b = (v[part].get_all_points() for v in h.views[:2])
        assert np.allclose(a, b, atol=1e-6)


def test_what_hangs_is_as_late_in_every_view(pld_ir, tmp_path) -> None:  # noqa: F811
    """At a change the hair of the one view is as far behind as that of the other: nothing starts anew."""
    def film(spring):
        tufts = [P.Dot(radius=.05).move_to((0, 1.75, 0)) for _ in range(2)]
        h, s = P.Head(*(view(a).add(t, over=1.3, loose=spring) for a, t in zip((0, .8), tufts)), mirrored=False), P.Scene(fps=40)
        s.add(h, *(P.Dot(key=f"tuft {i}").move_to(t.live.get_center()) for i, t in enumerate(tufts)))
        s.play(h.animate(run_time=.3).set(tilt=.4, turn=.8))
        s.wait(.2)
        return np.array([[place(f, f"tuft {i}") for f in values(s, tmp_path, pld_ir)] for i in range(2)])

    behind = film(P.Spring(2.4, .3)) - film(P.Spring(60, 1))
    assert np.abs(behind[0]).max() > .1
    assert np.abs(behind[0] - behind[1]).max() < .25 * np.abs(behind[0]).max()


def test_what_hangs_stays_on_a_head_that_spins(pld_ir, tmp_path) -> None:  # noqa: F811
    """Twice round in half a second: it is behind, and no farther than hair reaches (`LAGS`)."""
    def film(spring):
        tuft = P.Dot(radius=.05).move_to((0, 1.75, 0))
        h, s = P.Head(view(0).add(tuft, over=1.3, loose=spring), view(3.14), mirrored=False), P.Scene(fps=60)
        s.add(h, P.Dot(key="tuft").move_to(tuft.live.get_center()))
        s.play(h.animate(run_time=.5, rate_func=P.linear).set(turn=4 * math.pi))
        return np.array([place(f, "tuft") for f in values(s, tmp_path, pld_ir)])

    round_ = film(P.Spring(200, 1))
    behind, wide = np.abs(film(P.Spring(2.4, .3)) - round_)[:, 0].max(), np.ptp(round_[:, 0]) / 2
    assert .5 * wide * LAGS < behind < 1.3 * wide * LAGS


def test_a_figure_poses_it_as_a_face(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    h = P.Head(*(view(a, size=.5, collar=(0, -.62)) for a in (.6, 0, 1.57))).scale(1).shift((0, 3.9, 0))
    g.add(h, on="head")
    assert g["face"] is h
    LOOK = g.pose({"face": {"happy": 1, "turn": -1.4}, "head": .3})
    assert LOOK.mirrored()["face", ("number", "turn")] == pytest.approx(1.4)
    s.add(g)
    dot, = watched(s, h["mouth"])
    s.play(Act(g, {.5: LOOK, 1: LOOK | {"mouth": "oh"}}, push=0, overlap=0))
    read = h["mouth"].get_center()[:2]
    assert g.get_pose()["mouth", ("drawing", "oh")] == pytest.approx(1) and read[0] < -.25
    s.wait(.1)
    assert np.allclose(place(values(s, tmp_path, pld_ir)[-1], dot), read, atol=1e-5)


@pytest.mark.parametrize("yaw", [1.57, -1.57, 3.14, 1.1])
def test_a_view_from_the_side_or_behind_takes_every_expression(yaw) -> None:
    f = view(yaw)
    for name in (*EXPRESSIONS, "amazed"):
        f.set(name, turn=yaw + .3)
    assert f.get_pose()["left eye", ("drawing", "wide")] == pytest.approx(.7)  # it says nothing of what isn't there, and keeps it
    if yaw > 3:
        assert not any(f._pieces) and "mouth" not in f._places
        return
    near, far = ("right", "left") if yaw > 0 else ("left", "right")
    f.set("calm", turn=yaw)
    shut = f["mouth inside"].height
    f.set("laughing")
    inside = f["mouth inside"]
    assert inside.height > shut + .4 and inside.width < .5
    edge = inside.get_right()[0] if yaw > 0 else -inside.get_left()[0]
    assert edge < .87  # it opens back from the edge of the face, which is where its lips meet
    assert f[f"{near} eye"].get_center()[0] * yaw > 0 and f[f"{far} eye"].get_center()[1] == pytest.approx(f[f"{near} eye"].get_center()[1])
    with pytest.raises(KeyError):
        f[f"{far} eye iris"]


def test_a_mouth_opens_as_high_from_every_side_and_opens_the_edge_of_a_profile() -> None:
    h = P.Head(view(0), view(1.1), view(1.57), mirrored=False).set("laughing", turn=1.57)
    high = [v["mouth inside"].height for v in h.views]
    assert .7 * high[0] < high[2] < high[1] < high[0]
    front, side = h.views[0], h.views[2]
    inside = side["mouth inside"]
    edge, middle = inside.get_right()[0], inside.get_center()[1]
    ring = side._skin._clip.get_all_points()[:, :2]  # its curves' own polygon, near enough
    verbs = [V.MoveTo, *[V.LineTo] * (len(ring) - 1), V.Close]
    shows = lambda x, y: covered([(verbs, ring)], (x - .01, y - .01, x + .01, y + .01), (3, 3)).mean()  # noqa: E731
    assert shows(edge + .05, middle) == 0 and shows(edge - .5, middle) == 1  # nothing of the skin before the open lips
    assert shows(edge + .1, middle + .7 * high[2]) == shows(edge + .1, middle - high[2]) == 1  # and all of it over them and under
    h.set(turn=0)
    opening = front._skin._clip.get_all_points()[16:, :2]  # after the frame of it all
    assert opening[:, 0].min() > 1.05  # from the front it is all beside the face


@pytest.mark.parametrize("name", ["angry", "afraid", "sad", "laughing"])
def test_nothing_of_a_profile_goes_past_its_edge(name) -> None:
    f = view(1.57)
    rest = max(f[n].get_right()[0] for n in ("right brow", "upper lip"))
    f.set(name)
    assert max(f[n].get_right()[0] for n in ("right brow", "upper lip", "lower lip")) < rest + .05


@pytest.mark.parametrize("shape", ["laugh", "grin", "oh", "yawn"])
@pytest.mark.parametrize("way", [1, -1])
def test_a_tongue_seen_from_the_side_goes_on_to_the_front_of_the_jaw(shape, way) -> None:
    f = view(way * 1.57)
    f.set(mouth=shape)
    tongue, inside = f["tongue"], f["mouth inside"]
    front = [(h.get_right() if way > 0 else h.get_left())[0] for h in (tongue, inside)]
    assert abs(front[0] - front[1]) < .3 * inside.width and tongue.width > .3 * inside.width, (front, tongue.width, inside.width)
    p = tongue.get_all_points()[:, :2]
    area = abs((p[:, 0] * np.roll(p[:, 1], 1) - p[:, 1] * np.roll(p[:, 0], 1)).sum()) / 2
    assert area > .25 * tongue.width * tongue.height  # and doesn't cross itself


def lens(x: float = 0.0, y: float = .95, w: float = .5) -> P.VMobject:
    """Glasses pushed up into the hair: a flat plate with corners, so that a bend of it shows."""
    return P.Polygon((x - w, y - .12, 0), (x, y - .12, 0), (x + w, y - .12, 0), (x + w, y + .12, 0), (x, y + .12, 0), (x - w, y + .12, 0), fill_color="#4466aa", fill_opacity=1, stroke_width=0)


def bent_out_of(was, m) -> tuple[float, np.ndarray]:
    """How far a drawing is from being its first one, moved, turned, slanted and drawn together as a flat piece is; and its corners."""
    p = np.asarray(m.points, float)[:, :2]
    A = np.c_[was, np.ones(len(was))]
    return float(np.abs(A @ np.linalg.lstsq(A, p, rcond=None)[0] - p).max()), p


@pytest.mark.parametrize("stiff", [True, False], ids=["stiff", "bends"])
def test_what_is_stiff_on_a_head_stays_flat_at_every_turn(stiff) -> None:
    glasses = lens()
    f = view(0)
    f.add(glasses, over=1.1, stiff=stiff)
    was = np.asarray(glasses.points, float)[:, :2].copy()
    off = []
    for turn, nod in ((.3, 0), (.7, .3), (-.9, -.2)):
        f.set(turn=turn, nod=nod)
        by, p = bent_out_of(was, glasses)
        off.append(by)
        assert np.abs(p - was).max() > .1  # and goes round with it
    assert max(off) < 1e-6 if stiff else max(off) > .02, off


def test_glasses_go_over_whole_from_one_drawing_of_a_head_into_the_next() -> None:
    """Neither view's bend on the way, and where the one gives way to the other their boxes are one."""
    front, side = lens(), lens(.5, .95, .16)
    faces = view(0), view(1.57)
    for f, g in zip(faces, (front, side)):
        f.add(g, over=1.1, stiff=True)
    was = [np.asarray(g.points, float)[:, :2].copy() for g in (front, side)]
    h = P.Head(*faces)
    apart = {}
    for turn in np.linspace(0, 1.57, 9):
        h.set(turn=float(turn))
        (a, p), (b, q) = (bent_out_of(w, g) for w, g in zip(was, (front, side)))
        assert max(a, b) < 5e-4, turn  # of a head 2 wide
        apart[turn] = max(np.abs(p.min(0) - q.min(0)).max(), np.abs(p.max(0) - q.max(0)).max())
    assert min(apart.values()) < .06, apart


def test_where_glasses_change_drawings_both_are_the_mean_of_the_two() -> None:
    """The lid of a head leans to one side as it is turned from the front, and to the other as it is turned back from a quarter; where the one drawing gives way to the other they are one, corner by corner."""
    faces, its = [view(0), view(.75)], [lens(), lens()]
    for f, g in zip(faces, its):
        f.add(g, over=1.1, stiff=True)
    h = P.Head(*faces, mirrored=False)
    off = {}
    for turn in np.linspace(.2, .55, 36):
        h.set(turn=float(turn))
        off[float(turn)] = float(np.abs(np.asarray(its[0].points)[:, :2] - np.asarray(its[1].points)[:, :2]).max())
    assert min(off.values()) < .02 < .1 < max(off.values()), off


@pytest.mark.parametrize("glasses", [True, False])
def test_a_pin_goes_with_the_head_where_the_next_view_has_glasses_only(glasses) -> None:
    """It slid down over the forehead onto them, and grew to as large as they are."""
    faces, (first, its), pin = [view(0), view(.75)], (lens(0, .1), lens(.4, .1, .4)), P.Rectangle(width=.25, height=.08, fill_color="#c02020", fill_opacity=1, stroke_width=0).move_to((.4, .85, 0))
    if glasses:
        faces[0].add(first, over=1.1, stiff=True)
    faces[0].add(pin, over=1.15, stiff=True)
    faces[1].add(its, over=1.1, stiff=True)
    h = P.Head(*faces)
    h.set(turn=min(m[0] for m in h._met if m[0] > 0) - 1e-3)
    p, a, b = (np.asarray(m.points)[:, :2] for m in (pin, first, its))
    assert p[:, 1].min() > .75 and .15 < np.ptp(p[:, 0]) < .27 and p[:, 0].min() > .4
    assert not glasses or np.abs(a - b).max() < .02


def test_what_is_stiff_has_no_loose_tips() -> None:
    with pytest.raises(ValueError, match="stiff"):
        view(0).add(lens(), over=1.1, stiff=True, loose=P.Spring(2, .3))


def test_it_says_what_is_missing_or_too_much() -> None:
    side = dict(eyes={"right": ((.7, .1), (.2, .3))}, brows={"right": [(.56, .36), (.62, .46), (.70, .5), (.76, .48), (.80, .44)]}, mouth=[(.6, -.45), (.7, -.48), (.8, -.46)])
    assert P.Face(skull(), **side).form.view[0] == pytest.approx(math.pi / 2)  # one eye: from its side
    with pytest.raises(ValueError, match="seen from the side has one eye and the brow over it, here the right one"):
        P.Face(skull(), **(side | {"brows": {"left": PLACES["brows"]["left"]}}))
    with pytest.raises(ValueError, match="view: nothing of the face is seen"):
        P.Face(skull())
    with pytest.raises(TypeError, match="made of `P.Face`s"):
        P.Head(view(0), skull())
    with pytest.raises(ValueError, match="one view at least"):
        P.Head()
    with pytest.raises(ValueError, match="drawn from one side, 0.60"):
        P.Head(view(0), view(.6), view(.6))
    with pytest.raises(ValueError, match="'tiny' for the mouth"):
        P.Head(view(0), view(.6, shapes={"mouth": {"tiny": {"upper": [(-.5, 0), (-.3, 0), (-.1, 0), (0, 0), (.1, 0), (.3, 0), (.5, 0)]}}}))
    with pytest.raises(ValueError, match=r"say it of the head, `head.set"):
        P.Head(view(0).set("happy"), view(.6))
    a, b = view(0), view(.6)
    h = P.Head(a, b)
    with pytest.raises(ValueError, match="a view of a head already"):
        P.Head(a, view(.6))
    for wrong in (lambda: a.set("happy"), lambda: a.animate.look_at((1, 0, 0))):
        with pytest.raises(ValueError, match="one view of a head: say it of the head"):
            wrong()
    with pytest.raises(ValueError, match=r"add .* to it before"):
        b.add(P.Dot(), over=1.3)
    with pytest.raises(TypeError, match=r"side\.add\(hat"):
        h.add(P.Dot())
    with pytest.raises(KeyError, match="knows no 'hapy': did you mean 'happy'"):
        h.set({"hapy": 1})
