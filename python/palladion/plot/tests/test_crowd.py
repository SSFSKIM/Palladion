"""A counted crowd: how many marks stand where, that a mark stays one person through every action, and
that a read says what is drawn."""

from __future__ import annotations

import copy
import itertools
import random
import re
import runpy
import struct

import numpy as np
import pytest

import palladion as P
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.ir.schema_fb import PathVerb as V
from palladion.plot import _crowd_layout as layout
from palladion.plot._crowd_moves import CLEAR, _near, meets, pairs
from palladion.plot.crowd import LEAST, RADIUS, Crowd, Gathering, _parts
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

from .conftest import ROOT

COUNTS = {"ill": {"positive": 9, "negative": 1}, "well": {"positive": 99, "negative": 891}}
FIELD = P.Area(-6.5, -2.5, 6.5, 2.5, "field")
FLAT = [("ill", "positive"), ("ill", "negative"), ("well", "positive"), ("well", "negative")]


def crowd(counts=None, **given) -> Crowd:
    return P.Crowd(COUNTS if counts is None else counts, **{"within": FIELD, **given})


def inside(marks, area, reach=0.) -> bool:
    x, y = marks[:, 0], marks[:, 1]
    return x.min() - reach >= area.x0 and x.max() + reach <= area.x1 and y.min() - reach >= area.y0 \
        and y.max() + reach <= area.y1


def box(h):
    return *(h.get_corner(P.DL)[:2]), *(h.get_corner(P.UR)[:2])


def width(c) -> float:
    """Of a mark, as it stands."""
    p = next(m for m in c.submobjects if hasattr(m, "centres")).points[:16]
    return float(np.ptp(p[:, 0]))


def nearest(p) -> float:
    d = np.linalg.norm(p[:, None] - p[None], axis=2)
    return float(d[~np.eye(len(p), dtype=bool)].min())


# -- counts and places -------------------------------------------------------------------------
@pytest.mark.parametrize("counts", [
    {"a": 7, "b": 13}, COUNTS, {"a": 1, "b": 999}, {"a": {"x": 4, "y": 0}, "b": {"x": 38, "y": 958}},
    {"ill": {"positive": 180, "negative": 20}, "well": {"positive": 3992, "negative": 95808}}])
def test_as_many_marks_as_people_one_size_and_all_in_the_place(counts):
    c = crowd(counts)
    c.split()
    at = c.marks()
    assert len(at) == c.count() == sum(v if isinstance(v, int) else sum(v.values()) for v in counts.values())
    assert len(np.unique(np.round(at, 4), axis=0)) == len(at)
    assert inside(at, FIELD, reach=width(c) / 2)
    assert len({round(float(np.ptp(m.points[:16, 0])), 6) for m in c.submobjects if hasattr(m, "centres")}) == 1


def test_counts_that_come_out_even_are_whole_columns_and_whole_rows():
    c = crowd({"ill": {"positive": 90, "negative": 10}, "well": {"positive": 90, "negative": 810}})
    xs = {name: set(np.round(c.marks(name)[:, 0], 6)) for name in ("ill", "well")}
    assert not xs["ill"] & xs["well"]
    ys = {name: set(np.round(c.marks("well", name)[:, 1], 6)) for name in ("positive", "negative")}
    assert not ys["positive"] & ys["negative"]


def test_a_crowd_is_drawn_with_a_path_a_group_and_not_an_object_a_mark():
    assert len(crowd({"ill": 200, "well": 99_800}).submobjects) == 2


def test_marks_too_close_to_be_seen_are_refused_with_the_count_that_fits():
    small = P.Area(0, 0, 2, 1, "corner")
    with pytest.raises(ValueError, match="100,000 marks") as refused:
        crowd({"a": 100_000}, within=small)
    fit = int(re.search(r"about ([\d,]+) can", str(refused.value))[1].replace(",", ""))
    assert len(crowd({"a": fit}, within=small).marks()) == fit
    with pytest.raises(ValueError):
        crowd({"a": int(fit * 1.3)}, within=small)
    share = int(re.search(r"stand for ([\d,]+) people", str(refused.value))[1].replace(",", ""))
    crowd({"a": 100_000 // share}, within=small)


def test_a_fine_crowd_stands_on_the_pixels_of_a_1080p_frame():
    c = crowd({"a": 200, "b": 99_800})
    a, side = c._score.drawn().arrangement, width(c)
    assert a.fine and a.spacing / layout.PIXEL >= LEAST
    corner = (c.marks()[:, :2] - side / 2) / layout.PIXEL
    assert np.allclose(corner, np.round(corner), atol=1e-6)


def test_two_crowds_can_be_given_one_size_of_mark():
    a, b = crowd({"a": 10}, spacing=.2), crowd({"a": 300}, spacing=.2)
    assert width(a) == pytest.approx(width(b)) and nearest(b.marks()) == pytest.approx(.2)
    with pytest.raises(ValueError, match="do not fit") as refused:
        crowd({"a": 5000}, spacing=.2)
    crowd({"a": 5000}, spacing=float(re.search(r"spacing=([\d.]+) does", str(refused.value))[1]))


@pytest.mark.parametrize("counts, said", [
    ({"ill": .5}, "whole number of marks"), ({"ill": -1}, "whole number"), ({"ill": True}, "whole number"),
    ({}, "no group"), ({"ill": {}}, "empty dict"), ({"ill": 0}, "every count is 0"),
    ({"a": {"b": 1}, "b": 2}, "two levels")])
def test_counts_that_are_none_are_refused(counts, said):
    with pytest.raises(ValueError, match=said):
        crowd(counts)


def test_a_place_must_be_given():
    with pytest.raises(TypeError, match="where the marks go"):
        P.Crowd(COUNTS)
    with pytest.raises(TypeError, match="area of the frame"):
        P.Crowd(COUNTS, within=(3, 4))


# -- names -------------------------------------------------------------------------------------
def test_a_name_is_a_group_wherever_it_is():
    c = crowd()
    assert (c.count("ill"), c.count("positive"), c.count("ill", "positive"), c.count("ill", "well")) == (10, 108, 9, 1000)
    assert c["ill", "positive"] is c.submobjects[0] and c["ill"] is c["ill"]
    assert len(c.marks("positive")) == 108


def test_a_box_is_that_of_the_marks_as_drawn():
    c = crowd()
    at, half = c.marks("ill")[:, :2], width(c) / 2
    assert np.allclose(box(c["ill"]), [*(at.min(axis=0) - half), *(at.max(axis=0) + half)], atol=1e-6)


def test_a_name_no_group_has_is_refused_with_those_there_are():
    with pytest.raises(LookupError, match="'ill', 'positive', 'negative', 'well'"):
        crowd()["sick"]
    with pytest.raises(LookupError, match="together"):
        crowd({"a": {"x": 1}, "b": {"y": 2}})["a", "y"]


def test_a_group_with_nobody_in_it_still_has_a_place_for_its_label():
    c = crowd({"ill": {"positive": 10, "negative": 0}, "well": {"positive": 99, "negative": 891}})
    c.split()
    c.split("ill")
    at, low = c["ill", "negative"].get_center(), c.marks("ill", "positive")
    assert c.count("ill", "negative") == 0 and len(c.marks("ill", "negative")) == 0
    assert np.linalg.norm(low[:, :2] - at[:2], axis=1).min() < 1.


# -- actions -----------------------------------------------------------------------------------
def test_setting_groups_apart_leaves_no_group_over_or_beside_another():
    scene, c = P.Scene(), crowd({"ill": {"positive": 7, "negative": 4}, "well": {"positive": 101, "negative": 888}})
    before = c.marks("well", "positive")
    scene.play(c.split())
    assert box(c["ill"])[2] < box(c["well"])[0]
    scene.play(c.split("ill", "well"))
    for who in ("ill", "well"):
        assert box(c[who, "negative"])[3] < box(c[who, "positive"])[1]
    moved = c.marks("well", "positive") - before
    assert np.allclose(moved, moved[0], atol=1e-6)


def test_a_mark_is_one_person_all_film_long():
    scene, c = P.Scene(), crowd()
    held = list(c.submobjects)
    scene.play(c.split())
    scene.play(c.gather("positive", within=FIELD))
    assert all(a is b for a, b in zip(held, c.submobjects))
    assert len(c.marks("positive")) == 108
    assert not np.allclose(c.marks("ill", "positive")[0], c.marks("ill", "positive")[1])


def test_a_read_after_a_gathering_is_where_the_target_said():
    scene, c = P.Scene(), crowd()
    scene.play(c.split())
    going = c.gather("positive", within=P.Area(-3, -1, 3, 1, "small"))
    there = {who: box(going.target[who]) for who in ("ill", "well")}
    scene.play(going)
    for who, at in there.items():
        assert np.allclose(box(c[who, "positive"]), at, atol=1e-6)
    assert inside(c.marks("positive"), P.Area(-3, -1, 3, 1))
    assert there["ill"][2] < there["well"][0]


def test_those_who_left_are_not_there_to_go_on():
    c = crowd()
    c.gather("positive", within=FIELD)
    with pytest.raises(ValueError, match="left with an earlier gathering"):
        c.gather("negative", within=FIELD)
    with pytest.raises(ValueError, match="nobody"):
        crowd({"a": 0, "b": 4}).gather("a", within=FIELD)


def test_the_rest_stays_in_sight_unless_someone_has_to_pass_it():
    low, high = P.Area(-6.5, -3.8, 6.5, 0, "low"), P.Area(-3, 1, 3, 3.5, "high")
    c = crowd({"a": {"x": 20, "y": 80}, "b": {"x": 20, "y": 80}}, within=low)
    c.split("a", "b")
    assert len(c.gather("x", within=high, rest="stay").items) == 1  # the upper ones, up: nothing in the way
    c = crowd({"a": {"x": 20, "y": 80}, "b": {"x": 20, "y": 80}}, within=low)
    assert len(c.gather("y", within=high, rest="stay").items) == 3  # the lower ones go through the upper
    with pytest.raises(ValueError, match="is on 'a x'"):
        crowd({"a": {"x": 20, "y": 80}, "b": {"x": 20, "y": 80}}, within=low).gather("y", within=low, rest="stay")


def test_a_whole_gathering_takes_the_time_it_is_given():
    c = crowd()
    move = c.gather("positive", within=FIELD, run_time=3.)
    assert isinstance(move, Gathering)
    fade, go = move.items
    assert fade.run_time + go.items[0].run_time == pytest.approx(3.)


def test_a_group_without_parts_cannot_be_split():
    with pytest.raises(ValueError, match="has no parts"):
        crowd({"ill": 10, "well": 990}).split("ill")


def test_a_copy_goes_its_own_way():
    c = crowd()
    d = c.copy()
    d.gather("positive", within=P.Area(0, 0, 2, 2))
    assert np.allclose(c.gather("positive", within=FIELD).target.marks(), crowd().gather("positive", within=FIELD).target.marks())
    assert d["ill"] is not c["ill"] and copy.deepcopy(c).count() == 1000


def after(*actions):
    """The scene once `actions`, functions, have been played, each made when the one before has been. Hold
    it: a read after a play is its scene's to answer."""
    scene = P.Scene()
    for make in actions:
        scene.play(make())
    return scene


@pytest.mark.parametrize("names", [("ill",), ("well",), ("ill", "well")])
def test_opening_a_group_does_not_put_its_marks_on_its_neighbours(names):
    c = crowd()  # the ill share a column with the well
    apart = nearest(c.marks())
    scene = after(lambda: c.split(*names))
    assert nearest(c.marks()) >= apart - 1e-6


def test_opening_a_group_inside_a_group_opens_as_far_out_as_a_line_is_shared():
    c = crowd({"a": {"x": {"p": 5, "q": 5}, "y": {"r": 10, "s": 8}}, "b": 30})
    apart = nearest(c.marks())
    scene = after(lambda: c.split("x"))
    assert nearest(c.marks()) >= apart - 1e-6


def test_one_rectangle_again_has_no_group_open_in_it():
    c = crowd({"a": {"x": 7, "y": 6}, "b": {"x": 40, "y": 50}})
    scene = after(lambda: c.split(), lambda: c.split("a", "b"), lambda: c.gather(within=FIELD, apart=False))
    ways = np.unique(np.round(c.marks()[:, :2] / nearest(c.marks()), 3) % 1, axis=0)
    assert len(ways) == 1


def test_a_gathering_leaves_room_for_the_splits_to_come():
    place = P.Area(-6.6, -2.1, 6.6, 2.1)
    c = crowd({"a": {"x": {"p": 176, "q": 4}, "y": 20}, "b": {"x": {"p": 40, "q": 3952}, "y": 600}}, within=place)
    c.gather("x", within=place)
    move = c.split("x")
    assert inside(move.target.marks(), place, reach=width(move.target) / 2)


def turned(c):
    return c.animate.scale(.5).shift(P.RIGHT * 3 + P.UP)


def test_a_split_goes_on_from_where_the_crowd_stands():
    c = crowd()
    scene = after(lambda: turned(c))
    gap = nearest(c.marks())
    step = c.split()
    there = step.target.marks()
    scene.play(step)
    assert np.allclose(c.marks(), there, atol=1e-6) and nearest(c.marks()) >= gap - 1e-6
    scene.play(P.Rotate(c, .5))
    low = {who: c.marks(who) for who in ("ill", "well")}
    step = c.split("well")
    there = step.target.marks()
    scene.play(step)
    assert np.allclose(c.marks(), there, atol=1e-6)
    assert np.allclose(c.marks("ill"), low["ill"], atol=1e-6) and nearest(c.marks()) >= gap - 1e-6


def test_who_stays_is_judged_where_it_stands():
    low, high = P.Area(-6.5, -3.8, 6.5, 0, "low"), P.Area(-6.5, .4, 6.5, 3.8, "high")
    counts = {"a": {"x": 20, "y": 80}, "b": {"x": 20, "y": 80}}
    up = crowd(counts, within=low)
    scene = after(lambda: up.animate.shift(P.UP * 4.1))
    up.gather("x", within=low, rest="stay")  # nobody is left there
    up = crowd(counts, within=low)
    scene = after(lambda: up.animate.shift(P.UP * 4.1))
    with pytest.raises(ValueError, match="which stays"):
        up.gather("x", within=high, rest="stay")


def test_a_size_with_no_area_is_about_where_the_crowd_is():
    c = P.Crowd(COUNTS, width=4, height=2).move_to((3, 1, 0))
    assert np.allclose(c.gather("positive", width=2, height=2).target.get_center(), (3, 1, 0), atol=.05)


@pytest.mark.parametrize("counts", [{"a": 34, "b": 102}, {"a": 7, "b": 129}, {"a": {"x": 5, "y": 29}, "b": 102}])
def test_a_spacing_that_fits_is_taken(counts):
    c = crowd(counts, within=P.Area(-6.5, -2.5, 6.5, 2.5), spacing=.3)
    assert nearest(c.marks()) == pytest.approx(.3)


def test_a_copy_of_who_has_been_gathered_is_drawn_as_they_are():
    c = crowd({"a": 200, "b": 99_800})
    scene = after(lambda: c.gather("a", within=FIELD))
    verbs, points = c.copy()["a"]._lower()
    assert V.CubicTo in verbs and V.LineTo not in verbs
    assert crowd({"a": 200, "b": 99_800})["a"]._lower()[0].tolist().count(V.LineTo) == 800


def test_nobody_stands_among_those_who_came():
    low, high = P.Area(-6.5, -3.8, 6.5, 0, "low"), P.Area(-3, 1, 3, 3.5, "high")
    c = crowd({"ill": {"positive": 0, "negative": 10}, "well": {"positive": 99, "negative": 891}}, within=low)
    scene = after(lambda: c.split(), lambda: c.split("ill", "well"), lambda: c.gather("positive", within=high, rest="stay"))
    at = c["ill", "positive"].get_center()
    assert at[1] > 1 and np.linalg.norm(c.marks("positive") - at, axis=1).min() < 1.


def test_groups_of_two_levels_are_opened_together():
    c = crowd({"a": {"u": 10, "v": 20}, "b": {"x": {"p": 30, "q": 40}, "y": 20}})
    scene = after(lambda: c.split("a", "x"))
    assert box(c["p"])[2] < box(c["q"])[0] or box(c["q"])[3] < box(c["p"])[1]
    with pytest.raises(LookupError, match="no group has that name"):
        c.split("a", "z")


# -- in a built package ------------------------------------------------------------------------
RED = 64  # the steps of red that tell the groups apart


def number(v) -> float:
    return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0]


def drawn(snapshot, members) -> list:
    """The middles of the marks a frame draws, a group each, in the order of the members' red."""
    out = []
    for d in snapshot["overlay"]["steps"][0]["draws"]:
        if number(d["opacity"]) < .5 or number(d["paint"]["value"]["color"]["w"]) == 0:
            continue
        color, geometry = d["paint"]["value"]["color"], d["geometry"]
        red = number(color["x"])
        if geometry["type"] == "InlinePath":
            verbs, points = geometry["value"]["verbs"], geometry["value"]["points"]
            p = np.array([[number(q["x"]), number(q["y"])] for q in points])
        else:  # a path no action has reshaped, as the member holds it
            m = members[round(red * RED)]
            verbs, p = m.node.verbs, m.node.points.reshape(-1, 2)
        each = 13 if V.CubicTo in list(verbs) else 5
        p = p.reshape(-1, each, 2)
        a = np.array([number(v) for v in d["transform"]["m"]])
        middle = (p[:, 0] + p[:, each // 2]) / 2
        out.append((red, middle @ np.array([a[:2], a[2:4]]) + a[4:]))
    return [at for _, at in sorted(out, key=lambda o: o[0])]


def some_counts(rng, depth=1):
    def group(d):
        if d < 3 and rng.random() < .55:
            return {f"{'abc'[d]}{k}": group(d + 1) for k in range(rng.randrange(1, 4))}
        return rng.choice((0, 1, 2, 5, 9, 17, 40, 63, rng.randrange(120)))

    return {f"g{k}": group(depth) for k in range(rng.randrange(1, 4))}


PLACES = P.Area(-6.8, -3.8, 6.8, 3.8), P.Area(-6.8, -3.8, -.3, 3.8), P.Area(.3, -3.8, 6.8, 3.8), P.Area(-6, .2, 6, 3.8), \
    P.Area(-6, -3.8, 6, -.2)


def some_action(rng, c, names, moves):
    """An action on the crowd, or None for one it refuses with a reason."""
    kind = rng.random()
    if moves and kind < .25:
        return rng.choice((lambda: c.animate.shift((rng.uniform(-2, 2), rng.uniform(-1, 1), 0)),
                           lambda: c.animate.scale(rng.uniform(.5, 1.3)),
                           lambda: P.Rotate(c, rng.uniform(-3.1, 3.1))))()
    some = rng.sample(names, rng.randrange(0, min(4, len(names) + 1)))
    try:
        if kind < .65:
            return c.split(*some)
        place = {"within": rng.choice(PLACES)} if rng.random() < .8 else {"width": 5, "height": 3}
        return c.gather(*some, **place, rest=rng.choice(("leave", "stay")), apart=rng.random() < .7)
    except (ValueError, LookupError):
        return None


@pytest.mark.parametrize("seed", range(320))
def test_the_promise(pld_ir_build, seed):
    """Whatever the counts, and whatever is split, gathered and moved in whatever order: as many marks as
    people, none nearer to another than its crowd's spacing at rest, and one place for each person in a
    read, in the target of the action that brought them there, and in the picture."""
    rng = random.Random(seed)
    counts = some_counts(rng)
    if not any(p.count for p in _parts(counts).leaves()):
        counts["g0"] = 12
    if fine := seed % 8 == 0:  # squares of a few pixels
        counts["g9"] = rng.randrange(9_000, 20_000)
    place = {"within": rng.choice(PLACES[:1] if fine else PLACES)} if fine or rng.random() < .7 else {"width": 6, "height": 4}
    c = P.Crowd(counts, **place, direction=rng.choice((P.RIGHT, P.DOWN)), apart=rng.random() < .3)
    for k, m in enumerate(c.submobjects):
        m.set_color(P.rgb_to_color((k / RED, .5, .5)))
    parts, names = c._root.leaves(), list(c._levels)
    scene, tree = P.Scene(fps=10), seed % 3 == 2
    items, rests = [P.FadeIn(c), P.Wait(.4)], []

    def rest():
        picture = c._present()
        assert all(len(s.at) == parts[i].count for i, s in picture.stands.items())
        for (_, a), (_, b) in itertools.combinations_with_replacement(picture.stands.items(), 2):
            gap = min(s.spacing * s.sizes()[0] for s in (a, b)) - 1e-5
            at = np.concatenate([a.at, b.at] if a is not b else [a.at])[:, :2]
            i, j = _near(at, gap)
            assert not ((i < len(a.at)) != (j < len(a.at))).any() if a is not b else not len(i)
        return [picture.stands[i].at[:, :2] for i in sorted(picture.stands)]

    if not tree:
        for it in items:
            scene.play(it)
    rests.append(rest())
    for _ in range(rng.randrange(1, 5)):
        action = some_action(rng, c, names, not tree)
        if action is None:
            continue
        there = action.target.marks() if hasattr(action, "target") else None
        items += [action, P.Wait(.4)]
        if not tree:
            scene.play(action)
            scene.play(items[-1])
            if there is not None:  # the target of a gathering holds those who came
                here = c._present()
                leaves = here.here if isinstance(action, Gathering) else sorted({*here.here, *here.stands})
                now = [c.submobjects[i].centres() for i in leaves if i in here.stands]
                assert np.allclose(np.concatenate(now), there, atol=1e-5)
        rests.append(rest())
    if tree:
        scene.timeline = P.Sequential(*items)
    built = pld_ir_build(scene)
    assert built.returncode == 0, built.stderr
    at, starts = 0., []
    for it in items:
        if isinstance(it, P.Wait):
            starts.append(at + .2)
        at += {Gathering: 2., P.Wait: .4}.get(type(it), 1.)
    for start, want in zip(starts, rests, strict=True):
        have = drawn(pld_ir_build.snapshot_json(round(start * 10)), c.submobjects)
        assert [len(p) for p in have] == [len(p) for p in want]
        assert [float(np.abs(p - q).max()) for p, q in zip(have, want, strict=True)] == pytest.approx([0] * len(want), abs=2e-5)


# -- the ways of the marks -----------------------------------------------------------------------
def blocks(rng):
    n = rng.randrange(2, 400)
    a, b = rng.randrange(1, n + 1), rng.randrange(1, n + 1)
    k = np.arange(n)
    return (np.column_stack([k % a, -(k // a)]) * .1 + rng.random(), np.column_stack([k // b, -(k % b)]) * .25)


@pytest.mark.parametrize("seed", range(60))
def test_marks_on_their_way_never_touch(seed):
    old, new = blocks(random.Random(seed))
    turn = random.Random(-seed).uniform(-3.1, 3.1) * (seed % 2)
    laid, old = old, old @ np.array([[np.cos(turn), np.sin(turn)], [-np.sin(turn), np.cos(turn)]])
    quarter = round(turn / (np.pi / 2)) * np.pi / 2
    laid = laid @ np.array([[np.cos(quarter), np.sin(quarter)], [-np.sin(quarter), np.cos(quarter)]])
    to = pairs(old, new, (.1, .25), laid)
    assert sorted(to) == list(range(len(old)))
    for a in np.linspace(0, 1, 21):
        width = 2 * RADIUS * ((1 - a) * .1 + a * .25)
        assert nearest((1 - a) * old + a * new[to]) >= width * (.95 if turn else 1)
    assert RADIUS < CLEAR


def test_a_way_is_blocked_by_what_stands_between():
    block = np.array([[x, y] for x in range(3) for y in range(3)], float)
    left, right, over = np.array([[-3., 1.]]), np.array([[6., 1.]]), np.array([[6., 9.]])
    assert meets(left, right, block, .3) and not meets(left, over, block, .3)
    assert meets(block[:1], block[:1], block, .3) and not meets(left, left, block, .3)


def test_gaps_are_kept_for_every_split_there_may_be():
    rng = random.Random(4)
    for _ in range(40):
        counts = {f"g{i}": {f"p{j}": rng.randrange(1, 60) for j in range(rng.randrange(1, 4))}
                  for i in range(rng.randrange(1, 4))}
        c = crowd(counts)
        c.split()
        assert inside(c.split(*counts).target.marks(), FIELD)
        assert _parts(counts).count == c.count()


@needs_daemon
def test_a_crowd_in_a_layout_is_one_item_and_leaves_its_slot_for_a_place_of_the_frame(measured):  # noqa: F811
    scene, c = P.Scene(), P.Crowd(COUNTS, width=5, height=3)
    head = P.Text("People")
    P.Flex(head, c, direction="column", gap=.4)
    slot = box(c)
    assert slot[2] - slot[0] > 3 and slot[3] < box(head)[1]
    step = c.split()
    there = step.target.marks()
    scene.play(step)
    assert np.allclose(c.marks(), there, atol=1e-6)
    beside = c.gather("ill", width=2, height=2).target
    assert np.allclose(beside.get_center(), c.get_center(), atol=.05)
    c = c.copy()
    scene.play(P.FadeIn(c), run_time=0)
    scene.play(c.gather("positive", within=P.Area(-3, -1, 3, 1)))
    assert np.allclose(c["positive"].get_center(), 0, atol=1e-6)
    scene.play(c["positive"].animate.shift(P.UP))
    assert np.allclose(c["positive"].get_center(), P.UP, atol=1e-6)
    assert np.allclose(c.marks("ill", "positive"), c["ill", "positive"].centres())


@needs_daemon
@pytest.mark.parametrize("data", ["usual", "rare"])
def test_one_script_plays_a_thousand_people_and_a_hundred_thousand(measured, data):  # noqa: F811
    example = runpy.run_path(str(ROOT / "examples" / "positive_test" / "scene.py"), run_name="example")
    assert example["build"](*example["DATA"][data]).to_wire()
