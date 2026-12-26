"""`Flow` at a line of the script: what it reads of its line, what it answers, and what an edit or a copy made there does."""

from __future__ import annotations

import copy

import numpy as np
import pytest

import palladion as P
from palladion.flow.tests.test_flow import ball, each, line, refused, scene, speeds

X = P.expr
DOT = lambda: P.Dot(radius=.1)  # noqa: E731
KINDS = {"a drawing": DOT, "a solid": ball}


def ends(wire) -> list:
    return [list(wire.live.at(share=k).place) for k in (0, 1)]


def on_line(got: dict) -> np.ndarray:
    """Where the straight line between `ends` is at the share of each thing, at each frame."""
    a, b = got["ends"][:, :1], got["ends"][:, 1:]
    return a + (b - a) * got["share"][..., None]


EDITS = {
    "scale": lambda g: g.scale(1.5), "rotate": lambda g: g.rotate(.5), "to_edge": lambda g: g.to_edge(P.DOWN), "move_to": lambda g: g.move_to(P.UP),
    "next_to": lambda g: g.next_to(P.RIGHT, P.UP), "shift": lambda g: g.shift(P.UP), "a chain": lambda g: g.scale(.5).rotate(1).to_edge(P.LEFT),
}


@pytest.mark.parametrize("after", ["a wait", "a play"])
@pytest.mark.parametrize("thing", KINDS.values(), ids=KINDS.keys())
@pytest.mark.parametrize("edit", EDITS.values(), ids=EDITS.keys())
def test_a_group_of_a_line_and_what_flows_on_it_is_edited_at_any_line(edit, thing, after, film) -> None:
    wire = line().shift(P.LEFT * 2)
    f = P.Flow(thing(), along=wire, count=4, speed=1.5)
    g, s = P.Group(wire, f), P.Scene()
    s.add(g)
    s.wait(.2) if after == "a wait" else s.play(g.animate.shift(P.LEFT).scale(.8), run_time=.2)
    edit(g)
    said, its = wire.get_center(), f.get_center()
    s.wait(.2)
    s.play(g.animate.scale(1.2), f.animate.set(speed=.5), run_time=.2)
    edit(g)  # and once the speed has changed
    last = wire.get_center()
    s.wait(.1)
    got = film(s, **each(f), ends=ends(wire), middle=list(wire.live.get_center()))
    assert got["scene"] == pytest.approx(on_line(got), abs=1e-6)
    assert np.asarray(said, float) == pytest.approx(got["middle"][20], abs=1e-6) and np.asarray(its, float) == pytest.approx(said, abs=1e-6)
    assert np.asarray(last, float) == pytest.approx(got["middle"][-1], abs=1e-6)


def test_what_flows_is_sized_by_itself_at_any_line(film) -> None:
    wire = line()
    f = P.Flow(DOT(), along=wire, count=4, grow=0)
    s = scene(wire, f, wait=0)
    s.play(f.animate.set(speed=2), run_time=.2)
    f.scale(2)
    s.wait(.2)
    got = film(s, **each(f), ends=ends(wire), room=list(f.live.get_corner(P.UR) - f.live.get_corner(P.DL)))
    assert got["scene"] == pytest.approx(on_line(got), abs=1e-6)
    assert got["room"][0] == pytest.approx([6.2, .2, 0]) and got["room"][-1] == pytest.approx([6.4, .4, 0])


def test_in_a_layer_an_edit_finds_the_whole_of_it(film) -> None:
    wire = line()
    f = P.Flow(DOT(), along=wire, count=4, speed=1.5, full=False, offset=.7)
    layer, s = P.Layer(P.Group(wire, f)), P.Scene()
    s.add(layer)
    s.wait(.5)
    s.play(f.animate.set(speed=.5), run_time=.2)
    layer.scale(.5).to_edge(P.DOWN)
    said = wire.get_center()
    s.wait(.2)
    got = film(s, **each(f), ends=ends(wire))
    assert np.asarray(said, float) == pytest.approx(got["ends"][-1].mean(0), abs=1e-6)
    assert got["scene"][-1] - [0, .35, 0] == pytest.approx(on_line(got)[-1], abs=1e-6)
    assert np.linalg.norm(got["ends"][-1, 1] - got["ends"][-1, 0]) == pytest.approx(3)


# -- what it answers ---------------------------------------------------------------------------------------------------------------
READS = {
    "after an edit of the line": (lambda w, f, s: w.shift(P.UP * 2), (0, 2)),
    "after a play that moves it": (lambda w, f, s: (s.add(w, f), s.play(w.animate.shift(P.UP * 2))), (0, 2)),
    "after a wait and an edit": (lambda w, f, s: (s.add(w, f), s.wait(), w.shift(P.UP * 2)), (0, 2)),
    "after an edit of both": (lambda w, f, s: P.Group(w, f).shift(P.UP * 2).move_to(P.RIGHT), (1, 0)),
    "sized and at the edge": (lambda w, f, s: P.Group(w, f).scale(.5).to_edge(P.DOWN), (0, -3.45)),
}


@pytest.mark.parametrize("change, middle", READS.values(), ids=READS.keys())
@pytest.mark.parametrize("thing", KINDS.values(), ids=KINDS.keys())
def test_it_is_where_its_line_is(thing, change, middle) -> None:
    w, s = line(), P.Scene()
    f = P.Flow(thing(), along=w, count=4)
    change(w, f, s)
    for m in (w, f, P.Group(w, f)):
        assert np.asarray(m.get_center(), float)[:2] == pytest.approx(middle, abs=1e-6), m
    around, beside = P.SurroundingRectangle(f, buff=0), P.Dot().next_to(f, P.UP, buff=0)
    assert np.asarray(around.get_center(), float)[:2] == pytest.approx(middle) and float(beside.get_bottom()[1]) == pytest.approx(float(f.get_top()[1]))
    assert float(f.width) == pytest.approx(float(w.width) + (.1 if "sized" in str(middle) or middle[1] < -3 else .2))


def test_a_turned_line_is_read_by_what_it_covers() -> None:
    ring = P.Circle(2)
    f = P.Flow(DOT(), along=ring, count=4)
    P.Group(ring, f).rotate(.7)
    s = scene(ring, f)
    s.play(P.Group(ring, f).animate.rotate(.5).shift(P.UP))
    assert float(f.width) == pytest.approx(4.2, abs=1e-3) and np.asarray(f.get_center(), float) == pytest.approx([0, 1, 0], abs=1e-3)


def test_a_label_beside_what_flows_stands_still_and_goes_with_the_line(film) -> None:
    wire = line()
    f = P.Flow(DOT(), along=wire, count=3)
    label = P.Square(.2)
    label.always.next_to(f, P.UP, buff=.1)
    s = scene(wire, f, label, wait=.3)
    s.play(wire.animate.shift(P.DOWN), run_time=.3)
    got = film(s, label=list(label.live.get_bottom()))["label"]
    assert got[:18] == pytest.approx(np.tile([0, .2, 0], (18, 1)), abs=1e-6) and got[-1] == pytest.approx([0, -.8, 0], abs=1e-6)


def test_where_the_line_stands_is_not_known_and_that_is_said() -> None:
    wire = line()
    f = P.Flow(DOT(), along=wire, count=4)
    s = scene(wire, f)
    s.play(wire.animate(rate_func=lambda t: t / 2).scale(2))
    with pytest.raises(P.ir.diagnostics.DiagnosticError, match="PLAY_READ_UNKNOWN"):
        f.get_center()
    with pytest.raises(P.ir.diagnostics.DiagnosticError, match="PLAY_READ_UNKNOWN"):
        P.Flow(DOT(), along=wire, gap=1)
    assert len(P.Flow(DOT(), along=wire, count=4)) == 4  # which asks nothing of how long it is


# -- a line as it stands -----------------------------------------------------------------------------------------------------------
def test_along_a_line_that_a_play_has_sized_they_go_as_along_one_so_long(film) -> None:
    wire = line()
    s = scene(wire, wait=0)
    s.play(wire.animate.scale(2).shift(P.UP), run_time=.5)
    f, at = P.Flow(ball(), along=wire, gap=2, speed=1.5), P.Flow(ball(), along=wire, at=[0, 5.], speed=1.5)
    slow = P.Flow(ball(), along=wire, count=3, speed=lambda c: 1 + (c.place[0] + 6) / 12)
    assert len(f) == 7
    with refused("at=13: the Line is 12 long"):
        P.Flow(ball(), along=wire, at=[13.])
    s.add(f, at, slow)
    s.wait(1)
    got = film(s, **each(f), at=each(at, "distance")["distance"], slow=each(slow, "distance")["distance"], there=each(slow, "in the scene")["scene"])
    assert np.nanmedian(speeds(got)[31:]) == pytest.approx(1.5, abs=1e-6)
    assert np.diff(np.sort(got["distance"][60][got["shown"][60] > .5])) == pytest.approx(2)
    assert got["at"][30] == pytest.approx([0, 5], abs=1e-6) and got["at"][-1] == pytest.approx([1.5, 6.5], abs=1e-6)
    goes, v = np.diff(got["slow"][40:60], axis=0) * 60, 1 + (got["there"][40:60, :, 0] + 6) / 12
    assert goes[(goes > 0)] == pytest.approx(((v[1:] + v[:-1]) / 2)[goes > 0], abs=1e-3)


def test_a_width_by_place_goes_by_where_the_line_is_as_it_is_made(film) -> None:
    wire = line(-4, 4)
    s = scene(wire, wait=0)
    s.play(wire.animate.shift(P.RIGHT * 3), run_time=.2)
    f = P.Flow(P.Dot(radius=.05), along=wire, count=60, width=lambda c: .4 + X.exp(-(c.place[0] - 3)**2))
    s.add(f)
    s.wait(.5)
    got = film(s, **each(f))
    x, y = np.moveaxis(got["scene"][20], 1, 0)[:2]
    assert (np.abs(y) <= .2 + np.exp(-(x - 3)**2) / 2).all() and np.abs(y[np.abs(x - 3) < 1]).max() > .4


@pytest.mark.parametrize("follows", [False, True], ids=["of numbers", "that follows a value"])
def test_a_vessel_moved_with_what_flows_in_it_keeps_its_width(follows, film) -> None:
    k = P.ValueTracker(1.)
    bulge = k.value if follows else 1.0
    wire = line(-4, 4)
    f = P.Flow(P.Dot(radius=.05), along=wire, count=60, width=lambda c: .4 + bulge * X.exp(-c.place[0]**2))
    g = P.Group(wire, f).shift(P.RIGHT)
    s = scene(k, g, wait=0)
    s.play(g.animate.shift(P.RIGHT * 2).scale(.5), run_time=.2)
    s.wait(.2)
    got = film(s, **each(f))
    for frame, x0, by in ((0, 1, 1), (-1, 3, .5)):
        x, y = np.moveaxis(got["scene"][frame], 1, 0)[:2]
        x = (x - x0) / by
        assert (np.abs(y) / by <= (.4 + np.exp(-x**2)) / 2).all() and np.abs(y[np.abs(x) < 1]).max() > .4 * by


def test_a_flow_along_a_line_between_two_things_begins_where_they_are(film) -> None:
    a, b = P.Dot(P.LEFT * 2), P.Dot(P.RIGHT * 2)
    wire = P.Line(a.live.get_center(), b.live.get_center())
    s = scene(a, b, wire, wait=0)
    s.play(b.animate.shift(P.RIGHT * 4), run_time=.2)
    f = P.Flow(ball(), along=wire, gap=2, speed=1.5)
    assert len(f) == 5 and np.asarray(f.get_center(), float) == pytest.approx([2, 0, 0])
    s.add(f)
    s.wait(.5)
    got = film(s, **each(f))
    assert np.nanmedian(speeds(got)[14:]) == pytest.approx(1.5, abs=1e-4)


# -- a copy --------------------------------------------------------------------------------------------------------------------------
def steady(w, f, s):
    s.wait(.7)


def stopped(w, f, s):
    s.wait(.3)
    s.play(f.animate.set(speed=0), run_time=.3)
    s.wait(.3)


def sized(w, f, s):
    s.play(P.Group(w, f).animate.scale(.5), run_time=.4)
    s.wait(.3)


def shut(w, f, s):
    s.wait(.3)
    f.stop()
    s.wait(1.5)


def shut_and_opened(w, f, s):
    shut(w, f, s)
    f.start()
    s.wait(1)


@pytest.mark.parametrize("before", [steady, stopped, sized, shut, shut_and_opened])
@pytest.mark.parametrize("full", [True, False], ids=["full", "none at first"])
@pytest.mark.parametrize("how", [lambda g: g.copy(), copy.deepcopy, lambda g: P.Group(g[0], g[1].copy())], ids=["copy", "deepcopy", "along the same"])
def test_a_copy_goes_on_from_where_the_original_was(how, before, full, film) -> None:
    w = line()
    f = P.Flow(ball(), along=w, count=6, speed=2, full=full)
    g, s = P.Group(w, f), P.Scene()
    s.add(g)
    before(w, f, s)
    twin = how(g)
    s.add(twin)
    s.wait(.5)
    s.play(twin[1].animate.set(speed=1), run_time=.2)
    s.wait(.3)
    got = film(s, a=each(f, "in the scene")["scene"], b=each(twin[1], "in the scene")["scene"], **{
        k: [x * y for x, y in zip(*each(m, "shown", "size").values(), strict=True)] for k, m in (("seen", f), ("too", twin[1]))})
    since = {steady: 42, stopped: 54, sized: 42, shut: 108, shut_and_opened: 168}[before]
    until = since + 31
    assert got["too"][since:until] == pytest.approx(got["seen"][since:until], abs=1e-6)
    there = got["seen"][since:until] > .01
    assert there.any() or before is shut
    assert got["b"][since:until][there] == pytest.approx(got["a"][since:until][there], abs=1e-6)
    jumps = np.linalg.norm(np.diff(got["b"][since:], axis=0), axis=2)[(got["too"][since:-1] > .01) & (got["too"][since + 1:] > .01)]
    assert not jumps.size or jumps.max() < 2.1 / 60


def test_a_copy_of_a_copy_and_one_with_a_speed_of_its_own(film) -> None:
    w = line()
    f = P.Flow(ball(), along=w, count=6, speed=2)
    s = scene(w, f, wait=.5)
    one = f.copy()
    one.speed = 1
    s.add(one)
    s.wait(.5)
    two = one.copy()
    two.speed = -1
    s.add(two)
    s.wait(.5)
    got = film(s, **{n: each(x, "share")["share"][0] for n, x in dict(f=f, one=one, two=two).items()})
    t = np.arange(len(got["f"])) / 60
    gone = {"f": 2 * t, "one": np.where(t < .5, 2 * t, 1 + (t - .5)), "two": np.where(t < 1, np.where(t < .5, 2 * t, 1 + (t - .5)), 1.5 - (t - 1))}
    period = f._course.placed.period[0]
    for name, since in (("f", 0), ("one", 30), ("two", 60)):
        assert got[name][since:] * 6 == pytest.approx(np.mod(gone[name], period)[since:], abs=1e-6), name


def test_a_cross_fade_with_a_copy_shows_no_jump(film) -> None:
    w = line()
    f = P.Flow(DOT(), along=w, count=6, speed=2)
    g = P.Group(w, f)
    s = scene(g, wait=0)
    s.play(f.animate.set(speed=.5), run_time=.3)
    twin = g.copy().shift(P.UP)
    s.play(P.FadeTransform(g, twin), run_time=.5)
    s.wait(.2)
    got = film(s, a=each(f, "share")["share"], b=each(twin[1], "share")["share"])
    assert got["b"][18:] == pytest.approx(got["a"][18:], abs=1e-6)
