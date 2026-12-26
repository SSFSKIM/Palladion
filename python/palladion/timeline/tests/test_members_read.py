"""What a line of a script reads and changes after another object took a member's place: names, groups and loops
(`timeline/members.py` as the script asks it). Every place that is read is where the film's last frame draws it."""

from __future__ import annotations

import warnings
from types import SimpleNamespace

import numpy as np
import pytest

import palladion as P
from palladion import DOWN, LEFT, RIGHT, UP
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline.presence import OffScreenWarning

R = P.ReplacementTransform


def script() -> SimpleNamespace:
    """`a` and `c` side by side in a group on the scene, `b` and `d` that are not on it."""
    a, c = P.Square(.6, key="a").shift(3 * LEFT), P.Square(.6, key="c").shift(LEFT)
    x = SimpleNamespace(s=P.Scene(fps=10), a=a, c=c, g=P.VGroup(a, c), b=P.Circle(.3, key="b").shift(2 * RIGHT + UP),
                        d=P.Circle(.2, key="d").shift(2 * DOWN))
    x.s.add(x.g)
    return x


def at(h) -> tuple:
    return tuple(round(float(c), 3) + 0. for c in h.get_center()[:2])


def moves(h) -> None:
    h.shift(UP)


# what is done after `x.s.add(x.g)`, and where `a`, `b`, `c`, `d` and `g` are read then
SCRIPTS = {
    "a name and its group": (lambda x: x.s.play(R(x.a, x.b)), dict(a=(2, 1), b=(2, 1), c=(-1, 0), g=(.5, .5))),
    "a play by the name, then by the group": (lambda x: [x.s.play(i) for i in (
        R(x.a, x.b), x.a.animate.shift(UP), x.g.animate.shift(UP))], dict(a=(2, 3), b=(2, 3), c=(-1, 1))),
    "a line by the name, then by the group": (lambda x: (x.s.play(R(x.a, x.b)), moves(x.a), moves(x.g)),
                                              dict(a=(2, 3), b=(2, 3), c=(-1, 1))),
    "what is placed by the name": (lambda x: (x.s.play(R(x.a, x.b)), x.d.next_to(x.a, RIGHT, buff=0), x.s.add(x.d)),
                                   dict(d=(2.5, 1))),
    "in turn in one play": (lambda x: x.s.play(P.Sequential(R(x.a, x.b), x.a.animate.shift(UP))), dict(a=(2, 2), b=(2, 2))),
    "beside it": (lambda x: x.s.play(R(x.a, x.b), x.g.animate.shift(UP)), dict(a=(2, 2), b=(2, 2), c=(-1, 1))),
    "one after another in one play": (lambda x: x.s.play(P.Sequential(R(x.a, x.b), R(x.b, x.d), x.a.animate.shift(UP))),
                                      dict(a=(0, -1), b=(0, -1), d=(0, -1))),
    "it leaves, and the name is the first again": (lambda x: (x.s.play(R(x.a, x.b)), x.s.play(P.FadeOut(x.b))),
                                                   dict(a=(-3, 0), b=(2, 1))),
    "the first comes back": (lambda x: [x.s.play(*i) for i in (
        [R(x.a, x.b)], [P.FadeOut(x.b), P.FadeIn(x.a)], [x.a.animate.shift(UP)])], dict(a=(-3, 1), b=(2, 1), g=(-2, .5))),
    "two take the place of one": (lambda x: (x.s.play(R(x.a, x.b), R(x.a, x.d)), moves(x.a)), dict(b=(2, 2), d=(0, -1), c=(-1, 0))),
    "one takes the place of both": (lambda x: (x.s.play(R(x.g[0:2], x.b)), moves(x.g)), dict(b=(2, 2), g=(2, 2))),
    "a group made later": (lambda x: (x.s.play(R(x.a, x.b)), moves(P.VGroup(x.a, x.c))), dict(b=(2, 2), c=(-1, 1))),
    "one that joins the group": (lambda x: (x.s.play(R(x.a, x.b)), x.g.add(x.d), moves(x.g)), dict(b=(2, 2), c=(-1, 1), d=(0, -1))),
    "pair by pair": (lambda x: (x.s.play(R(x.g, P.VGroup(x.b, x.d))), moves(x.g[0])), dict(a=(2, 2), b=(2, 2), c=(0, -2), d=(0, -2))),
    "a change that draws copies": (lambda x: (x.s.play(P.FadeTransform(x.a, x.b)), moves(x.g)), dict(b=(2, 2), c=(-1, 1))),
}


@pytest.mark.parametrize("name", SCRIPTS)
def test_a_line_reads_what_stands_there_and_so_does_the_film(name, pld_ir, tmp_path) -> None:
    x = script()
    does, places = SCRIPTS[name]
    does(x)
    read = {k: at(vars(x)[k]) for k in places}
    assert read == {k: tuple(map(float, p)) for k, p in places.items()}
    shown = [k for k in "abcd" if x.s._script.facts.on_stage(vars(x)[k])]
    now = {k: at(vars(x)[k]) for k in shown}
    x.s.wait(.1)
    film = Evaluated(pld_ir.exe, x.s, tmp_path, "film")
    for k in shown:
        p = film.points(k, len(film.frames) - 1)[:, :2]
        np.testing.assert_allclose((p.min(0) + p.max(0)) / 2, now[k], atol=2e-3)


def test_an_index_and_a_loop_give_what_stands_there() -> None:
    x = script()
    x.s.play(R(x.a, x.b))
    assert len(x.g) == 2 and x.g[0] is x.b and [*x.g] == [x.b, x.c]
    y = x.g.copy()
    assert at(y[0]) == (2., 1.) and type(x.a.copy()) is P.Circle
    x.g.remove(x.a)  # by the name of the one that it held
    assert [*x.g] == [x.c] and not x.s._script.facts.on_stage(x.b)


def test_what_is_drawn_as_one_keeps_its_index() -> None:
    s, a, b, c, d = P.Scene(fps=10), P.Square(1), P.Circle(.5).shift(2 * RIGHT + UP), P.Square(1).shift(LEFT), P.Circle(.5).shift(DOWN)
    k = P.Layer(a, c)
    s.add(k)
    for part, new in zip(k, (b, d)):
        s.play(R(part, new))
    assert k[0] is a and [*k] == [a, c] and at(k[0]) == (2., 1.) and at(k) == (1., 0.)


def test_its_place_in_the_depth_goes_over() -> None:
    x = script()
    x.a.z_index = 3
    x.s.play(R(x.a, x.b))
    assert x.b.z_index == 3
    x.a.z_index = 5
    assert (x.a.z_index, x.b.z_index) == (5, 5)


@pytest.mark.parametrize("does, said", [
    (lambda x: (x.s.play(R(x.a, x.b)), x.s.play(P.FadeIn(x.a)), at(x.g)), "could be meant. Name the two apart"),
    (lambda x: (x.s.play(R(P.VGroup(x.a, x.c), x.b)), at(x.a)), "in the place of that and of more, all at once"),
    (lambda x: (x.s.play(R(x.a, x.b, run_time=1).at(.5), x.a.animate.shift(UP)), at(x.b)), "nothing says which comes first")],
    ids=["both are there", "a part of what went", "no order"])
def test_a_line_that_cannot_know_which_is_meant_is_refused(does, said) -> None:
    with pytest.raises(DiagnosticError, match=said):
        does(script())


@pytest.mark.parametrize("back", [lambda x: x.s.play(R(x.b, x.a)), lambda x: x.s.play(P.FadeOut(x.b), P.FadeIn(x.a)),
                                  lambda x: (x.s.remove(x.b), x.s.add(x.a))], ids=["R(b, a)", "FadeIn(a)", "add(a)"])
def test_a_line_by_the_name_of_what_then_comes_back_warns(back) -> None:
    x = script()
    x.s.play(R(x.a, x.b))
    moves(x.a)
    with pytest.warns(OffScreenWarning, match=r"`shift` of <Square key='a'>.*is made to <Circle key='b'>.*brings the first back"):
        back(x)


def test_one_placed_by_its_name_once_it_is_that_again_says_nothing() -> None:
    x = script()
    x.s.play(R(x.a, x.b))
    moves(x.a)
    x.s.remove(x.b)
    moves(x.a)
    with warnings.catch_warnings():
        warnings.simplefilter("error", OffScreenWarning)
        x.s.play(P.FadeIn(x.a))
    assert at(x.a) == (-3., 1.) and at(x.b) == (2., 2.)
