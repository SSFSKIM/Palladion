"""Who is on the screen, and in what order, in short films where several things come and go at once or one inside another:
read from the built frames, and from the script where that says it too."""

from __future__ import annotations

import warnings
from types import SimpleNamespace

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.ir.diagnostics import DiagnosticError

from .test_members import Film

R, IN, OUT = P.ReplacementTransform, P.FadeIn, P.FadeOut


@pytest.fixture
def x():
    made = {k: P.Square(.6, key=k, fill_opacity=1, stroke_width=0).move_to((n - 3, 0, 0)) for n, k in enumerate("abcdefg")}
    return SimpleNamespace(**made, s=P.Scene(fps=10))


def last(pld_ir, s) -> str:
    """The keys of what the last frame draws, from the back to the front."""
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        f = Film(pld_ir, s)
    return "".join(d["entity"] for d in f.drawn(f.last))


# -- who is there ---------------------------------------------------------------------------------
def test_what_a_line_adds_goes_when_it_is_replaced_at_that_very_moment(x, pld_ir) -> None:
    x.s.add(x.c)
    x.s.wait(1)
    x.s.add(x.a)
    x.s.play(R(x.a, x.b))
    x.s.wait(1)
    x.s.play(R(x.c, x.a), OUT(x.a))  # a means b still: the first one is off
    x.s.wait(1)
    assert last(pld_ir, x.s) == "b"


def test_what_is_replaced_as_it_is_added_does_not_go_on(x, pld_ir) -> None:
    x.a.add_updater(lambda m, dt: m.shift((0, dt, 0)))
    x.s.add(x.c)
    x.s.wait(1)
    x.s.add(x.a)
    x.s.play(R(x.a, x.b, suspend_mobject_updating=False))
    x.s.wait(1)
    x.s.add(x.a)
    x.s.wait(1)
    assert Film(pld_ir, x.s).at(-1)["a"][1] == pytest.approx(.9, abs=.02)


def test_a_group_of_which_one_is_off_is_there_by_the_other(x, pld_ir) -> None:
    g = P.VGroup(x.a, x.c)
    x.s.add(x.b)
    x.s.play(R(x.b, g))
    x.s.remove(x.c)
    x.s.wait(1)
    x.s.play(OUT(x.b))
    x.s.wait(1)
    assert last(pld_ir, x.s) == ""


def test_what_comes_back_before_it_is_gone_is_there(x, pld_ir) -> None:
    x.s.add(x.c, x.b)
    x.s.play(R(x.b, x.a))
    x.s.play(OUT(x.a, run_time=2), IN(x.a).at(1.5))
    x.s.wait(1)
    x.s.play(OUT(x.b))
    x.s.wait(1)
    assert last(pld_ir, x.s) == "c"


def test_a_departure_that_is_over_does_not_say_which_of_two_is_meant(x, pld_ir) -> None:
    g = P.VGroup(x.a, x.c)
    x.s.add(g, x.b)
    x.s.play(OUT(x.b))
    x.s.play(R(x.a, x.b))
    x.s.add(x.a)
    x.s.wait(1)
    with pytest.raises(DiagnosticError, match="either could be meant"):
        x.s.play(OUT(g))
        x.s.to_wire()


def test_one_that_is_leaving_is_not_meant(x, pld_ir) -> None:
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    x.s.play(R(x.a, x.b))
    x.s.play(OUT(x.b, run_time=2), TL.Sequential(TL.Wait(.5), IN(x.a), g.animate.shift(P.UP)))
    x.s.wait(1)
    assert Film(pld_ir, x.s).at(-1) == {"a": (0., 1.), "c": (0., 1.)}


# -- animations of the author's own -----------------------------------------------------------------
class Late(TL.Animation):
    """Says what it takes off once it is planned."""

    def _plan(self, compiler) -> None:
        super()._plan(compiler)
        self.off = (self.mobject,)

    def removes(self):
        return self.off


class AtItsEnd(TL.Animation):
    def introduces_at_end(self):
        return [(self.mobject, None)]


class Besides(TL.AnimationGroup):
    """A group that puts one object in the place of another beside what its members do."""

    def __init__(self, *members, puts):
        super().__init__(*members)
        self.puts = puts

    def replaces(self):
        return [*super().replaces(), self.puts]


def test_what_an_animation_says_once_it_is_planned_is_asked_then(x, pld_ir) -> None:
    x.s.add(x.a, x.c)
    x.s.timeline = TL.Sequential(Late(x.c), R(x.a, x.b), TL.Wait(1))
    assert last(pld_ir, x.s) == "b"


def test_what_is_said_too_late_of_one_that_is_replaced_is_refused(x) -> None:
    x.s.add(x.a, x.c)
    x.s.timeline = TL.Sequential(Late(x.a), R(x.a, x.b), TL.Wait(1))
    with pytest.raises(DiagnosticError, match="only once it is planned"):
        x.s.to_wire()


def test_what_comes_on_at_an_end_is_not_there_before(x, pld_ir) -> None:
    x.s.add(x.c)
    x.s.timeline = TL.Sequential(TL.Wait(1), TL.Parallel(AtItsEnd(x.a, run_time=2), R(x.c, x.a).at(1.5)), TL.Wait(1))
    f = Film(pld_ir, x.s)
    assert [d["entity"] for d in f.drawn(20)] == ["a"]


def test_what_comes_back_at_an_end_means_itself_again(x, pld_ir) -> None:
    x.s.add(x.a, x.c)
    x.s.timeline = TL.Sequential(R(x.a, x.b), AtItsEnd(x.a, run_time=2), OUT(x.b), OUT(x.a), TL.Wait(1))
    assert last(pld_ir, x.s) == "c"


@pytest.mark.parametrize("beside", ["an accent", "another replacement"])
def test_a_group_puts_one_in_the_place_of_another_itself(x, beside, pld_ir) -> None:
    x.s.add(x.a, x.c)
    inner = P.Indicate(x.c) if beside == "an accent" else R(x.c, x.d)
    x.s.timeline = TL.Sequential(TL.Wait(1), Besides(inner, puts=(x.b, x.a)), OUT(x.a), TL.Wait(1))
    assert last(pld_ir, x.s) == ("c" if beside == "an accent" else "d")


# -- what lies over what ------------------------------------------------------------------------------
SWAPS = {
    "either way round": (lambda x: [R(x.a, x.b), R(x.b, x.a)], "bcae"), "listed the other way": (lambda x: [R(x.b, x.a), R(x.a, x.b)], "bcae"),
    "in one": (lambda x: [R(P.VGroup(x.a, x.b), P.VGroup(x.b, x.a))], "bcae"), "one on": (lambda x: [R(x.a, x.b), R(x.b, x.d)], "bcde"),
    "one on, listed the other way": (lambda x: [R(x.b, x.d), R(x.a, x.b)], "bcde"),
    "round": (lambda x: [R(x.a, x.b), R(x.b, x.c), R(x.c, x.a)], "bace"),
    "round, listed the other way": (lambda x: [R(x.c, x.a), R(x.b, x.c), R(x.a, x.b)], "bace")}


@pytest.mark.parametrize("how", SWAPS)
def test_those_that_change_places_each_lie_where_the_other_lay(x, how, pld_ir) -> None:
    plays, order = SWAPS[how]
    x.s.add(x.a, x.c, x.b, x.e)
    x.s.play(*plays(x))
    x.s.wait(1)
    assert last(pld_ir, x.s) == order


@pytest.mark.parametrize("turned", [False, True])
def test_the_place_in_front_goes_over_and_the_depth_with_it(x, turned, pld_ir) -> None:
    x.a.set_z_index(2)
    x.s.add_foreground_mobject(x.a)
    x.s.add(x.c, x.b)
    its = [R(x.a, x.b), R(x.b, x.a)]
    x.s.play(*(its[::-1] if turned else its))
    x.s.add(x.d)
    x.s.wait(1)
    assert x.s.foreground_mobjects == [x.b] and x.b.z_index == 2
    assert last(pld_ir, x.s)[-1] == "b"


def test_two_that_change_places_in_two_lengths_are_refused(x) -> None:
    x.s.add(x.a, x.c, x.b)
    x.s.play(R(x.a, x.b, run_time=1), R(x.b, x.a, run_time=2))
    with pytest.raises(DiagnosticError, match="Give the two one length"):
        x.s.to_wire()


@pytest.mark.parametrize("taken, front, order", [("a", [], "cebd"), ("b", [], "cebd"), ("the group", [], "cbed"),
                                                 ("the scene", ["b"], "cedb")])
def test_out_of_the_foreground_by_what_a_name_means(x, taken, front, order, pld_ir) -> None:
    whole = taken == "the group"
    g = P.VGroup(x.a, x.e)
    x.s.add_foreground_mobject(g if whole else x.a)
    x.s.add(x.c, *(() if whole else (x.e,)))
    x.s.play(R(x.a, x.b))
    if taken == "the scene":
        x.s.remove(x.a)  # which was replaced: this takes nothing off
    else:
        x.s.remove_foreground_mobject({"a": x.a, "b": x.b, "the group": g}[taken])
    assert [m.node.key for m in x.s.foreground_mobjects] == front
    x.s.add(x.d)
    x.s.wait(1)
    assert last(pld_ir, x.s) == order


def test_each_of_a_group_has_the_depth_of_the_one_whose_place_it_takes(x, pld_ir) -> None:
    x.a.set_z_index(2)
    x.s.add(P.VGroup(x.a, x.c), x.e.set_z_index(1))
    x.s.play(R(P.VGroup(x.a, x.c), P.VGroup(x.b, x.d)))
    assert [m.z_index for m in (x.a, x.b, x.c, x.d)] == [2, 2, 0, 0]
    x.s.wait(1)
    assert last(pld_ir, x.s) == "deb"


@pytest.mark.parametrize("deep, z, order", [("a", 2, "eb"), ("c", 0, "be")])
def test_several_that_become_one_have_the_depth_of_the_first(x, deep, z, order, pld_ir) -> None:
    getattr(x, deep).set_z_index(2)
    x.s.add(P.VGroup(x.a, x.c), x.e.set_z_index(1))
    x.s.play(R(P.VGroup(x.a, x.c), x.b))
    assert x.b.z_index == z
    x.s.wait(1)
    assert last(pld_ir, x.s) == order


# -- in an object drawn as one ----------------------------------------------------------------------
LAYERS = {
    "one that joins is sent to the back": (lambda x, l: (l.add(x.b), x.b.set_order("back")), "bac"),
    "one that joins has a depth": (lambda x, l: (l.add(x.b), x.b.set_z_index(-1)), "bac"),
    "one that joins lies behind a part": (lambda x, l: (l.add(x.b), x.b.set_order(behind=x.a)), "bac"),
    "two that join are told apart": (lambda x, l: (l.add(P.VGroup(x.b, x.d)), x.s.wait(.1), x.d.set_order("back"), x.s.wait(.1),
                                                   x.a.set_order("front")), "dcba"),
    "one joins under a part that was sent elsewhere": (lambda x, l: (x.c.set_order("back"), l.insert(0, x.b), x.s.wait(.1),
                                                                     x.s.play(R(x.b, x.d))), "cda"),
    "one that takes a place is sent to the front": (lambda x, l: (x.s.play(R(x.a, x.b)), x.b.set_order("front")), "cb"),
    "one that takes a place has a depth": (lambda x, l: (x.s.play(R(x.a, x.b)), x.b.set_z_index(2)), "cb"),
    "one that takes a place lies over a part": (lambda x, l: (x.s.play(R(x.a, x.b)), x.b.set_order(in_front_of=x.c)), "cb"),
    "the place was at the front": (lambda x, l: (x.a.set_order("front"), x.s.wait(.1), x.s.play(R(x.a, x.b))), "cb"),
    "the place was over a part": (lambda x, l: (x.a.set_order(in_front_of=x.c), x.s.wait(.1), x.s.play(R(x.a, x.b))), "cb"),
    "the place was deeper": (lambda x, l: (x.a.set_z_index(3), x.s.wait(.1), x.s.play(R(x.a, x.b))), "cb"),
    "it has a depth of its own": (lambda x, l: (x.a.set_z_index(3), x.s.wait(.1), x.b.set_z_index(-1), x.s.play(R(x.a, x.b))), "bc"),
    "one becomes two": (lambda x, l: (x.s.play(R(x.a, P.VGroup(x.b, x.d))), x.b.set_order("front")), "dcb"),
    "there and back": (lambda x, l: (x.s.play(R(x.a, x.b)), x.s.play(R(x.b, x.a)), x.a.set_order("front")), "ca")}


@pytest.mark.parametrize("what", LAYERS)
def test_what_comes_into_a_layer_lies_among_its_parts(x, what, pld_ir) -> None:
    does, order = LAYERS[what]
    layer = P.Layer(x.a, x.c)
    x.s.add(layer)
    x.s.wait(.1)
    does(x, layer)
    x.s.play(layer.animate.shift(P.UP))
    x.s.wait(.2)
    assert last(pld_ir, x.s) == order


def test_each_of_several_takes_its_own_place_in_a_layer(x, pld_ir) -> None:
    layer = P.Layer(x.a, x.c, x.e)
    x.s.add(layer)
    x.s.play(R(P.VGroup(x.a, x.c), P.VGroup(x.b, x.d)))
    x.s.play(layer.animate.shift(P.UP))
    x.d.set_order("front")
    x.s.wait(.2)
    assert last(pld_ir, x.s) == "bed"


# -- in a layout -------------------------------------------------------------------------------------
@pytest.mark.parametrize("change", [R, P.FadeTransform, P.FadeTransformPieces])
@pytest.mark.parametrize("act", [lambda s, card, new: s.play(card.animate.layout(gap=1)), lambda s, card, new: card.layout(gap=1),
                                 lambda s, card, new: s.play(card.animate.add(new))], ids=["a play", "a line", "one more"])
def test_a_layout_that_sets_its_slots_again_has_none_for_what_took_an_items_place(x, change, act) -> None:
    card = P.Flex(x.a, x.b, x.c, gap=.2, direction="row")
    x.s.add(card)
    x.s.play(change(x.b, x.d))
    with pytest.raises(NotImplementedError, match="has no slot"):
        act(x.s, card, x.e)
        x.s.to_wire()


def test_nor_where_the_items_came_on_one_by_one(x) -> None:
    card = P.Flex(x.a, x.b, x.c, gap=.2, direction="row")
    x.s.play(IN(x.a), IN(x.b), IN(x.c))
    x.s.play(R(x.b, x.d))
    x.s.play(card.animate.layout(gap=1))
    with pytest.raises(NotImplementedError, match="has no slot"):
        x.s.to_wire()
