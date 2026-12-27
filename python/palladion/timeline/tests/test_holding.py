"""Who goes along with what once something takes a place: the film and a line of the script give one answer (`timeline.holding`), and
what a move does is told from the move itself. Each was found by a read of the code, with the script it is written with here."""

import numpy as np
import pytest

import palladion as P
import palladion.timeline as TL
from palladion import expr as X
from palladion.animation.attach import AttachRefused
from palladion.animation.tests.golden import Evaluated

R, UP, RIGHT, OUT = P.ReplacementTransform, P.UP, P.RIGHT, P.OUT


@pytest.fixture
def film(pld_ir, tmp_path):
    """`film(s, name)`: where the middle of what has that key lies at each frame."""
    def middles(s, *names):
        s.wait(.1)
        ev = Evaluated(pld_ir.exe, s, tmp_path)
        its = [np.array([(p.min(0) + p.max(0)) / 2 for p in (ev.points(name, k) for k in range(len(ev.frames)))]) for name in names]
        return its if len(its) > 1 else its[0]
    return middles


def square(name, x=0., y=0.):
    return P.Square(.4, key=name).move_to((x, y, 0))


def last(h) -> np.ndarray:
    return np.asarray(h.get_center(), float)


def test_each_of_a_staggered_group_keeps_its_move_where_the_hand_stands_still(film) -> None:
    s, hand, group = P.Scene(fps=10), square("hand"), P.VGroup(*(P.Dot((i, 0, 0), key=f"d{i}") for i in range(1, 5)))
    s.add(hand, group)
    group.attach_to(hand)
    s.play(group.animate(lag_ratio=1, rate_func=P.linear).shift(UP), run_time=.8)
    said = [last(x) for x in group]
    its = film(s, *(f"d{i}" for i in range(1, 5)))
    assert np.allclose(said, [(i, 1, 0) for i in range(1, 5)]) and np.allclose([x[-1] for x in its], said, atol=1e-6)


@pytest.mark.parametrize("rate", [lambda p: X.where(p < .9, 0., (p - .9) * 10), lambda p: X.where(p < .4, p / .4, 1.)], ids=["late", "early"])
@pytest.mark.parametrize("both", [False, True])
def test_a_move_whose_rate_is_late_is_kept(rate, both, film) -> None:
    s, hand, cup = P.Scene(fps=10), square("hand"), square("cup", 1)
    s.add(hand, cup)
    cup.attach_to(hand)
    s.play((P.VGroup(hand, cup) if both else cup).animate(rate_func=rate).shift(UP), run_time=1)
    assert np.allclose(film(s, "cup")[-1], (1, 1, 0), atol=1e-6)


def test_a_hand_and_a_cup_that_one_move_takes_one_after_the_other(film) -> None:
    s, hand, cup = P.Scene(fps=10), square("hand"), square("cup", 1)
    s.add(hand, cup)
    cup.attach_to(hand)
    s.play(P.VGroup(hand, cup).animate(lag_ratio=1).shift(UP), run_time=.4)
    with pytest.raises(AttachRefused, match="each by a way of its own"):
        film(s, "cup")


def test_what_comes_into_a_group_goes_along_with_what_took_the_place_of_its_guide(film) -> None:
    s, a, z, x, y, b = P.Scene(fps=10), square("a", 0), square("z", 1), square("x", 0, -2), square("y", 2, -2), square("b", 3, 2)
    group = P.VGroup(a, z)
    s.add(group, x)
    group.always.next_to(x, UP)
    s.play(R(x, y), run_time=.2)
    s.play(R(a, b), run_time=.2)
    s.play(y.animate.shift(UP), run_time=.2)
    came, stays = film(s, "b", "z")
    assert np.allclose(came[-1] - came[4], (0, 1, 0), atol=1e-6) and np.allclose(stays[-1] - stays[4], (0, 1, 0), atol=1e-6)


def test_a_walk_along_a_path_that_goes_along_with_something(pld_ir, tmp_path) -> None:
    s, hand, path, dot = P.Scene(fps=10), square("hand"), P.Line(P.ORIGIN, RIGHT, key="path"), P.Dot(key="dot")
    s.add(hand, path, dot)
    path.attach_to(hand)
    s.wait(.1)
    s.play(P.MoveAlongPath(dot, path, rate_func=P.linear), hand.animate(rate_func=P.linear).shift(2 * UP), run_time=1)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    for k in (3, 6, 11):
        p = ev.points("dot", k)
        assert np.allclose((p.min(0) + p.max(0)) / 2, ((k - 1) / 10, (k - 1) / 5, 0), atol=1e-3)


@pytest.mark.parametrize("turned", [False, True])
@pytest.mark.parametrize("held", ["a", "b"])
def test_two_hands_that_change_places_at_once(turned, held, film) -> None:
    s, a, b, c = P.Scene(fps=10), square("a", 0), square("b", 1), square("c", 2)
    s.add(a, b, c)
    c.attach_to({"a": a, "b": b}[held])
    s.play(P.AnimationGroup(*[R(a, b), R(b, a)][::-1 if turned else 1], lag_ratio=0), run_time=.2)
    here = last(c)
    s.play({"a": b, "b": a}[held].animate.shift(UP), run_time=.2)
    said = last(c)
    assert np.allclose(here, (3 if held == "a" else 1, 0, 0)) and np.allclose(said, here + (0, 1, 0))
    assert np.allclose(film(s, "c")[-1], said, atol=1e-6)


def test_two_cups_that_change_places_change_hands(film) -> None:
    s = P.Scene(fps=10)
    a, b, c, d = square("a", 0), square("b", 1), square("c", 0, 1), square("d", 1, 1)
    s.add(a, b, c, d)
    c.attach_to(a)
    d.attach_to(b)
    s.play(R(c, d), R(d, c), run_time=.2)
    s.play(a.animate.shift(2 * UP), run_time=.2)
    said = last(c), last(d)
    its = film(s, "c", "d")
    assert np.allclose([x[-1] for x in its], said, atol=1e-6) and np.allclose(said, [(0, 1, 0), (1, 3, 0)])


def test_a_read_of_what_is_attached_to_a_changed_layer_has_its_depth(film) -> None:
    s, a, b, c = P.Scene(fps=10), square("a"), square("b", 1), square("c", 2)
    layer = P.Layer(a)
    s.add(layer, c)
    s.wait(.1)
    c.attach_to(layer)
    layer.add(b)
    s.play(layer.animate.shift(2 * OUT), run_time=.2)
    assert np.allclose(last(c), (2, 0, 2)) and np.allclose(film(s, "c")[-1], (2, 0, 2), atol=1e-6)


def test_all_that_one_animation_puts_in_the_place_of_others_goes_along(film) -> None:
    s = P.Scene(fps=10)
    a, x, z, b, y = square("a", 0), square("x", 1), square("z", 0, -1), square("b", 0, 1), square("y", 1, 1)

    class Both(TL.Animation):
        def replaces(self):
            return [(b, a), (y, x)]

    s.add(a, x, z)
    a.attach_to(z)
    x.attach_to(z)
    s.play(Both(a, x), run_time=.2)
    s.play(z.animate.shift(UP), run_time=.2)
    said = last(b), last(y)
    assert np.allclose(said, [(0, 2, 0), (1, 2, 0)]) and np.allclose([x[-1] for x in film(s, "b", "y")], said, atol=1e-6)


def test_what_follows_a_whole_group_that_one_thing_took_the_place_of(film) -> None:
    s = P.Scene(fps=10)
    a, b, c, d, e = square("a", 0), square("b", 1), square("c", -2), square("d", 2, 2), square("e", 0, 3)
    group = P.VGroup(a, b)
    s.add(group, c, e)
    e.always.next_to(group, UP)
    s.play(R(group, d), run_time=.2)
    s.wait(.1)
    c.move_to(e)
    s.wait(.1)
    put, there = film(s, "c", "e")
    assert np.allclose(put[-1], there[-1], atol=1e-6)


def test_a_group_made_by_an_old_name_that_then_becomes_one_thing(film) -> None:
    s, a, b, c, d = P.Scene(fps=10), square("a", 0), square("b", 0, 1), square("c", 1), square("d", 2, 2)
    s.add(a, c)
    s.play(R(a, b), run_time=.2)
    group = P.VGroup(a, c)
    assert group[0] is b
    s.play(R(P.VGroup(b, c), d), run_time=.2)
    assert [*group] == [d]
    s.play(group.animate.shift(UP), run_time=.2)
    assert np.allclose(film(s, "d")[-1], (2, 3, 0), atol=1e-6)


def test_a_replacement_after_a_walk_is_not_one_during_it() -> None:
    s = P.Scene(fps=10)
    a, b, c, x = (P.Line((0, k, 0), (1, k, 0)) for k in range(4))
    s.add(a, c, x)
    s.play(R(a, b), run_time=.2)
    s.play(P.MoveAlongPath(x, a), run_time=.2)
    s.wait(.5)
    s.play(R(c, b), run_time=.2)
    s.to_wire()


@pytest.mark.parametrize("hand_first", [False, True])
def test_a_hand_that_is_replaced_beside_a_cup_that_changes_its_shape(hand_first, film) -> None:
    """Each goes there by itself, in whatever order they are written, and they go along from then on."""
    s = P.Scene(fps=10)
    hand, cup, new, form = square("hand"), square("cup", 1), square("new", 0, 2), square("form", 3)
    s.add(hand, cup)
    cup.attach_to(hand)
    its = [R(hand, new), P.Transform(cup, form)]
    s.play(*(its if hand_first else its[::-1]), run_time=.2)
    there = last(cup)
    s.play(new.animate.shift(UP), run_time=.2)
    assert np.allclose(there, (3, 0, 0)) and np.allclose(last(cup), (3, 1, 0))
    assert np.allclose(film(s, "cup")[-1], (3, 1, 0), atol=1e-6)


def test_what_never_comes_on_the_screen_may_go_along(film) -> None:
    s, hand, cup = P.Scene(fps=10), square("hand"), square("cup", 1)
    s.add(hand)
    s.wait(.1)
    cup.attach_to(hand)
    s.play(hand.animate.shift(UP), run_time=.2)
    assert np.allclose(film(s, "hand")[-1], (0, 1, 0), atol=1e-6)


@pytest.mark.parametrize("turned", [False, True])
def test_a_chain_of_which_two_are_replaced_and_the_first_moves_at_the_frame_of_that(turned, film) -> None:
    s = P.Scene(fps=10)
    hand, cup, spoon, new, other = square("hand"), square("cup", 0, 1), square("spoon", 0, 2), square("new", 2, 1), square("other", 2, 2)
    s.add(hand, cup, spoon)
    cup.attach_to(hand)
    spoon.attach_to(cup)
    s.add(new, other)  # in sight already: the names go over where the two end
    s.play(*[R(cup, new), R(spoon, other)][::-1 if turned else 1], run_time=.2)
    hand.shift(P.DOWN)
    assert np.allclose([x[-1] for x in film(s, "new", "other")], [(2, 0, 0), (2, 1, 0)], atol=1e-6)
