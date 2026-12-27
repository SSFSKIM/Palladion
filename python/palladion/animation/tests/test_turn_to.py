"""`thing.turn_to(turn)`: turned as the turn says, counted from how the thing was made, at a line, as an animation and always."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion import rate as R
from palladion.animation.tests.golden import Evaluated
from palladion.mobject import at_line, turn_to as turning, using_measure_provider
from palladion.text.tests.conftest import Letters
from palladion.turns import turn

D = P.DEGREES


def corner(**kw):
    """A right triangle, which looks another way at each turn; the middle of its box is (1, .5)."""
    return P.Polygon((0, 0, 0), (2, 0, 0), (0, 1, 0), **kw)


def ways(mob) -> np.ndarray:
    """From the first corner of `mob` to its others."""
    v = np.asarray(mob.get_vertices(), float)
    return v[1:] - v[0]


def seen(ev, key, f) -> np.ndarray:
    return ev.points(key, f)[::4]


# -- at a line ----------------------------------------------------------------------------------------
def test_it_is_counted_from_how_the_thing_was_made() -> None:
    a = corner()
    a.rotate(50 * D).turn_to(30 * D)
    np.testing.assert_allclose(ways(a)[0], (2 * math.cos(30 * D), 2 * math.sin(30 * D), 0), atol=1e-12)
    a.rotate(200 * D).turn_to(0)
    np.testing.assert_allclose(ways(a), [(2, 0, 0), (0, 1, 0)], atol=1e-12)


def test_it_turns_about_its_own_middle_and_so_never_drifts() -> None:
    a = corner()
    for k in range(40):
        a.turn_to(37 * k * D)
    a.turn_to(0)
    np.testing.assert_allclose(a.get_vertices(), corner().get_vertices(), atol=1e-12)


def test_it_keeps_a_size_and_a_place_that_other_lines_gave_it() -> None:
    a = corner().rotate(1).shift(P.UP).scale(2).turn_to(0)
    np.testing.assert_allclose(ways(a), [(4, 0, 0), (0, 2, 0)], atol=1e-12)


def test_about_a_point_and_an_edge() -> None:
    np.testing.assert_allclose(corner().turn_to(90 * D, about_point=P.ORIGIN).get_vertices(), [(0, 0, 0), (0, 2, 0), (-1, 0, 0)], atol=1e-12)
    a = corner().turn_to(180 * D, about_edge=P.LEFT)
    np.testing.assert_allclose(a.get_vertices(), [(0, 1, 0), (-2, 1, 0), (0, 0, 0)], atol=1e-12)


def test_of_a_group_and_of_a_part_that_was_turned_in_it() -> None:
    g = P.VGroup(corner(), corner().shift(3 * P.RIGHT)).rotate(20 * D)
    g[1].turn_to(1).turn_to(20 * D)
    g.turn_to(0)
    np.testing.assert_allclose(g[1].get_vertices() - g[0].get_vertices(), [(3, 0, 0)] * 3, atol=1e-9)
    np.testing.assert_allclose(ways(g[0]), [(2, 0, 0), (0, 1, 0)], atol=1e-12)


def test_in_space() -> None:
    b = P.Box(1, 2, 3).rotate(1, axis=P.RIGHT).rotate(2, axis=P.UP).turn_to(0)
    np.testing.assert_allclose((b.width, b.height, b.depth), (1, 2, 3), atol=1e-9)
    b.turn_to(turn(x=P.UP, z=P.OUT))
    np.testing.assert_allclose((b.width, b.height, b.depth), (2, 1, 3), atol=1e-9)
    b.turn_to(np.array([[1., 0, 0], [0, 0, -1], [0, 1, 0]]))  # its y stands
    np.testing.assert_allclose((b.width, b.height, b.depth), (1, 3, 2), atol=1e-9)


def test_a_line_put_on_two_points_is_turned_by_that() -> None:
    n = P.Line(P.ORIGIN, P.RIGHT)
    n.put_start_and_end_on((0, 0, 0), (0, 3, 0))
    np.testing.assert_allclose(n.turn_to(0).get_vector(), (3, 0, 0), atol=1e-12)


def test_a_mirrored_drawing_stays_mirrored() -> None:
    a = corner().flip().rotate(1).turn_to(0)  # as it came out of `flip`, which is about UP
    np.testing.assert_allclose(ways(a), [(-2, 0, 0), (0, 1, 0)], atol=1e-12)


def test_a_copy_and_a_part_taken_out_are_turned_as_they_were() -> None:
    a = corner().rotate(1)
    np.testing.assert_allclose(ways(a.copy().turn_to(0)), [(2, 0, 0), (0, 1, 0)], atol=1e-12)
    g = P.VGroup(corner(), P.Square()).rotate(1)
    np.testing.assert_allclose(ways(g[0].copy().turn_to(0)), [(2, 0, 0), (0, 1, 0)], atol=1e-12)


# -- as an animation ------------------------------------------------------------------------------------
def test_as_an_animation_it_turns_the_nearest_way_about_a_middle_that_rests(pld_ir, tmp_path) -> None:
    s = P.Scene(fps=10)
    a = corner(key="a").rotate(300 * D)
    s.add(a)
    s.play(a.animate(rate_func=R.linear).turn_to(0))  # 60 degrees on, not 300 back
    half = a.copy()
    s.play(a.animate(rate_func=R.linear).turn_to(180 * D))  # half a turn: counterclockwise
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    for f, angle in ((0, -60), (5, -30), (10, 0), (15, 90), (20, 180)):
        np.testing.assert_allclose(seen(ev, "a", f), half.copy().turn_to(angle * D).get_vertices(), atol=1e-6, err_msg=str(f))


def test_beside_a_move_in_a_chain_and_after_other_plays(pld_ir, tmp_path) -> None:
    s = P.Scene(fps=10)
    a = corner(key="a")
    s.add(a)
    s.play(a.animate(rate_func=R.linear).turn_to(90 * D), a.animate(rate_func=R.linear).shift(P.UP))
    np.testing.assert_allclose(a.get_vertices(), corner().turn_to(90 * D).shift(P.UP).get_vertices(), atol=1e-9)
    s.play(a.animate.shift(P.RIGHT).turn_to(0).scale(2))
    want = corner().shift(P.UP + P.RIGHT).scale(2).get_vertices()
    np.testing.assert_allclose(a.get_vertices(), want, atol=1e-9)
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose(seen(ev, "a", 5), corner().turn_to(45 * D).shift(P.UP / 2).get_vertices(), atol=1e-6)
    np.testing.assert_allclose(seen(ev, "a", 20), want, atol=1e-6)


def test_four_quarters_in_a_row_bring_it_home(pld_ir, tmp_path) -> None:
    s = P.Scene(fps=10)
    a = corner(key="a")
    s.add(a)
    s.play(P.Succession(*(a.animate(run_time=.5, rate_func=R.linear).turn_to(k * D) for k in (90, 180, 270, 360))))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in (0, 5, 10, 15, 20):
        np.testing.assert_allclose(seen(ev, "a", f), corner().rotate(18 * f * D, about_point=(1, .5, 0)).get_vertices(), atol=1e-6)


def test_a_part_of_what_holds_it_keeps_its_middle_too(pld_ir, tmp_path) -> None:
    s = P.Scene(fps=10)
    a = corner(key="a")
    s.add(P.Layer(a).rotate(.4).shift(P.UP))
    home = a.get_vertices()
    s.play(a.animate.turn_to(.7))
    s.play(a.animate.turn_to(.4 - 3))
    s.play(P.Succession(a.animate.turn_to(1), a.animate.turn_to(.4)))
    np.testing.assert_allclose(a.get_vertices(), home, atol=1e-9)
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose(seen(ev, "a", 40), home, atol=1e-6)


def test_of_a_group_and_each_part_of_it_in_turn(pld_ir, tmp_path) -> None:
    def pair():
        return P.VGroup(corner(key="a"), corner(key="b").shift(3 * P.RIGHT)).rotate(1)

    s = P.Scene(fps=10)
    g, whole = pair(), pair()
    s.add(g)
    s.play(g.animate(rate_func=R.linear).turn_to(2))
    s.play(g.animate(rate_func=R.linear, lag_ratio=1).turn_to(0))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose(seen(ev, "b", 5), whole.copy().turn_to(1.5)[1].get_vertices(), atol=1e-6)
    whole.turn_to(2)
    np.testing.assert_allclose(seen(ev, "b", 15), whole[1].get_vertices(), atol=1e-6)  # its own time is yet to come
    np.testing.assert_allclose(seen(ev, "a", 15), whole.turn_to(0)[0].get_vertices(), atol=1e-6)
    np.testing.assert_allclose(seen(ev, "b", 20), whole[1].get_vertices(), atol=1e-6)


@pytest.mark.parametrize("held", [None, P.Layer, P.VGroup])
def test_what_follows_a_value_comes_home_too(pld_ir, tmp_path, held) -> None:
    s = P.Scene(fps=10)
    v, a = P.ValueTracker(0), corner(key="a")
    of = a if held is None else held(a)
    of.always.set_x(v.get_value())
    s.add(v, of)
    for angle in (.7, -2, 0):
        s.play(of.animate.turn_to(angle))
    np.testing.assert_allclose(a.get_vertices(), corner().shift(P.LEFT).get_vertices(), atol=1e-9)
    s.play(v.animate.set_value(2))
    for angle in (1, 0):
        s.play(of.animate.turn_to(angle))
    home = corner().shift(P.RIGHT).get_vertices()
    np.testing.assert_allclose(a.get_vertices(), home, atol=1e-9)
    s.play(a.animate.turn_to(-1))  # and what is in it, by itself
    s.play(a.animate.turn_to(0))
    end = 80
    if held is not P.VGroup:  # a group is moved by the value as it is turned, by `rotate` too
        s.play(of.animate.turn_to(1))
        s.play(v.animate.set_value(3))
        s.play(of.animate.turn_to(-1), v.animate.set_value(2))
        s.play(of.animate.turn_to(0))
        end = 120
    s.wait(.1)
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in (60, 80, end):
        np.testing.assert_allclose(seen(ev, "a", f), home, atol=1e-6)


BY_A_VALUE = {"plain": lambda v: v, "clamp": lambda v: X.minimum(v - 2, 0.), "where": lambda v: X.where(v > 2, v, 0.),
              "step": lambda v: 2 * X.floor(v / 2)}


@pytest.mark.parametrize("of", BY_A_VALUE)
@pytest.mark.parametrize("what", ["a part", "the whole", "a dot"])
def test_a_middle_that_a_value_has_a_say_in_stays_where_it_is(pld_ir, tmp_path, what, of) -> None:
    s = P.Scene(fps=10)
    v = P.ValueTracker(1.)
    a, b = (P.Dot(key="a"), P.Dot(key="b")) if what == "a dot" else (corner(key="a"), corner(key="b").shift(3 * P.RIGHT))
    g = P.VGroup(a, b)
    (g if what == "the whole" else b).always.set_x(BY_A_VALUE[of](v.get_value()))
    g.turn_to(.4)
    s.add(v, g)
    turns, at, was = [], 0, .4
    for angle, value in ((-2, None), (.7, 3.5), (0, None), (1, -2.), (.4, 5.), (0, None)):
        if value is not None:  # the value goes to where a clamp, a `where` or a step has it otherwise
            s.play(v.animate.set_value(value))
            at += 10
        s.play(g.animate.turn_to(angle))
        turns.append((at, was, at + 10, angle))
        at, was = at + 10, angle
    s.wait(.1)
    ev = Evaluated(pld_ir, s, tmp_path)

    def middle(f, angle):
        """That of its box along its own axes, `angle` being how it is turned at `f`."""
        c, d = math.cos(angle), math.sin(angle)
        back = np.array([[c, -d], [d, c]])
        x = np.concatenate([ev.points(k, f)[:, :2] for k in "ab"]) @ back
        return back @ (x.min(axis=0) + x.max(axis=0)) / 2

    for f, before, last, angle in turns:
        np.testing.assert_allclose(middle(last, angle), middle(f, before), atol=1e-3 if what == "a dot" else 1e-6, err_msg=f"frames {f} to {last}")


@pytest.mark.parametrize("declared", [False, True])
def test_a_group_turns_about_the_middle_that_it_has_as_the_turn_begins(pld_ir, tmp_path, declared) -> None:
    s = P.Scene(fps=10)
    g = P.VGroup(P.Square(.2, key="a").shift(P.LEFT), P.Square(.2, key="b").shift(P.RIGHT))
    s.add(g)
    film = P.Sequential(P.FadeIn(g[1]), g[0].animate.shift(2 * P.LEFT), g.animate.turn_to(np.pi))
    if declared:
        s.timeline = film
    else:
        s.play(film)
        np.testing.assert_allclose((g[0].get_x(), g[1].get_x()), (1, -3), atol=1e-9)
        s.wait(.1)
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose([seen(ev, k, len(ev.frames) - 1).mean(axis=0)[0] for k in "ab"], (1, -3), atol=1e-6)


def test_a_group_whose_part_moves_with_its_turn_or_after_it_turns_as_it_stood() -> None:
    for film in (lambda a, g: (a, g), lambda a, g: (P.Sequential(g, a),)):
        s = P.Scene(fps=10)
        g = P.VGroup(P.Dot(P.LEFT), P.Dot(P.RIGHT)).turn_to(.3)
        s.add(g)
        s.play(*film(g[0].animate.shift(P.UP), g.animate.turn_to(0)))
        np.testing.assert_allclose(g[1].get_center(), P.RIGHT, atol=1e-9)
        s.to_wire()


def test_a_solid_and_a_drawing_turn_in_space_and_back() -> None:
    s = P.Scene(fps=10)
    b, q = P.Box(1, 2, 3), P.Square().rotate(40 * D, axis=P.RIGHT)
    s.add(b, q)
    s.play(b.animate.turn_to(turn(x=P.UP, z=P.OUT)), q.animate.turn_to(turn(90 * D, P.RIGHT)))
    np.testing.assert_allclose((b.width, b.height, b.depth), (2, 1, 3), atol=1e-9)
    np.testing.assert_allclose((q.width, q.height, q.depth), (2, 0, 2), atol=1e-9)
    s.play(b.animate.turn_to(0), q.animate.turn_to(0))
    np.testing.assert_allclose((b.width, b.height, b.depth), (1, 2, 3), atol=1e-9)
    np.testing.assert_allclose((q.width, q.height, q.depth), (2, 2, 0), atol=1e-9)
    s.to_wire()


def test_a_text_and_one_of_its_letters() -> None:
    with using_measure_provider(Letters()):
        _a_text_and_one_of_its_letters()


def _a_text_and_one_of_its_letters() -> None:
    s = P.Scene(fps=10)
    t = P.Text("needle")
    at, wide = t.get_center(), t.width
    s.add(t.rotate(30 * D))
    s.play(t.animate.turn_to(0))
    np.testing.assert_allclose(t.get_center(), at, atol=1e-9)
    assert t.width == pytest.approx(wide)
    at = t[1].get_center()
    s.play(t[1].animate.turn_to(1))
    s.play(t[1].animate.turn_to(0))
    np.testing.assert_allclose(t[1].get_center(), at, atol=1e-9)
    s.to_wire()


def test_a_letter_asked_for_after_a_play_is_turned_as_its_text_is_by_then() -> None:
    with using_measure_provider(Letters()):
        s = P.Scene(fps=10)
        t = P.Text("needle").rotate(1)
        s.add(t)
        s.play(t.animate.turn_to(.25))
        letter = t[1]
        letter.turn_to(.25)  # as it stands: no play of its own
        assert len(s._plays) == 1
        assert turning.now(letter, at_line.script()).angle == pytest.approx(.25)
        s.to_wire()


def test_a_copy_made_after_a_play_is_turned_as_that_left_it() -> None:
    s = P.Scene(fps=10)
    a = corner()
    s.add(a)
    s.play(a.animate.rotate(1))
    np.testing.assert_allclose(ways(a.copy().turn_to(0)), [(2, 0, 0), (0, 1, 0)], atol=1e-9)


def test_a_copy_whose_turn_is_not_known_is_turned_by_an_angle_all_the_same() -> None:
    s = P.Scene(fps=10)
    g = P.VGroup(corner(), corner().shift(3 * P.RIGHT))
    s.add(g)
    s.play(g[0].animate.rotate(1), g[1].animate.rotate(2))
    c = g.copy()
    was = c[0].get_vertices()
    c.rotate(.3).flip().rotate(.3)
    assert not np.allclose(c[0].get_vertices(), was)
    c[0].rotate(.2)
    with pytest.raises(NotImplementedError, match=r"`rotate\(angle\)`"):
        c.turn_to(0)


# -- always ---------------------------------------------------------------------------------------------
def test_always_goes_by_a_value_from_the_line_on(pld_ir, tmp_path) -> None:
    s = P.Scene(fps=10)
    a, v = corner(key="a"), P.ValueTracker(0.)
    s.add(a)
    s.play(a.animate.rotate(1))
    a.always.turn_to(v.value)
    s.play(v.animate(rate_func=R.linear).set_value(1.))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    for f, angle in ((11, .1), (15, .5), (20, 1)):
        np.testing.assert_allclose(seen(ev, "a", f), corner().turn_to(angle).get_vertices(), atol=1e-6)


def test_always_in_space() -> None:
    s = P.Scene(fps=10)
    b, v = P.Box(1, 2, 3), P.ValueTracker(0.)
    s.add(b)
    b.always.turn_to(turn(v.value, P.RIGHT))
    s.play(v.animate.set_value(90 * D))
    np.testing.assert_allclose((b.width, b.height, b.depth), (1, 3, 2), atol=1e-9)
    s.to_wire()


# -- what it is refused, and what to write then ----------------------------------------------------------
def _drawn_anew(s):
    a = P.Square()
    s.add(a)
    s.play(P.Transform(a, P.Triangle().rotate(1)))
    a.animate.turn_to(0)


def _mirrored(s):
    a = P.Triangle()
    s.add(a)
    s.play(a.animate.flip())
    a.animate.turn_to(0)


def _parts_apart(s):
    g = P.VGroup(P.Square(), P.Circle().shift(P.RIGHT))
    s.add(g)
    s.play(g[0].animate.rotate(1), g[1].animate.rotate(1))
    g.animate.turn_to(0)


def _follows(s):
    a, v = P.Square(), P.ValueTracker(0.)
    s.add(a)
    a.always.turn_to(v.value)
    s.play(v.animate.set_value(1))
    a.animate.turn_to(0)


def _by_a_value(s):
    P.Square().animate.turn_to(P.ValueTracker(0.).value)


def _turned_before(s):
    P.Square().animate.rotate(1).turn_to(0)


def _updater(s):
    a = P.Square()
    s.add(a)
    a.add_updater(lambda m: m.turn_to(1.))
    s.wait(1)
    s.to_wire()


def _filled(s):
    g = P.VGroup()
    s.add(g)
    s.play(P.Transform(g, P.VGroup(P.Square(), P.Dot())))
    s.play(g.animate.turn_to(1))
    s.to_wire()


def _part_beside(s):
    g = P.VGroup(P.Triangle(), P.Square())
    s.add(g)
    s.play(P.Succession(g[0].animate.rotate(1), g.animate.turn_to(0)))
    s.to_wire()


def _a_part_moved_first(s):
    g = P.VGroup(P.Dot(P.LEFT), P.Dot(P.RIGHT)).turn_to(.3)
    s.add(g)
    s.play(P.Sequential(g[0].animate.shift(P.LEFT), g.animate.turn_to(0)))


@pytest.mark.parametrize("script, says", [
    (_a_part_moved_first, "a part of which .* moves by itself before it.*about_point="), (_drawn_anew, r"another shape.*`rotate\(angle\)`"), (_filled, r"another shape.*`rotate\(angle\)`"),
    (_mirrored, r"mirrored.*`rotate\(angle\)`"),
    (_parts_apart, r"by itself.*`rotate\(angle\)`"), (_follows, r"follows a value.*tracker\.animate"),
    (_by_a_value, r"x\.always\.turn_to\(value\)"), (_turned_before, r"leave the other turn out"),
    (_updater, r"x\.always\.turn_to\(value\)"), (_part_beside, r"play one after the other")], ids=lambda x: getattr(x, "__name__", ""))
def test_what_cannot_be_counted_says_what_to_write(script, says) -> None:
    with pytest.raises((NotImplementedError, TypeError), match=f"(?s){says}"):
        script(P.Scene(fps=10))


@pytest.mark.parametrize("given, says", [("up", "an angle about z"), ((0, 0, 0, 0), "no turn"), (2 * np.eye(3), "turn_to")])
def test_what_is_no_turn(given, says) -> None:
    with pytest.raises((TypeError, ValueError), match=says):
        P.Square().turn_to(given)
