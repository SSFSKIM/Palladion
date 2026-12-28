"""A question changes nothing: a film is the same whatever its script asks on the way, whatever was built before it in the same process and whenever
Python throws that away."""

from __future__ import annotations

import gc
import weakref

import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.mobject import membership
from palladion.rig import holding  # by its whole name: `..holding` is another copy here, which knows of nothing that a hand has
from palladion.rig.reads import staged

from . import test_own_time as own
from .test_figure import girl
from .test_own_time import described, pytestmark  # noqa: F401
from .test_turnaround import view

R, CUP = "right hand", (-1, 2.39, 0)


def tuft(x=0.) -> P.Triangle:
    return P.Triangle(fill_color=P.RED, fill_opacity=1, stroke_width=0).scale(.4).move_to((x, 1.5, 0))


def carrying(s) -> list:
    """What hangs loose on one who takes a cup, and her head turns after it."""
    g, cup = girl(), P.Square(.12, key="cup").move_to(CUP)
    h = P.Head(*(view(a).add(tuft(), over=1.3, loose=P.Spring(2.4, .3)) for a in (0, .8, 1.57))).shift((3, 0, 0))
    s.add(P.Layer(g, h), cup)
    h.look_at((-3, 1, 0), head=.8)
    s.play(P.Act(g, {.4: {R: {"at": cup, "holds": cup}}, .8: {R: {"at": (-1, 2.9)}}}), h.animate.set("happy"), run_time=.8)
    h.look_at(cup, head=.8)
    s.play(g["left elbow"].animate.set_angle(1.), h.animate.set("sad"), run_time=.4)
    s.play(P.Act(g, {.4: {R: {"at": (-1.1, 2.4), "holds": None}}}), run_time=.4)
    s.wait(.4)
    return [cup, g, h]


def also(made, layered: bool = False):
    def film(s):
        things, play = made(s)
        s.add(*([P.Layer(*things)] if layered else things))
        play(s)
        s.wait(.5)

    film.__name__ = made.__name__
    return film


def built(film, about=None) -> P.Scene:
    """The film, with `about(k)` called before its k-th edit."""
    nth = [0]

    def told() -> None:
        nth[0] += 1
        about(nth[0])

    said, membership.CHANGES[:] = membership.CHANGES[:], [] if about is None else [told]
    try:
        film(s := P.Scene(fps=own.FPS))
        s.to_wire()
        return s
    finally:
        membership.CHANGES[:] = said


FILMS = [carrying, *map(also, (own.painted, own.haired, own.turned, own.marked))]


@pytest.mark.parametrize("film", FILMS, ids=lambda f: f.__name__)
def test_a_question_before_any_edit_changes_nothing(film, pld_ir, tmp_path) -> None:  # noqa: F811
    there = []  # the edits from which on anything is on the stage
    usual = described(pld_ir, tmp_path, built(film, lambda k: there.append(k) if staged() else None))
    assert "refused" not in usual and len(set(usual)) > 5

    def ask(at):
        return lambda k: [holding._own_points(h) for h in holding._family(staged())] if k == at else None

    some = there[:: -(-len(there) // 5)]
    assert [k for k in some if described(pld_ir, tmp_path, built(film, ask(k))) != usual] == []


def test_an_authors_question_changes_nothing(pld_ir, tmp_path) -> None:  # noqa: F811
    def film(asks: bool, looks: bool = True):
        s = P.Scene(fps=own.FPS)
        things, play = own.turned(s)
        ask = lambda: [h.get_center() for h in things] if asks else None  # noqa: E731
        ask()
        s.add(*things)
        ask()
        play(s)
        ask()
        if looks:
            things[0].look_at((3, 1, 0), head=.8)
        ask()
        s.play(things[0].animate.set("sad"), run_time=.5)
        s.wait(.5)
        return described(pld_ir, tmp_path, s)

    assert film(True) == (usual := film(False))
    without = film(False, looks=False)  # a look that a line says plainly after a play is there from that line on
    assert [a == b for a, b in zip(usual, without)] == [k < 5 for k in range(len(usual))]


def test_what_an_earlier_scene_leaves_changes_nothing(pld_ir, tmp_path) -> None:  # noqa: F811
    """What a hand held there goes in the midst of this one, as Python throws it away at a time of its own: here at each edit in turn from where the head is
    on the stage."""
    film, there = also(own.turned, layered=True), []  # in a layer the head is asked where it is with the rest of that
    usual = described(pld_ir, tmp_path, built(film, lambda k: there.append(k) if staged() else None))

    def earlier():
        s, g, cup = P.Scene(fps=own.FPS), girl(), P.Square(.12).move_to(CUP)
        s.add(g, cup)
        g.set_pose({R: {"at": CUP[:2], "holds": cup}})
        s.wait(.1)
        s.to_wire()
        return s, cup

    odd = []
    for at in there:
        left = [earlier()]
        cup = weakref.ref(left[0][1])
        gone = []

        def goes(k):
            if k == at:
                left.clear()
                gc.collect()
                gone.append(cup() is None)
            holding._about_to()

        if described(pld_ir, tmp_path, built(film, goes)) != usual:
            odd.append(at)
        assert gone == [True]
    assert odd == []


@pytest.mark.parametrize("at", [5, 11, 17])
def test_a_frame_by_itself_is_the_films_for_what_is_held_and_hangs_loose(at, pld_ir, tmp_path) -> None:  # noqa: F811
    film = lambda: built(carrying)  # noqa: E731
    assert described(pld_ir, tmp_path, film(), at) == [described(pld_ir, tmp_path, film())[at]]
