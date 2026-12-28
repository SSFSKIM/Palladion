"""Who goes along with what once something takes a place: the film and a line of the script give one answer (`timeline.holding`), and
what a move does is told from the move itself. Each was found by a read of the code, with the script it is written with here."""

import numpy as np
import pytest

import palladion as P
import palladion.timeline as TL
from palladion import expr as X
from palladion.animation.attach import AttachRefused
from palladion.animation.tests.golden import Evaluated
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401 (fixtures)
from palladion.ir.diagnostics import DiagnosticError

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
    s.play(P.VGroup(hand, cup).animate(lag_ratio=1, rate_func=P.linear).shift(UP), run_time=.4)
    its = film(s, "hand", "cup")
    assert np.allclose(its[1] - its[0], (1, 0, 0), atol=1e-6) and np.allclose(its[0][:, 1], [0, .5, 1, 1, 1, 1], atol=1e-6)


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


# -- whose move it is, is known by who is named --------------------------------------------------------
@pytest.mark.parametrize("rate, lag", [(lambda p: X.where((p - .4) * (p - .4) < .000025, 1., 0.), 1), (lambda p: X.floor(4 * p) / 4, 0)],
                         ids=["a pulse", "in steps"])
def test_one_move_of_both_comes_to_the_cup_by_the_hand(rate, lag, film) -> None:
    s, hand, cup = P.Scene(fps=10), square("hand"), square("cup", 1)
    s.add(hand, cup)
    cup.attach_to(hand)
    s.play(P.VGroup(hand, cup).animate(lag_ratio=lag, rate_func=rate).shift(UP), run_time=2)
    its = film(s, "hand", "cup")
    assert np.allclose(its[1] - its[0], (1, 0, 0), atol=1e-6) and its[0][:, 1].max() > .7


def test_a_hand_that_goes_by_a_part_of_a_move_loses_none_of_the_cups(film) -> None:
    s, dot, label, cup = P.Scene(fps=10), square("dot", 0, 1), square("label", 2), square("cup", 3)
    s.add(dot, label, cup)
    label.always.set_y(dot.live.get_y())
    s.wait(.1)
    cup.attach_to(label)
    s.play(P.VGroup(dot, cup).animate.shift(RIGHT), run_time=.2)
    with pytest.raises(AttachRefused, match="only through what that follows. Move .*'dot'.* alone, or name .*'label'.* in the group too"):
        film(s, "cup")


def test_a_hand_that_is_in_a_named_layer(film) -> None:
    s, hand, third, cup = P.Scene(fps=10), square("hand"), square("third", 0, 1), square("cup", 1)
    layer = P.Layer(hand, third)
    s.add(layer, cup)
    cup.attach_to(hand)
    s.play(P.VGroup(P.VGroup(layer), cup).animate.shift(UP), run_time=.2)
    assert np.allclose(last(cup), (1, 1, 0)) and np.allclose(film(s, "cup")[-1], (1, 1, 0), atol=1e-6)


def fan(group):
    for k, m in enumerate(group):
        m.shift(k * RIGHT)
    return group


def test_a_loop_of_the_authors_that_moves_each_by_itself() -> None:
    class Fan(P.VGroup):
        def fan(self):
            return fan(self)

    s, hand, cup = P.Scene(fps=10), square("hand"), square("cup", 1)
    s.add(hand, cup)
    cup.attach_to(hand)
    s.play(Fan(hand, cup).animate.fan(), run_time=.2)
    with pytest.raises(AttachRefused, match="each by a way of its own"):
        s.to_wire()


# -- a change of the cup beside a change of its hand ---------------------------------------------------
def stage(*more):
    s = P.Scene(fps=10)
    its = [square("hand"), square("cup", 1), square("new", 0, 2), square("form", 3)]
    s.add(*its[:2], *(its[2:3] if "new" in more else ()))
    its[1].attach_to(its[0])
    return s, *its


def test_a_hand_that_goes_to_one_in_sight_beside_a_change_of_the_cup(film) -> None:
    s, hand, cup, new, form = stage("new")
    s.play(P.AnimationGroup(R(hand, new), P.Transform(cup, form), lag_ratio=0), run_time=.4)
    assert np.allclose(last(cup), (3, 0, 0))
    assert np.allclose(film(s, "cup")[:, 1], 0, atol=1e-6)


@pytest.mark.parametrize("hand_first", [False, True])
def test_they_go_along_from_the_later_end(hand_first, film) -> None:
    s, hand, cup, new, form = stage()
    s.play(*[R(hand, new, run_time=1), P.Transform(cup, form, run_time=.4)][::1 if hand_first else -1])
    assert np.allclose(last(cup), (3, 0, 0))
    s.play(new.animate.shift(UP), run_time=.2)
    its = film(s, "cup")
    assert np.allclose(its[4:11], (3, 0, 0), atol=1e-6) and np.allclose(its[-1], (3, 1, 0), atol=1e-6)


@pytest.mark.parametrize("kind", [P.Transform, R])
def test_until_its_own_change_begins_it_goes_along(kind, film) -> None:
    s, hand, cup, new, form = stage()
    s.play(P.LaggedStart(kind(hand, new, run_time=1, rate_func=P.linear), kind(cup, form, run_time=1, rate_func=P.linear), lag_ratio=.5))
    held, form = ("hand", "cup") if kind is P.Transform else ("new", "form"), cup if kind is P.Transform else form
    there = last(form)
    s.play((hand if kind is P.Transform else new).animate.shift(UP), run_time=.2)
    now = film(s, *held)
    assert np.allclose(there, (3, 0, 0)) and np.allclose(now[1][15], (3, 0, 0), atol=1e-6) and np.allclose(now[1][-1], (3, 1, 0), atol=1e-6)
    assert np.allclose(now[1][:6] - now[0][:6], (1, 0, 0), atol=1e-6) and np.allclose(now[1][10], (2, .5, 0), atol=1e-6)


@pytest.mark.parametrize("group", [P.Succession, lambda *its: P.LaggedStart(*its, lag_ratio=1)], ids=["Succession", "LaggedStart"])
def test_a_cup_that_changes_once_its_hand_has(group, film) -> None:
    s, hand, cup, new, form = stage()
    s.play(group(P.Transform(hand, new, run_time=.4), P.Transform(cup, form, run_time=.4)))
    there, its = last(cup), film(s, "hand", "cup")
    assert np.allclose(there, (3, 0, 0)) and np.allclose(its[1][-1], (3, 0, 0), atol=1e-6)
    assert np.allclose(its[1][:5] - its[0][:5], (1, 0, 0), atol=1e-6)


def test_one_after_the_other_in_one_play_are_not_beside_each_other(film) -> None:
    s, hand, cup, new, form = stage()
    s.play(P.Succession(P.Transform(cup, form, run_time=.4), P.Transform(hand, new, run_time=.4)))
    assert np.allclose(last(cup), (3, 2, 0)) and np.allclose(film(s, "cup")[-1], (3, 2, 0), atol=1e-6)


def test_what_was_replaced_goes_along_with_nothing(film) -> None:
    s, hand, cup, new, form = stage()
    s.play(R(hand, new), R(cup, form), run_time=.4)
    s.add(cup)
    s.play(new.animate.shift(UP), run_time=.2)
    assert np.allclose([last(cup), last(form)], [(1, 0, 0), (3, 1, 0)])
    assert np.allclose([x[-1] for x in film(s, "cup", "form")], [(1, 0, 0), (3, 1, 0)], atol=1e-6)


def test_so_does_a_cup_that_was_replaced_by_itself(film) -> None:
    s, hand, cup, new, form = stage()
    s.play(R(cup, form), run_time=.4)
    s.play(hand.animate.shift(UP), run_time=.2)
    s.add(cup)
    s.play(hand.animate.shift(UP), run_time=.2)
    assert np.allclose([last(cup), last(form)], [(1, 0, 0), (3, 2, 0)])
    assert np.allclose([x[-1] for x in film(s, "cup", "form")], [(1, 0, 0), (3, 2, 0)], atol=1e-6)


# -- what a place depends on, and what several names stand for ------------------------------------------
def test_what_comes_into_a_group_goes_by_what_its_guide_follows(film) -> None:
    s, a, z, x, v, y, b = (P.Scene(fps=10), square("a", 0), square("z", 1), square("x", 0, -2), square("v", 5, -3), square("y", 2, -2),
                           square("b", 3, 2))
    group = P.VGroup(a, z)
    s.add(group, x, v)
    group.always.next_to(x, UP)
    y.always.next_to(v, UP)
    s.play(R(x, y), run_time=.2)
    s.play(R(a, b), run_time=.2)
    s.play(v.animate.shift(UP), run_time=.2)
    came, stays = film(s, "b", "z")
    assert np.allclose(came[-1] - came[4], (0, 1, 0), atol=1e-6) and np.allclose(stays[-1] - stays[4], (0, 1, 0), atol=1e-6)


def test_names_given_together_mean_what_they_became_together(film) -> None:
    s, a, b, c, d = P.Scene(fps=10), square("a"), square("b", 1), square("c", 2), square("d", 3)
    s.add(a, b, c)
    s.play(R(P.VGroup(a, b), d), run_time=.2)
    with pytest.raises(P.DiagnosticError if hasattr(P, "DiagnosticError") else Exception, match="put .*'d'.* in the place of that and of more"):
        list(P.VGroup(a, c))
    both = P.VGroup(a, b)
    assert list(both) == [d]
    s.play(both.animate.shift(UP), run_time=.2)
    assert np.allclose(film(s, "d")[-1], (3, 1, 0), atol=1e-6)


def test_a_layer_that_lies_deep_and_is_given_another_part() -> None:
    s, a, b, c = P.Scene(fps=10), square("a"), square("b", 1), square("c", 2)
    layer = P.Layer(a).shift(2 * OUT)
    s.add(layer, c)
    s.wait(.1)
    c.attach_to(layer)
    layer.add(b)
    s.play(layer.animate.shift(OUT), run_time=.2)
    assert np.allclose(last(c), (2, 0, 1))


def test_a_line_finds_what_follows_a_group_that_was_replaced_twice(film) -> None:
    s, a, b, c, e, f, d = (P.Scene(fps=10), square("a"), square("b", 1), square("c", 4), square("e", 5), square("f", 0, 1), square("d", 2, 2))
    group = P.VGroup(a, b)
    s.add(group, c, e)
    e.always.next_to(group, UP)
    s.play(R(a, f), run_time=.2)
    s.play(R(group, d), run_time=.2)
    s.wait(.1)
    c.move_to(e)
    s.wait(.1)
    its = film(s, "c", "e")
    assert np.allclose(its[0][-1], its[1][-1], atol=1e-6) and np.allclose(its[1][-1][0], 2, atol=1e-6)


@pytest.mark.parametrize("back", [False, True])
def test_what_was_taken_out_of_a_layer_goes_with_it_no_more(back, film) -> None:
    s, a, b = P.Scene(fps=10), square("a"), square("b", 1)
    layer = P.Layer(a, b)
    s.add(layer)
    s.wait(.1)
    layer.remove(a)
    s.play(layer.animate.shift(UP), run_time=.2)
    if back:
        s.add(a)
        s.wait(.1)
        s.play(layer.animate.shift(UP), run_time=.2)
    assert np.allclose(last(a), (0, 0, 0))
    assert np.allclose(film(s, "a")[-1], (0, 0, 0), atol=1e-6)


def leave(s, layer, b, c, new, turn):
    layer.remove(b)
    s.wait(.1)


def back_on(s, layer, b, c, new, turn):
    leave(s, layer, b, c, new, turn)
    s.play(P.FadeIn(b), run_time=.2)
    turn(.8)
    return b


def back_after_the_turn(s, layer, b, c, new, turn):
    leave(s, layer, b, c, new, turn)
    turn(.8)
    s.play(P.FadeIn(b), run_time=.2)
    turn(.3)
    return b


def replaced(s, layer, b, c, new, turn):
    leave(s, layer, b, c, new, turn)
    s.play(R(b, new), run_time=.2)
    turn(.8)
    return new


def moved_before_it_joins(s, layer, b, c, new, turn):
    turn(.8)
    s.play(c.animate.shift(UP), run_time=.2)
    layer.add(c)
    s.wait(.1)
    turn(.3)
    return c


def moved_before_the_turn_too(s, layer, b, c, new, turn):
    s.play(c.animate.shift(UP), run_time=.2)
    turn(.8)
    s.play(c.animate.rotate(.5), run_time=.2)
    layer.add(c)
    return c


@pytest.mark.parametrize("line", [False, True])
@pytest.mark.parametrize("what", [back_on, back_after_the_turn, replaced, moved_before_it_joins, moved_before_the_turn_too])
def test_what_leaves_a_layer_that_turns_and_what_comes_into_it(what, line, film) -> None:
    s, a, b, c, new = (P.Scene(fps=10), *(P.Polygon((x, y, 0), (x + 1, y, 0), (x, y + .6, 0), key=k) for k, x, y in (
        ("a", 0, 0), ("b", 1, 1), ("c", -1, .5), ("new", -2, -1))))
    layer = P.Layer(a, b)
    s.add(layer)
    s.wait(.1)
    x = what(s, layer, b, c, new, layer.rotate if line else lambda by: s.play(layer.animate.rotate(by), run_time=.2))
    said = last(x), last(a)
    assert np.allclose([y[-1] for y in film(s, x.key, "a")], said, atol=1e-6)


# -- what bends the hand, and what an updater does to the cup, are read from how they are written --------------------------
def bent(s, bend):
    hand, cup = P.Rectangle(width=10, height=.4, key="hand"), square("cup", 4, 1)
    s.add(hand, cup)
    s.wait(.1)
    cup.attach_to(hand)
    s.play(bend(hand), run_time=.2)


@pytest.mark.parametrize("bend", [
    lambda h: P.ApplyPointwiseFunction(lambda p: np.array([p[0], p[1] + X.where(p[0] > 3, 1., 0.), p[2]]), h),
    lambda h: P.ApplyPointwiseFunction(lambda p: np.array([np.minimum(p[0], 3.5), p[1], p[2]]), h),
    lambda h: P.Homotopy(lambda x, y, z, t: (x, y + t * np.exp(-(x - 4.5) ** 2 * 40), z), h),
    lambda h: P.ApplyWave(h, rate_func=lambda t: .5 * t)], ids=["far", "clamp", "bump", "a wave half of the way"])
def test_a_bend_that_only_acts_far_out_is_a_bend(bend, film) -> None:
    s = P.Scene(fps=10)
    bent(s, bend)
    with pytest.raises(AttachRefused, match="a bend has no place, turn or size to go by"):
        film(s, "cup")


@pytest.mark.parametrize("bend", [
    lambda h: P.ApplyPointwiseFunction(lambda p: p * 2, h, rate_func=P.rate.there_and_back),
    lambda h: P.ApplyPointwiseFunction(lambda p: p * 2, h, path_arc=1., rate_func=P.rate.there_and_back),
    lambda h: P.Homotopy(lambda x, y, z, t: (x, y + t * np.sin(x), z), h, rate_func=P.rate.there_and_back),
    lambda h: P.Homotopy(lambda x, y, z, t: (x, y + np.sin(np.pi * t) * np.sin(x), z), h, rate_func=P.linear),
    lambda h: P.Homotopy(lambda x, y, z, t: (x, X.where(t < 1, y + t, y), z), h),
    lambda h: P.Homotopy(lambda x, y, z, t: (x + t, y, z), h, rate_func=P.rate.wiggle),
    lambda h: P.ApplyWave(h), lambda h: P.ApplyWave(h, ripples=3, time_width=.4, rate_func=P.rate.there_and_back),
    lambda h: P.LaggedStart(P.ApplyWave(h), lag_ratio=.5)],
    ids=["there and back", "on an arc", "a homotopy", "by its own time", "until its end", "wiggle", "a wave", "a wave back", "a wave in a group"])
def test_a_bend_that_goes_back_leaves_the_cup(bend, film) -> None:
    s = P.Scene(fps=10)
    bent(s, bend)
    assert np.allclose(film(s, "cup"), (4, 1, 0), atol=1e-6)


@pytest.mark.parametrize("step", [
    lambda m, dt: m.set_y(np.maximum(m.get_y() - dt, -3.)), lambda m, dt: m.shift(P.DOWN * np.minimum(dt, m.get_y() + 3)),
    lambda m, dt: m.set_x(X.where(m.get_x() < -5, 5., m.get_x() - dt)), lambda m: m.move_to((0, 0, 0)),
    lambda m, dt: m.rotate(dt, about_point=(0, 0, 0))], ids=["a floor", "as far as a floor", "round", "a place", "about a place"])
def test_an_updater_that_holds_the_cup_at_a_place_far_off_says_where_it_is(step, film) -> None:
    s, hand, cup = P.Scene(fps=10), square("hand"), square("cup", 1)
    s.add(hand, cup)
    cup.attach_to(hand)
    s.wait(.1)
    cup.add_updater(step)
    s.play(hand.animate.shift(4 * P.DOWN), run_time=.4)
    with pytest.raises(AttachRefused, match="an updater says where it is"):
        film(s, "cup")


@pytest.mark.parametrize("step, by", [
    (lambda m, dt: m.shift(RIGHT * dt), .1), (lambda m, dt: m.set_x(m.get_x() + dt), .1), (lambda m, dt: m.move_to(m.get_center() + RIGHT * dt), .1),
    (lambda m, dt: m.rotate(dt), 0), (lambda m, dt: m.scale(1 + dt), 0), (lambda m, dt: m.shift(RIGHT * dt).rotate(dt).scale(1 + dt), .1),
    (lambda m, dt: m.shift(RIGHT * X.where(m.get_x() > 90, 0., dt)), .1)],
    ids=["shift", "set_x", "move_to", "rotate", "scale", "all", "until a place"])
def test_an_updater_that_only_moves_the_cup_on(step, by, film) -> None:
    s, hand, cup = P.Scene(fps=10), square("hand"), square("cup", 1)
    s.add(hand, cup)
    cup.attach_to(hand)
    s.wait(.1)
    cup.add_updater(step)
    s.play(hand.animate(rate_func=P.linear).shift(UP), run_time=.4)
    its = film(s, "cup")
    assert np.allclose(its[1:6, 0] - its[1, 0], np.arange(5) * by, atol=1e-6) and np.allclose(its[1:6, 1], np.arange(5) / 4, atol=1e-6)


def test_what_is_let_go_goes_along_until_then_with_what_follows_a_value(film) -> None:
    """At one frame: what the hand follows is moved, a move of a group finds the cup where that took it, and the cup is let go."""
    s, dot, hand, cup, other = P.Scene(fps=10), square("dot"), square("hand", 1), square("cup", 2), square("other", 0, -2)
    s.add(dot, hand, cup, other)
    hand.always.next_to(dot, RIGHT)
    cup.attach_to(hand)
    s.wait(.1)
    dot.shift(2 * UP)
    P.VGroup(other, cup).stretch(.5, 1)
    cup.detach()
    s.wait(.1)
    assert np.allclose([x[-1] for x in film(s, "other", "cup")], [(0, -1, 0), (2, 1, 0)], atol=1e-6)


def ball(*at):
    return P.Sphere(radius=.2).shift(at or (0, 0, 0))


def box(*at):
    return P.Box(.3, .3, .3).shift(at or (0, 0, 0))


def _at_a_height():
    v = P.ValueTracker(0)
    a = ball()
    a.always.set_z(v.get_value())
    return a, box(1, 0, 3), v.animate.set_value(2), (1, 0, 1)


SOLIDS = {  # the one, the other, what is played before, and how far the other lies from the one by then
    "a ball and a box": lambda: (ball(), box(1, 0, 1.4), None, (1, 0, 1.4)),
    "moved before": lambda: (a := ball(), box(3, 0, 1), a.animate.shift(RIGHT), (2, 0, 1)),
    "at the height of a value": _at_a_height,
    "groups": lambda: (P.Group(ball(), ball(.5, 0, 0)), P.Group(box(1, 0, 1), box(2, 0, 1)), None, (1.25, 0, 1)),
    "a group that is turned": lambda: (a := P.Group(ball(), ball(0, 0, -1)), box(1, 0, 1), P.Rotate(a, P.PI / 2, axis=RIGHT), (1, 0, 1.5)),
    "a flat thing and a box": lambda: (square("flat"), box(1, 0, 1), None, (1, 0, 1)),
    "a layer and a box": lambda: (P.Layer(square("flat")), box(1, 0, 1), None, (1, 0, 1)),
    "two flat things": lambda: (square("flat"), square("other", 1).shift(OUT), None, (1, 0, 0)),  # its points say a z that nobody sees
}


@pytest.mark.parametrize("which", SOLIDS)
def test_what_goes_along_with_a_solid_goes_along_with_what_takes_its_place(which, film) -> None:
    s, cup, (a, b, before, far) = P.Scene(fps=10), square("cup", 0, 1), SOLIDS[which]()
    s.add(a, cup)
    if before is not None:
        s.play(before, run_time=.2)
    cup.attach_to(a)
    s.wait(.1)
    s.play(P.FadeTransform(a, b, rate_func=P.linear), run_time=.4)
    said = last(cup)
    s.play(b.animate.shift(UP), run_time=.2)
    it = film(s, "cup")
    start, far = np.array((0., 1, 0)), np.array(far)
    k = 1 + 2 * (before is not None)
    assert np.allclose(it[k:k + 5], start + far * np.arange(5)[:, None] / 4, atol=1e-6)
    assert np.allclose(it[-1], start + far + UP, atol=1e-6) and np.allclose(said, start + far, atol=1e-6)


def _written(tex: bool, words: str, *at):
    return (P.MathTex if tex else P.Text)(words).move_to(at)


@pytest.mark.parametrize("kind, tex", [(P.Transform, False), (R, False), (P.FadeTransform, False), (P.Transform, True), (P.FadeTransform, True),
                                       (P.TransformMatchingTex, True)])
def test_what_goes_along_with_a_text_goes_along_with_what_it_becomes(kind, tex, release, tmp_path, pld_ir) -> None:
    from palladion.animation.tests.ink import middle, run

    s, a, b, cup = P.Scene(fps=10), _written(tex, "ab", 0, 0, 0), _written(tex, "cb", 2, 1, 0), square("cup", 0, 1)
    s.add(a, cup)
    cup.attach_to(a)
    s.wait(.1)
    s.play(kind(a, b), run_time=.4)
    s.wait(.1)
    ev = run(s, tmp_path, pld_ir.exe)
    assert np.allclose(middle(ev, len(ev.frames) - 1, "cup"), (2, 2, 0), atol=2e-3)


def test_what_becomes_a_group_with_a_solid_is_refused_by_name() -> None:
    s, a, cup = P.Scene(fps=10), square("a"), square("cup", 1)
    s.add(a, cup)
    cup.attach_to(a)
    s.wait(.1)
    s.play(P.Transform(a, P.Group(ball(), square("b"))))
    with pytest.raises(DiagnosticError, match="SUBJECT_GEOMETRY_UNAVAILABLE"):
        s.to_wire()


@pytest.mark.parametrize("which", ["all", 0, 1])
def test_what_goes_along_with_a_group_that_is_matched_goes_the_way_of_all_of_it(which, film) -> None:
    s, cup = P.Scene(fps=10), square("cup", 0, 1)
    a = P.VGroup(square("a"), P.Circle(.2).shift(RIGHT))
    b = P.VGroup(square("b", 3), P.Triangle().scale(.3).shift(5 * RIGHT))  # one has a partner, one fades
    s.add(a, cup)
    cup.attach_to(a if which == "all" else a[which])
    far = b.get_center() - a.get_center()
    s.play(P.TransformMatchingShapes(a, b), run_time=.4)
    assert np.allclose(last(cup), far + UP) and np.allclose(film(s, "cup")[-1], far + UP, atol=1e-6)


@pytest.mark.parametrize("kind", [R, P.Transform])
@pytest.mark.parametrize("far", [(0, 0, 0), (2, 1, 0)])
@pytest.mark.parametrize("which", ["all", 0])
def test_what_goes_along_with_what_goes_as_one_shape_goes_the_way_of_the_whole(kind, far, which, film) -> None:
    """Of a part too, for there are no parts on the way; and where the two stand at one place it stays."""
    s, cup = P.Scene(fps=10), square("cup", 0, 1)
    a, b = P.VGroup(square("a"), P.Circle(.2).shift(RIGHT)), P.VGroup(P.Circle(.2), square("b", 1)).shift(far)
    b[1].shift(.4 * UP)  # so that the first part goes another way than the whole
    s.add(a, cup)
    cup.attach_to(a if which == "all" else a[0])
    to = b.get_center() - a.get_center() + UP
    s.play(kind(a, b, as_one=True), run_time=.4)
    if kind is R:
        assert np.allclose(last(cup), to, atol=1e-6)
    else:  # the parts it had are none any more, and nothing is read by one
        with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
            last(cup)
    assert np.allclose(film(s, "cup")[-1], to, atol=1e-6)
