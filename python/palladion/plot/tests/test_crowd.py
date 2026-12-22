"""A counted crowd: how many marks stand where, that a mark stays one person through every action, and
that a read says what is drawn."""

from __future__ import annotations

import copy
import random
import re
import runpy

import numpy as np
import pytest

import palladion as P
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.plot import _crowd_layout as layout
from palladion.plot._crowd_moves import CLEAR, meets, pairs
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
    assert inside(at, FIELD, reach=c._sizes[0][1] / 2)
    assert len({size for size in c._sizes.values()}) == 1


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
    spacing, side, fine = c._sizes[0]
    assert fine and spacing / layout.PIXEL >= LEAST
    corner = (c.marks()[:, :2] - side / 2) / layout.PIXEL
    assert np.allclose(corner, np.round(corner), atol=1e-6)


def test_two_crowds_can_be_given_one_size_of_mark():
    a, b = crowd({"a": 10}, spacing=.2), crowd({"a": 300}, spacing=.2)
    assert a._sizes == b._sizes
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
    at, half = c.marks("ill")[:, :2], c._sizes[0][1] / 2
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
    with pytest.raises(ValueError, match="covers 'a x'"):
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
    assert c._arrangement.spacing != d._arrangement.spacing and len(c._stands) == 4
    assert d["ill"] is not c["ill"] and copy.deepcopy(c).count() == 1000


# -- in a built package ------------------------------------------------------------------------
def test_the_package_draws_the_marks_where_a_read_has_them(pld_ir_build):
    scene, c = P.Scene(fps=30), crowd(key="people")
    scene.play(P.FadeIn(c))
    scene.play(c["ill"].animate.set_color(P.RED))
    scene.play(c.split())
    scene.play(c.gather("positive", within=P.Area(-3, -1, 3, 1)))
    scene.wait(.2)
    built = pld_ir_build(scene)
    assert built.returncode == 0, built.stderr


# -- the ways of the marks -----------------------------------------------------------------------
def blocks(rng):
    n = rng.randrange(2, 400)
    a, b = rng.randrange(1, n + 1), rng.randrange(1, n + 1)
    k = np.arange(n)
    return (np.column_stack([k % a, -(k // a)]) * .1 + rng.random(), np.column_stack([k // b, -(k % b)]) * .25)


@pytest.mark.parametrize("seed", range(60))
def test_marks_on_their_way_never_touch(seed):
    old, new = blocks(random.Random(seed))
    to = pairs(old, new, (.1, .25))
    assert sorted(to) == list(range(len(old)))
    for a in np.linspace(0, 1, 21):
        width = 2 * RADIUS * ((1 - a) * .1 + a * .25)
        assert nearest((1 - a) * old + a * new[to]) >= width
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
        c.split(*[g for g in counts])
        assert inside(np.concatenate(list(c._stands.values())), FIELD)
        assert _parts(counts).count == c.count()


@needs_daemon
def test_a_crowd_in_a_layout_is_one_item_and_leaves_its_slot_for_a_place_of_the_frame(measured):  # noqa: F811
    scene, c = P.Scene(), P.Crowd(COUNTS, width=5, height=3)
    head = P.Text("People")
    P.Flex(head, c, direction="column", gap=.4)
    slot = box(c)
    assert slot[2] - slot[0] > 3 and slot[3] < box(head)[1]
    scene.play(c.split())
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
