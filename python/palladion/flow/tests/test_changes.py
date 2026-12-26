"""`Flow` along a line that grows from nothing or shrinks to it, in a group that is sized or mirrored, and along one whose shape changes."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.flow.tests.test_at_the_line import DOT, KINDS, ends, on_line
from palladion.flow.tests.test_flow import ball, each, line, refused, scene, speeds

X = P.expr


# -- as large as nothing --------------------------------------------------------------------------------------------------------------
def meet(w, f, s):
    s.play(w.a.animate.move_to(P.ORIGIN), w.b.animate.move_to(P.ORIGIN), run_time=.3)
    s.play(w.b.animate.move_to(P.RIGHT * 3), run_time=.3)


VANISH = {
    "ShrinkToCenter of the line": lambda w, f, s: s.play(P.ShrinkToCenter(w), run_time=.3),
    "ShrinkToCenter of both": lambda w, f, s: s.play(P.ShrinkToCenter(P.Group(w, f)), run_time=.3),
    "sized to nothing and back": lambda w, f, s: (s.play(P.Group(w, f).animate.scale(1e-9), run_time=.3), s.play(P.Group(w, f).animate.scale(1e9), run_time=.3)),
    "sized to nothing at all": lambda w, f, s: s.play(P.Group(w, f).animate.scale(0), run_time=.3),
    "GrowFromCenter of both": lambda w, f, s: s.play(P.GrowFromCenter(P.Group(w, f)), run_time=.3),
    "between two that meet": meet,
}


@pytest.mark.parametrize("thing", KINDS.values(), ids=KINDS.keys())
@pytest.mark.parametrize("play", VANISH.values(), ids=VANISH.keys())
def test_a_line_that_is_nothing_for_a_moment_carries_them_calmly(play, thing, film) -> None:
    s, wire = P.Scene(), line()
    if play is meet:
        a, b = P.Dot(P.LEFT * 3), P.Dot(P.RIGHT * 3)
        wire = P.Line(a.live.get_center(), b.live.get_center())
        wire.a, wire.b = a, b
        s.add(a, b)
    f = P.Flow(thing(), along=wire, count=6, speed=1.5, width=.4)
    if play is not VANISH["GrowFromCenter of both"]:
        s.add(wire, f)
        s.wait(.1)
    play(wire, f, s)
    s.wait(.2)
    got = film(s, **each(f, "in the scene", "share", "shown", "turn"))
    assert all(np.isfinite(v).all() for v in got.values())
    goes = np.diff(got["share"], axis=0)
    goes = np.abs(goes[np.abs(goes) < .5])
    assert goes.max() < 1.5 / 6 / 60 * 4.01  # never faster along it than on one a quarter as long


def test_a_line_sized_a_little_keeps_the_speed_said(film) -> None:
    wire = line()
    f = P.Flow(ball(), along=wire, count=6, speed=1.5)
    s = scene(wire, f, wait=0)
    s.play(wire.animate.scale(.3), run_time=.2)
    s.wait(.3)
    assert np.nanmedian(speeds(film(s, **each(f)))[13:]) == pytest.approx(1.5, abs=1e-6)


# -- the scale of its group ------------------------------------------------------------------------------------------------------------
@pytest.mark.parametrize("thing", KINDS.values(), ids=KINDS.keys())
@pytest.mark.parametrize("when", ["before the film", "in a play", "at a line"])
def test_lanes_are_as_wide_as_the_group_makes_them(when, thing, film) -> None:
    road = line()
    there, back = (P.Flow(thing(), along=road, count=4, offset=o, grow=0) for o in (.5, -.25))
    alone = P.Flow(thing(), along=road, count=4, offset=.5, grow=0)
    g, s = P.Group(road, there, back), P.Scene()
    if when == "before the film":
        g.scale(2).rotate(.3)
    s.add(g, alone)
    s.wait(.1)
    if when == "in a play":
        s.play(g.animate.scale(2).rotate(.3), run_time=.2)
    if when == "at a line":
        g.scale(2).rotate(.3)
    s.wait(.1)
    got = film(s, **each(there, "in the scene", "share"), ends=ends(road), back=each(back, "in the scene")["scene"], alone=each(alone, "in the scene")["scene"])
    left = np.array([-np.sin(.3), np.cos(.3), 0])
    for v, far in ((got["scene"], 1.0), (got["back"], -.5), (got["alone"], .5)):
        assert ((v - got["ends"][:, :1])[-1] @ left) == pytest.approx(np.full(4, far), abs=1e-6)


def test_cells_stay_in_a_vessel_that_is_made_small(film) -> None:
    middle = P.FunctionGraph(lambda x: .3 * X.sin(x), x_range=(-4, 4))
    f = P.Flow(P.Dot(radius=.05), along=middle, count=80, width=1.2)
    g = P.Group(middle, f)
    s = scene(g, wait=.1)
    s.play(g.animate.scale(.5).shift(P.UP), run_time=.2)
    s.wait(.1)
    y = film(s, **each(f))["scene"][-1]
    away = np.abs(y[:, 1] - 1 - .15 * np.sin(2 * y[:, 0]))
    assert away.max() < .3 and away.max() > .2


def test_a_mirrored_road_has_its_lanes_mirrored(film) -> None:
    road = P.Line(P.LEFT * 3, P.RIGHT * 3 + P.UP)
    f = P.Flow(DOT(), along=road, count=4, offset=.5, grow=0)
    g = P.Group(road, f).stretch(-1, 0)
    got = film(scene(g, wait=.1), **each(f, "in the scene", "share"), ends=ends(road))
    away = (got["scene"] - on_line(got))[-1]
    assert away[:, :2] == pytest.approx(np.tile(.5 * np.array([1, 6]) / 37**.5, (4, 1)), abs=1e-6)  # above it still


# -- another shape ---------------------------------------------------------------------------------------------------------------------
def test_what_flowed_may_be_gone_before_its_line_becomes_something_else(film) -> None:
    wire, ring = line(), P.Circle(2)
    f = P.Flow(ball(), along=wire, count=4)
    s = scene(wire, f, wait=.2)
    s.play(P.FadeOut(f), run_time=.2)
    s.play(P.ReplacementTransform(wire, ring), run_time=.3)
    round_ = P.Flow(ball(), along=ring, count=4)
    s.add(round_)
    s.wait(.2)
    got = film(s, **each(round_))
    assert np.linalg.norm(got["scene"][-1], axis=1) == pytest.approx(2, abs=1e-4)


REFUSED = {
    "while they flow": lambda w, f, s: s.play(P.ReplacementTransform(w, P.Circle(2))),
    "and they come back": lambda w, f, s: (s.remove(f), s.play(P.Transform(w, P.Circle(2))), s.add(f), s.wait(.1)),
    "as it comes to be": lambda w, f, s: (s.remove(f), s.add(o := P.Circle(2)), s.play(P.ReplacementTransform(o, w), P.FadeIn(f))),
}


@pytest.mark.parametrize("play", REFUSED.values(), ids=REFUSED.keys())
def test_a_line_that_becomes_something_else_is_refused_and_a_copy_of_it_carries_them(play, film) -> None:
    wire = line()
    f = P.Flow(ball(), along=wire, count=4)
    s = scene(wire, f, wait=.1)
    play(wire, f, s)
    with refused("Transform.* changes its shape.*line.copy"):
        s.to_wire()
    wire = line()
    f = P.Flow(ball(), along=wire.copy(), count=4)
    s = scene(wire, f, wait=.1)
    play(wire, f, s)
    assert film(s, **each(f))["scene"][..., 1:] == pytest.approx(0)


def test_a_flow_made_after_its_line_became_something_else_is_told_so_there(film) -> None:
    wire, ring = line(), P.Circle(2)
    s = scene(wire, wait=0)
    s.play(P.Transform(wire, ring), run_time=.2)
    with refused("gave the Line another shape.*target"):
        P.Flow(ball(), along=wire, count=4)
    f = P.Flow(ball(), along=ring, count=4)
    s.add(f)
    s.wait(.1)
    assert np.linalg.norm(film(s, **each(f))["scene"][-1], axis=1) == pytest.approx(2, abs=1e-4)


# -- small ones ------------------------------------------------------------------------------------------------------------------------
def test_what_a_speed_by_place_that_is_0_should_be_is_said_and_works(film) -> None:
    k = P.ValueTracker(1.)
    with refused("does not pass.*k.value"):
        P.Flow(ball(), along=line(), count=3, speed=lambda c: c.share)
    f = P.Flow(ball(), along=line(), count=3, speed=lambda c: k.value * (.5 + c.share))
    s = scene(k, f, wait=.1)
    s.play(k.animate.set_value(0), run_time=.1)
    s.wait(.1)
    got = film(s, **each(f))["scene"]
    assert got[-1] == pytest.approx(got[-3])


@pytest.mark.parametrize("stop", ["before it is there", "as it is there", "later"])
def test_stopped_before_they_come_none_leaves(stop, film) -> None:
    wire = line()
    f = P.Flow(ball(), along=wire, count=6, speed=2, full=False)
    s = scene(wire, wait=0)
    if stop == "later":
        s.add(f)
        s.wait(.2)
    if stop == "before it is there":
        f.stop()
        s.wait(.1)
        s.add(f)
    elif stop == "as it is there":
        s.wait(.1)
        s.add(f)
        f.stop()
    else:
        f.stop()
    s.wait(1)
    f.start()
    s.wait(.5)
    got = film(s, **each(f))
    shut = {"before it is there": 6, "as it is there": 6, "later": 12}[stop] + 60
    seen = got["shown"].sum(1)
    assert (seen[1 if stop == "later" else 6:shut] == (stop == "later")).all() and seen[-1] > (stop == "later")


@pytest.mark.parametrize("full", [True, False])
def test_a_stop_changes_nothing_before_it(full, film) -> None:
    runs = []
    for stops in (True, False):
        wire = line()
        f = P.Flow(ball(), along=wire, count=6, speed=2, grow=0, full=full)
        s = scene(wire, f, wait=4)
        if stops:
            f.stop()
        s.wait(.5)
        runs.append(film(s, **each(f))["shown"])
    a, b = runs
    assert (a[:240] == b[:240]).all() and (a[241:] < b[241:]).any()


def test_stop_and_start_after_they_have_turned_round(film) -> None:
    f = P.Flow(ball(), along=line(), count=6, speed=2, grow=0)
    s = scene(f, wait=1)
    f.speed = -2
    s.wait(1.5)
    f.stop()
    s.wait(1)
    f.start()
    s.wait(1)
    got = film(s, **each(f))
    seen, far = got["shown"] > .5, got["distance"]
    print(np.where(seen, far, np.nan)[[150, 151, 160, 180, 210, 211, 240, 270]].round(3))
    assert not seen[151:211][far[151:211] > 6.02 - 2 * (np.arange(151, 211) - 150)[:, None] / 60 * np.ones(6)].any()  # none came in at the end
    held = np.sort(far[150][seen[150]] - 2)
    assert np.sort(far[210][seen[210]]) == pytest.approx(held[held >= 0], abs=1e-6)  # those under way went on
    late = far[-1][seen[-1]]
    assert late.max() > 4.5 and not ((late > 4.02) & (late < 4.0)).any()  # and they come in again, there where they do


# -- a layer's mask -------------------------------------------------------------------------------------------------------------------
def masked(lined: bool):
    wire = P.Line(P.LEFT * 3, P.RIGHT * 3, stroke_width=0)
    f, picture = P.Flow(P.Dot(), along=wire, count=3, speed=1), P.Rectangle(width=8, height=3, fill_opacity=1)
    return wire, picture, P.Layer(picture, *([wire] if lined else []), mask=f)


GOES = {
    "before it is there": lambda s, wire, layer: (layer.shift(P.RIGHT), s.add(layer)),
    "at a line": lambda s, wire, layer: (s.add(layer), s.wait(.1), layer.shift(P.RIGHT)),
    "in a play": lambda s, wire, layer: (s.add(layer), s.play(layer.animate.shift(P.RIGHT), run_time=.1)),
    "as a copy": lambda s, wire, layer: s.add(layer.copy().shift(P.UP)),
}


@pytest.mark.parametrize("goes", GOES.values(), ids=GOES.keys())
def test_a_mask_that_would_stay_behind_its_layer_is_refused(goes) -> None:
    for lined in (True, False):
        s = P.Scene()
        wire, _, layer = masked(lined)
        goes(s, wire, layer)
        if lined:
            s.to_wire()
            continue
        with refused("the mask of a layer that .*without that line.*Put the line into the layer too"):
            s.to_wire()


def test_a_mask_whose_line_goes_as_its_layer_does_is_none_left_behind() -> None:
    s = P.Scene()
    wire, picture, layer = masked(False)
    P.Group(layer, wire).shift(P.RIGHT).scale(.5)
    s.add(wire, layer)
    s.play(P.Group(layer, wire).animate.shift(P.LEFT), run_time=.1)
    s.play(layer.animate.shift(P.LEFT), wire.animate.shift(P.LEFT), run_time=.1)
    P.Group(layer, wire).rotate(1)
    s.play(picture.animate.shift(P.UP), run_time=.1)
    s.to_wire()


@pytest.mark.parametrize("name", ["share", "distance", "place"])
def test_a_column_by_a_name_that_is_taken_is_refused_by_that(name) -> None:
    with refused(f"Flow\\({name}=...\\).*at="):
        P.Flow(ball(), along=line(), count=2, **{name: [0, 1]})
