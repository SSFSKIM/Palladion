"""What a script reads of a number that follows a value, after plays: its box at the value the plays
left there, which is where the package draws it when the next play starts."""

from __future__ import annotations

import random

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion import expr as X
from palladion.expr import time
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.mobject.plain_reads import PlainReadWarning
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def box(m) -> np.ndarray:
    return np.array([*m.get_corner(P.DL)[:2], *m.get_corner(P.UR)[:2]], dtype=float)


def started(*mobs, fps=10):
    s = P.Scene(fps=fps)
    s.add(*mobs)
    return s


def number(v, **more):
    return P.DecimalNumber(v.value if isinstance(v, P.ValueTracker) else v, **more)


def width_at(x, **more) -> float:
    return float(P.DecimalNumber(x, **more).width)


# -- a value the plays left known ------------------------------------------------------------

READS = {
    "alone": (lambda n: n, 0.),
    "in a group": (lambda n: P.VGroup(n), 0.),
    "in a selection": (lambda n: P.VGroup(P.Dot(n.base.get_center() + P.DOWN), n)[1:], 0.),
    "surrounded": (lambda n: P.SurroundingRectangle(n, buff=.1), .1),
}


@pytest.mark.parametrize("of, room", READS.values(), ids=list(READS))
@pytest.mark.parametrize("moved", ["no", "with it", "before it", "after it"])
def test_a_read_goes_by_the_value_the_plays_left(of, room, moved) -> None:
    v = P.ValueTracker(0.)
    n = number(v)
    left, wide = float(n.get_left()[0]), width_at(50.)
    s = started(n)
    if moved == "before it":
        s.play(n.animate.shift(P.UP))
    s.play(v.animate.set_value(50), *([n.animate.shift(P.UP)] if moved == "with it" else []))
    if moved == "after it":
        s.play(n.animate.shift(P.UP))
    got = box(of(n))
    np.testing.assert_allclose(got[[0, 2]], [left - room, left + wide + room], atol=1e-5)
    assert got[1] == pytest.approx((0. if moved == "no" else 1.) - float(P.DecimalNumber(50.).height) / 2 - room, abs=.01)
    np.testing.assert_allclose(P.Dot().next_to(n, P.RIGHT, buff=.2).get_left()[0], left + wide + .2, atol=1e-5)


def test_a_number_that_follows_the_time_is_read_at_the_time_of_the_line() -> None:
    clock = number(time())
    s = started(clock)
    left = clock.get_left()[0]
    assert clock.width == pytest.approx(width_at(0.), abs=1e-5)
    s.play(P.Create(P.Square()), run_time=1.5)
    s.wait(9.5)
    s.play(P.Parallel(P.FadeIn(P.Dot()), P.Sequential(P.Wait(.5), P.Wait(2.))), clock.animate.shift(P.RIGHT))
    np.testing.assert_allclose(box(clock)[[0, 2]], [left + 1, left + 1 + width_at(13.5)], atol=1e-5)


def test_a_number_made_after_the_plays_is_placed_by_the_value_it_shows_there() -> None:
    v = P.ValueTracker(0.)
    s = started(v, P.Dot())
    s.play(v.animate.set_value(1234))
    n = number(v).move_to(P.UP)
    np.testing.assert_allclose(n.get_center(), P.UP, atol=1e-9)
    assert n.width == pytest.approx(width_at(1234.), abs=1e-5)
    np.testing.assert_allclose(box(n)[[0, 2]], np.array([-.5, .5]) * width_at(1234.), atol=1e-5)


def test_a_value_that_follows_others() -> None:
    a, b = P.ValueTracker(1.), P.ValueTracker(2.)
    c = P.ValueTracker(a.value * b.value)
    n, unseen = number(X.maximum(c.value, 0) + 100), number(P.ValueTracker(7777.))
    s = started(n)
    s.play(a.animate.set_value(30), n.animate.shift(P.UP))
    s.play(b.animate.set_value(40))
    assert n.width == pytest.approx(width_at(1300.), abs=1e-5)
    assert unseen.width == pytest.approx(width_at(7777.), abs=1e-5)  # of a value no play has named


@pytest.mark.parametrize("beside", [False, True])
def test_a_number_that_shows_the_size_of_the_frame(beside) -> None:
    s, dot = P.Scene(fps=10), P.Dot()
    n = number(s.camera.frame.live.width)
    s.add(n, dot)
    wide = n.width
    s.play(s.camera.frame.animate.scale(12), *([dot.animate.next_to(n, P.RIGHT)] if beside else []))
    assert n.width == pytest.approx(width_at(12 * 128 / 9), abs=1e-5) and n.width > wide + .2
    if beside:
        with pytest.raises(DiagnosticError, match="camera's frame"):
            dot.get_center()


def test_a_number_edited_beside_another_animation_is_read_where_it_ends() -> None:
    v, a, dot = P.ValueTracker(3.), P.Square(), P.Dot()
    n = number(v)
    s = started(n, a, dot)
    s.play(n.animate.next_to(a, P.UP), dot.animate.shift(P.UP))
    np.testing.assert_allclose(n.get_bottom(), a.get_top() + .25 * P.UP, atol=1e-5)
    s.play(n.animate.scale(2), dot.animate.shift(P.UP))
    assert n.width == pytest.approx(2 * width_at(3.), abs=1e-5)


def test_what_goes_by_a_number_another_animation_changes_is_refused() -> None:
    n, dot = P.DecimalNumber(5., value_range=(0, 1000)), P.Dot()
    s = started(n, dot)
    s.play(P.ChangeDecimalToValue(n, 900), dot.animate.next_to(n, P.RIGHT))
    with pytest.raises(DiagnosticError):
        dot.get_center()


def test_what_was_read_before_the_play_does_not_change() -> None:
    v = P.ValueTracker(0.)
    n = number(v)
    s, before = started(n), P.Dot().next_to(n, P.RIGHT)
    at = before.get_center()
    s.play(v.animate.set_value(50))
    np.testing.assert_array_equal(before.get_center(), at)
    np.testing.assert_allclose(box(n.base)[[0, 2]], np.array([-.5, .5]) * width_at(0.), atol=1e-5)


# -- against the package ---------------------------------------------------------------------

def stage(r):
    v = P.ValueTracker(r.choice([0., 7., 123.]))
    value = r.choice([v.value, v.value, v.value * 2 - 30, time(), v.value + time()])
    n = P.DecimalNumber(value, num_decimal_places=r.choice([0, 1, 2]), edge_to_fix=r.choice([P.LEFT, P.RIGHT, P.ORIGIN]),
                        value_range=(-2000, 2000), include_sign=r.random() < .3)  # all that the plays below bring it to
    beside = P.Text("mean")
    whole = r.choice([lambda: P.VGroup(beside, n).arrange(P.RIGHT), lambda: P.VGroup(n, beside).arrange(P.DOWN),
                      lambda: P.Flex(beside, n, gap=.3), lambda: P.VGroup(P.VGroup(n), beside).arrange(P.DOWN)])()
    return v, n, beside, whole


@pytest.mark.parametrize("seed", [*range(24), 211])
def test_what_is_read_after_any_plays_is_where_it_is_drawn(seed, pld_ir, tmp_path) -> None:  # noqa: F811
    r = random.Random(seed)
    v, n, beside, whole = stage(r)
    other = P.Square(.3)
    s = P.Scene(fps=8)
    s.add(whole, other)
    parts = n, beside, other
    for i, m in enumerate(parts):
        for j, side in enumerate((P.UR, P.DL)):
            s.add(P.Dot(key=f"live{i}{j}").move_to(m.live.get_corner(side)))
    said = []
    for _ in range(6):
        t = r.choice([whole, n])
        to, k, x = (r.uniform(-1, 1), r.uniform(-1, 1), 0), r.uniform(.6, 1.5), r.choice([0., 42., -100., 999.])
        r.choice([lambda: s.play(v.animate(run_time=.5).set_value(x)), lambda: s.play(t.animate(run_time=.5).shift(to)),
                  lambda: s.play(t.animate(run_time=.5).shift(to), v.animate(run_time=.5).set_value(x)),
                  lambda: s.play(t.animate(run_time=.5).scale(k)), lambda: s.play(P.Indicate(t, run_time=.5)),
                  lambda: s.play(P.Rotate(t, P.PI / 2, run_time=.5)),
                  lambda: s.play(other.animate(run_time=.5).next_to(n, P.RIGHT)),
                  lambda: s.play(other.animate(run_time=.5).next_to(n, P.UP), v.animate(run_time=.5).set_value(x)),
                  lambda: s.play(t.animate(run_time=.5).scale(k), v.animate(run_time=.5).set_value(x))])()
        said.append([said_of(m) for m in parts])
    ev = _run(s, tmp_path, pld_ir)
    for f, row in enumerate(said):
        for i, at in enumerate(row):
            if at is not None:
                there = [[float.fromhex(c) for c in ev.node(f"live{i}{j}", min(4 * (f + 1), len(ev.frames) - 1))["world"][12:14]]
                         for j in (1, 0)]
                np.testing.assert_allclose(np.concatenate(there), at, atol=2e-3, err_msg=f"{parts[i]!r} after play {f + 1}")


def said_of(m):
    try:
        return box(m)
    except (DiagnosticError, NotImplementedError):  # a value, or a turn, that only the build knows
        return None


# -- a value not known at the line -------------------------------------------------------------

def rolling(v):
    v.add_updater(lambda m, dt: m.increment_value(dt))
    return v


def left_unknown():
    v = P.ValueTracker(0.)
    dot = P.Dot()
    return {
        "an updater on it": (rolling(P.ValueTracker(0.)), lambda s, v: s.wait(1.), "updater"),
        "a rate that ends part way": (v, lambda s, v: s.play(v.animate(rate_func=lambda t: t / 2).set_value(9)), "partway"),
        "the time after a lag": (time(), lambda s, v: s.play(P.LaggedStart(P.FadeIn(dot), P.FadeIn(P.Dot()))), "LaggedStart"),
        "a moment ago": (X.ago(v.value, .5), lambda s, _: s.play(v.animate.set_value(90)), "a moment ago"),
    }


@pytest.mark.parametrize("moved", [False, True])
@pytest.mark.parametrize("why", list(left_unknown()))
def test_a_value_not_known_at_the_line_is_refused_by_name(why, moved) -> None:
    v, act, said = left_unknown()[why]
    n = number(v)
    s = started(n, *([v] if isinstance(v, P.ValueTracker) else []))
    act(s, v)
    if moved:
        s.play(n.animate.shift(P.UP))
    for read in (n.get_right, lambda: P.Dot().next_to(n, P.RIGHT), lambda: P.SurroundingRectangle(n), lambda: P.VGroup(n).width):
        with pytest.raises(DiagnosticError, match=rf"PLAY_READ_UNKNOWN(?s:.)*{said}(?s:.)*what the number shows at this line"):
            read()
    with pytest.raises(DiagnosticError, match=r"\.live\."):
        n.get_right()
    n.get_color()


@pytest.mark.parametrize("why", list(left_unknown()))
def test_a_number_made_there_is_put_in_its_place_as_it_was_made(why) -> None:
    v, act, _ = left_unknown()[why]
    s = started(P.Square(), *([v] if isinstance(v, P.ValueTracker) else []))
    act(s, v)
    n = number(v, value_range=(0, 100)).to_edge(P.UP)
    group = P.VGroup(P.Text("t ="), number(v, value_range=(0, 100))).arrange(P.RIGHT).to_corner(P.UL)
    P.Area(1, 1, 5, 3).place(P.VGroup(P.Text("t ="), number(v, value_range=(0, 100))).arrange(P.RIGHT))
    s.play(P.FadeIn(group))
    with pytest.warns(PlainReadWarning, match=r"value the number starts with(?s:.)*\.live\.") as said:
        beside = P.Dot().next_to(n, P.DOWN)
    assert {w.filename for w in said} == {__file__}
    np.testing.assert_allclose(beside.get_x(), n.base.get_center()[0], atol=1e-9)  # as `n` was put in its place
    s.play(P.FadeIn(n))
    with pytest.raises(DiagnosticError, match="what the number shows at this line"):
        P.Dot().next_to(n)


def test_an_edit_that_goes_by_a_number_with_no_known_value_leaves_no_known_end() -> None:
    v, d = rolling(P.ValueTracker(0.)), P.Dot()
    n = number(v)
    s = started(n, v, d)
    s.play(d.animate.next_to(n, P.RIGHT))
    with pytest.raises(DiagnosticError, match="next_to|animate"):
        d.get_center()


def test_a_number_that_goes_through_stops_is_read_at_the_time_of_the_line() -> None:
    n = number(P.stops({0: 0, 2: 100, 3: 100, 4: 7}))
    s = started(n)
    for seconds, value in ((1., 50.), (1.5, 100.), (2., 7.)):
        s.wait(seconds)
        assert n.width == pytest.approx(width_at(value), abs=1e-5)


def test_a_number_that_goes_through_stops_at_moments_is_refused_after_a_play() -> None:
    go = P.Wait(1.)
    n = number(P.stops({0: 5, go.end: 10}))
    assert n.width == pytest.approx(width_at(5.), abs=1e-5)
    s = started(n)
    s.play(go)
    with pytest.raises(DiagnosticError, match="stops at moments of the script"):
        n.get_right()


def test_seconds_since_an_action_that_is_yet_to_play_begin_at_none() -> None:
    d = P.Dot()
    s = started(d)
    s.wait(1.)
    go = d.animate.shift(P.RIGHT)
    n = number(X.time(since=go))
    assert P.Dot().next_to(n, P.RIGHT, buff=0).get_left()[0] == pytest.approx(width_at(0.) / 2, abs=1e-5)
    s.play(go, P.FadeIn(n))
    with pytest.raises(DiagnosticError, match="since an action"):
        n.get_right()
