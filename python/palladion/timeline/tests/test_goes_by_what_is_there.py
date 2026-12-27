"""What goes by who is there: a loop over a group, its list of members, what follows it, and what goes along with something.
Each is a short film; where something lies is read from the built frames, and from the script where a line can ask."""

from __future__ import annotations

from types import SimpleNamespace

import numpy as np
import pytest

import palladion as P
from palladion import timeline as TL
from palladion.animation.attach import AttachRefused
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline.followers import FollowRefused
from palladion.timeline.members import WhichOne
from palladion.timeline.seats import SeatRefused

R, IN, OUT, UP = P.ReplacementTransform, P.FadeIn, P.FadeOut, P.UP


@pytest.fixture
def x():
    at = dict(a=-3, b=-1.5, c=0, d=1.5, e=3, m=5)
    return SimpleNamespace(s=P.Scene(fps=10), **{
        k: P.Square(.6, key=k, fill_opacity=1, stroke_width=0).move_to((v, 0, 0)) for k, v in at.items()})


@pytest.fixture
def ends(pld_ir, tmp_path):
    """Where the middle of each named square lies in the last frame."""
    def ask(s, names: str) -> list:
        ev = Evaluated(pld_ir.exe, s, tmp_path)
        its = [ev.points(k, len(ev.frames) - 1)[:, :2] for k in names]
        return [tuple(float(round(v, 3)) + 0. for v in (p.min(0) + p.max(0)) / 2) for p in its]

    return ask


def at(h) -> tuple:
    return tuple(float(round(v, 3)) + 0. for v in h.get_center()[:2])


# -- a group, gone through by a line --------------------------------------------------------------------
def test_a_loop_reaches_what_an_action_does(x, ends) -> None:
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    x.s.play(R(x.a, x.b))
    x.s.play(IN(x.a))
    with pytest.raises(WhichOne, match="either could be meant"):
        list(g)
    x.s.play(OUT(x.a))
    assert [*g] == [x.b, x.c] and g[0] is x.b and len(g) == 2 and g.get_family()[1:] == [x.b, x.c]
    for h in g:
        h.shift(UP)
    x.s.wait(.1)
    assert ends(x.s, "bc") == [(-1.5, 1.), (0., 1.)]


def test_a_loop_over_what_lost_a_part_with_more_is_refused(x) -> None:
    g = P.VGroup(x.a, x.d)
    x.s.add(g, x.c)
    x.s.play(R(P.VGroup(x.a, x.c), x.b))
    with pytest.raises(WhichOne, match="and of more, all at once"):
        list(g)


def test_the_list_of_members_stays_the_groups(x, ends) -> None:
    g = P.VGroup(x.a, x.c)
    its = g.submobjects
    x.s.add(g)
    x.s.play(R(x.a, x.b))
    assert its == [x.b, x.c]
    g.submobjects += [x.d]
    its.append(x.e)
    assert g.submobjects is its and its == [x.b, x.c, x.d, x.e]
    x.s.play(g.animate.shift(UP))
    x.s.wait(.1)
    assert [y for _, y in ends(x.s, "bcde")] == [1.] * 4


@pytest.mark.parametrize("wrapped", ["one", "both"])
def test_several_that_become_one_leave_the_groups_that_held_nothing_else(x, wrapped, ends) -> None:
    g = P.VGroup(P.VGroup(x.a), x.c if wrapped == "one" else P.VGroup(x.c), x.d)
    x.s.add(g)
    x.s.play(R(P.VGroup(x.a, x.c), x.b))
    assert [*g] == [x.b, x.d]
    x.s.play(g.animate.shift(UP))
    x.s.wait(.1)
    assert ends(x.s, "bd") == [(-1.5, 1.), (1.5, 1.)]


# -- what follows ---------------------------------------------------------------------------------------
def test_what_follows_goes_over_until_it_is_replaced_itself(x, ends) -> None:
    x.d.always.move_to(x.a)
    x.s.add(x.a, x.d)
    x.s.play(R(x.a, x.b))
    x.s.play(x.b.animate.shift(UP))
    x.s.wait(.1)
    x.s.play(R(x.d, x.m))
    x.s.wait(.1)
    assert ends(x.s, "d") == [(-1.5, 1.)]


@pytest.mark.parametrize("then", ["both are there", "the second left", "and is there again", "nobody sees it"])
def test_what_follows_a_group_of_which_one_came_back(x, then, ends) -> None:
    x.e.always.move_to(P.VGroup(x.a, x.c))
    x.s.add(x.a, x.c, x.e)
    x.s.play(R(x.a, x.b))
    if then == "nobody sees it":
        x.s.play(OUT(x.e))
    x.s.play(IN(x.a), *(() if then in ("both are there", "nobody sees it") else (OUT(x.b),)))
    if then == "and is there again":
        x.s.play(R(x.a, x.b))
    x.s.wait(.1)
    if then == "both are there":
        with pytest.raises(FollowRefused, match="either could be meant"):
            x.s.to_wire()
    elif then == "nobody sees it":
        x.s.to_wire()
    else:
        assert ends(x.s, "e") == [(-1.5 if then == "the second left" else -.75, 0.)]


@pytest.mark.parametrize("seen", [True, False])
def test_what_follows_a_layer_that_loses_its_last_part(x, seen) -> None:
    layer = P.Layer(x.a, x.c)
    x.d.always.move_to(layer)
    x.s.add(layer, x.d, x.e)
    x.s.wait(.2)
    if not seen:
        x.s.remove(x.d)
    layer.remove(x.a, x.c)
    x.s.wait(.2)
    if not seen:
        x.s.to_wire()
        return
    with pytest.raises(FollowRefused, match="takes the last of what it draws"):
        x.s.to_wire()


# -- what goes along ------------------------------------------------------------------------------------
@pytest.mark.parametrize("kept", [True, False])
def test_a_group_in_no_list_goes_along_from_the_start(x, kept, ends) -> None:
    g = P.VGroup(x.c, x.d) if kept else None
    x.s.add(x.a, x.c, x.d)
    (g or P.VGroup(x.c, x.d)).attach_to(x.a)
    x.d.detach()  # one alone
    x.s.play(x.a.animate.shift(UP))
    x.s.wait(.1)
    assert [at(x.c), at(x.d)] == ends(x.s, "cd") == [(0., 1.), (1.5, 0.)]


@pytest.mark.parametrize("by", ["another", "time"])
def test_where_it_goes_with_what_follows_is_not_known_to_a_line(x, by, ends) -> None:
    if by == "time":
        x.b.set_x(P.time())
    x.a.always.move_to(x.b)
    x.c.attach_to(x.a)
    x.s.add(x.a, x.b, x.c)
    if by == "time":
        x.s.wait(1)
    else:
        x.s.play(x.b.animate.shift(UP))
    x.c.detach()
    with pytest.raises(DiagnosticError, match="to a place that is not known here"):
        x.c.get_center()
    assert ends(x.s, "c") == [(1., 0.) if by == "time" else (0., 1.)]


@pytest.mark.parametrize("comes", ["joins", "takes a place"])
def test_what_comes_into_a_layer_that_goes_along(x, comes, ends) -> None:
    layer = P.Layer(x.c, x.d)
    x.s.add(x.a, layer)
    x.s.wait(.1)
    layer.attach_to(x.a)
    if comes == "joins":
        layer.add(x.b)
    else:
        x.s.play(R(x.c, x.b))
    x.s.play(x.a.animate.shift((0, 2, 0)))
    x.s.play(layer.animate.shift(UP))
    layer.detach()
    x.s.play(x.a.animate.shift(UP))
    x.s.wait(.1)
    assert at(layer) == (0., 3.)
    assert [at(x.b), at(x.d)] == ends(x.s, "bd") == [(-1.5, 3.), (1.5, 3.)]


@pytest.mark.parametrize("when", ["from the start", "before", "after", "by a line that has it follow", "let go before"])
def test_what_takes_a_part_of_what_goes_along_goes_with_it(x, when, ends) -> None:
    axes = P.Axes(x_range=[0, 2], y_range=[0, 2], x_length=2, y_length=2) if "line" not in when else P.Layer(x.c, x.d)
    old = x.c if "line" in when else axes.x_axis
    x.s.add(x.a, axes)
    if when != "from the start":
        x.s.wait(.1)
    if "line" in when:
        axes.always.move_to(x.a)
    elif when != "after":
        axes.attach_to(x.a)
    if when == "let go before":
        x.s.wait(.1)
        axes.detach()
    x.s.play(R(old, x.b))
    if when == "after":
        axes.attach_to(x.a)
    x.s.play(x.a.animate.shift((0, 2, 0)))
    x.s.wait(.1)
    assert ends(x.s, "b") == [(-1.5, 0. if when == "let go before" else 2.)]


@pytest.mark.parametrize("flat", ["the hand", "a layer as a part comes", "a layer it stands in"])
def test_what_has_no_size_has_no_place_to_go_by(x, flat) -> None:
    turned = {"rate_func": P.linear, "run_time": .4}
    if flat == "the hand":
        x.s.add(x.a, x.c)
        x.s.play(x.a.animate.stretch(0, 0))
        x.c.attach_to(x.a)
        x.s.play(x.a.animate.shift(UP))
        what, says = AttachRefused, "has no size at that moment"
    elif flat == "a layer as a part comes":
        layer = P.Layer(x.a)
        x.s.add(layer)
        x.s.wait(.2)
        x.s.play(layer.animate(**turned).stretch(-1, 0), TL.Sequential(TL.Wait(.2), R(x.a, x.d, run_time=.1)))
        what, says = SeatRefused, "has no size then"
    else:
        layer = P.Layer(x.c, x.d)
        x.s.add(x.a, layer)
        x.s.wait(.1)
        x.c.attach_to(x.a)
        x.s.play(layer.animate(**turned).stretch(-1, 0), x.a.animate.shift(UP))
        what, says = AttachRefused, "has no size on frame 3"
    with pytest.raises(what, match=says):
        x.s.to_wire()


def test_two_at_once_in_the_place_of_the_hand_are_refused(x) -> None:
    x.s.add(x.a, x.c)
    x.s.wait(.1)
    x.c.attach_to(x.a)
    x.s.play(R(x.a, x.d), R(x.a, x.e))
    with pytest.raises(AttachRefused, match="each goes its own way"):
        x.s.to_wire()


def test_with_a_group_that_changes_part_by_part_it_goes_as_they_do(x, pld_ir, tmp_path) -> None:
    g, h = P.VGroup(x.a.move_to((-3, 0, 0)), x.b.move_to((-1, 0, 0))), P.VGroup(x.d.move_to((3, 0, 0)), x.e.move_to((4, 0, 0)))
    x.s.add(g, x.c)
    x.s.wait(.1)
    x.c.attach_to(g)
    x.s.play(R(g, h, lag_ratio=1, rate_func=P.linear, run_time=1))
    x.s.wait(.1)
    ev = Evaluated(pld_ir.exe, x.s, tmp_path)
    middle = [(p[:, 0].min() + p[:, 0].max()) / 2 for p in (ev.points("c", k) for k in (1, 3, 6, 8, 11))]
    assert np.allclose(middle, [0., 1.2, 3., 4., 5.5], atol=1e-3)  # as the middle of the two goes: from -2 by 3 first, then by 2.5


def test_a_line_reads_a_changed_group_of_which_one_lies_in_a_layer(x, ends) -> None:
    held = P.Layer(x.a)
    x.s.add(held, x.c)
    x.c.attach_to(x.a)
    x.s.play(P.Transform(P.VGroup(x.a, x.c), P.VGroup(P.Square(.4).shift(P.UP), P.Square(.5).shift(P.DOWN))))
    held.scale(2)
    assert x.c.width == pytest.approx(1) and x.a.width == pytest.approx(.8)
