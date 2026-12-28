"""What stands for an object at a moment, and who is in a group then (`timeline/members.py`), read from the built
frames: after `ReplacementTransform(a, b)` an action on `a`, or on a group that held it, reaches `b`."""

from __future__ import annotations

import json
import struct
import subprocess
import warnings
from types import SimpleNamespace

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.animation.remove import Remove
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.typeset import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures
from palladion.timeline.presence import OffScreenWarning

FPS = 10
R = P.ReplacementTransform


class Film:
    """Which keyed shapes are drawn in a frame of a built scene, and how far each has moved."""

    def __init__(self, pld_ir, s):
        b = pld_ir.build(s)
        assert b.returncode == 0, b.stderr
        self.exe, self.pkg = pld_ir.exe, str(pld_ir.tmp / "scene.pldn")
        dump = self._ask("dump", self.pkg)
        nodes = dump["composition"]["nodes"]
        self.entities = [nodes[e["node"]] for e in dump["entities"]]
        self.last = max(s["end"] for s in dump["baked"]["solved"]) - 1

    def _ask(self, *args):
        return json.loads(subprocess.run([self.exe, *args], capture_output=True, text=True, check=True).stdout)

    def drawn(self, frame: int) -> list:
        """What is drawn at `frame`, in order, each with its key."""
        return [{**d, "entity": self.entities[d["entity"]].get("key")}
                for st in self._ask("snapshot", self.pkg, "--frame", str(frame))["overlay"]["steps"] for d in st.get("draws", [])]

    def at(self, frame: int) -> dict:
        """`{key: (dx, dy)}` of what is seen at `frame`; a negative one counts from the last, -1."""
        frame = frame if frame >= 0 else self.last + 1 + frame
        world = self._ask("evaluate", self.pkg, "--frames", f"{frame}:{frame + 1}")["nodes"]
        out = {}
        for d in (d for st in self._ask("snapshot", self.pkg, "--frame", str(frame))["overlay"]["steps"]
                  for d in st.get("draws", [])):
            node = self.entities[d["entity"]]
            if "key" in node and struct.unpack(">f", bytes.fromhex(d.get("opacity", "f32:3f800000")[4:]))[0] > 0:
                m = [float.fromhex(v) for v in world[str(node["id"])]["world"]]
                out[node["key"]] = round(m[12], 3) + 0.0, round(m[13], 3) + 0.0
        return out


def shapes() -> SimpleNamespace:
    """Four keyed shapes side by side and two that are not on the scene yet."""
    a, b, c, d = (make(key=k).scale(.3).shift(x * P.RIGHT) for make, k, x in (
        (P.Square, "a", -3), (P.Circle, "b", -1), (P.Square, "c", 1), (P.Circle, "d", 3)))
    return SimpleNamespace(a=a, b=b, c=c, d=d, s=TL.Scene(fps=FPS))


def film(pld_ir, s, *items) -> Film:
    s.timeline = TL.Sequential(*items, TL.Wait(1))
    return Film(pld_ir, s)


STILL, UP, UP2 = (0., 0.), (0., 1.), (0., 2.)


# -- a group --------------------------------------------------------------------------------------
@pytest.mark.parametrize("added", ["the group", "its members"])
def test_a_group_moves_with_what_took_a_members_place(added, pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(*([g] if added == "the group" else [x.a, x.c]))
    assert film(pld_ir, x.s, R(x.a, x.b), g.animate.shift(P.UP)).at(-1) == {"b": UP, "c": UP}


@pytest.mark.parametrize("first", ["the replacement", "the other"])
def test_at_one_instant_the_replacement_comes_first(first, pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    its = [R(x.a, x.b), P.FadeOut(g)]
    f = film(pld_ir, x.s, TL.Parallel(*(its if first == "the replacement" else its[::-1])))
    assert set(f.at(4)) == {"b", "c"} and f.at(-1) == {}


def test_a_line_before_the_replacement_comes_before_it(pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    f = film(pld_ir, x.s, g.animate(run_time=0).shift(P.UP), R(x.a, x.b))
    assert f.at(-1) == {"b": STILL, "c": UP}


@pytest.mark.parametrize("beside", [P.Unwrite, P.Circumscribe, P.SpinInFromNothing])
def test_what_plays_beside_it_does_not_matter(beside, pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g, x.d)
    f = film(pld_ir, x.s, TL.Parallel(beside(x.d), R(x.a, x.b)), g.animate.shift(P.UP))
    assert {k: v for k, v in f.at(-1).items() if k in "abc"} == {"b": UP, "c": UP}


def test_a_group_of_groups_and_a_shape_with_parts(pld_ir) -> None:
    x = shapes()
    x.c.add(x.a)  # a square with a tag of its own beside it
    whole = P.VGroup(x.c, x.d)
    x.s.add(whole)
    f = film(pld_ir, x.s, R(x.a, x.b), whole.animate.shift(P.UP), x.c.animate.shift(P.UP))
    assert f.at(-1) == {"b": UP2, "c": UP2, "d": UP}


def test_members_that_go_over_one_after_another(pld_ir) -> None:
    x = shapes()
    old, new = P.VGroup(x.a, x.c), P.VGroup(x.b, x.d)
    x.s.add(old)
    f = film(pld_ir, x.s, P.LaggedStart(*(R(o, n) for o, n in zip(old, new)), lag_ratio=.3), old.animate.shift(P.UP))
    assert f.at(-1) == {"b": UP, "d": UP}


def test_an_animation_made_for_each_member_goes_by_what_stands_there(pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    f = film(pld_ir, x.s, R(x.a, x.b), P.LaggedStartMap(P.FadeOut, g))
    assert f.at(-1) == {}


def test_a_step_of_a_list_stays_that_step(pld_ir) -> None:
    """`steps[i]` goes on meaning step i: a group that holds the target already stays as it is."""
    x = shapes()
    steps = P.VGroup(x.a, x.b, x.c)
    x.s.add(x.a)
    f = film(pld_ir, x.s, R(steps[0], steps[1]), R(steps[1], steps[2]), steps.animate.shift(P.UP))
    assert f.at(-1) == {"c": UP}


def test_a_group_brought_back_has_what_it_had(pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    assert set(film(pld_ir, x.s, R(x.a, x.b), P.FadeOut(g), P.FadeIn(g)).at(-1)) == {"b", "c"}


ACTS = {"faded": lambda x, g: P.FadeOut(g), "with another": lambda x, g: P.FadeOut(P.Group(x.d, g)),
        "beside another": lambda x, g: P.FadeOut(g, x.d), "coloured": lambda x, g: g.animate.set_color(P.RED),
        "turned": lambda x, g: P.Rotate(g, 1.), "placed by": lambda x, g: x.d.animate.next_to(g, P.UP),
        "indicated": lambda x, g: P.Indicate(g, scale_factor=1.5), "flashed": lambda x, g: P.Flash(g),
        "circled": lambda x, g: P.Circumscribe(g), "one by one": lambda x, g: P.LaggedStartMap(P.FadeOut, g),
        "lagged": lambda x, g: P.FadeOut(g, lag_ratio=.5), "faded into": lambda x, g: P.FadeTransform(g, x.e),
        "matched": lambda x, g: P.TransformMatchingShapes(g, P.VGroup(P.Square(key="m"), P.Triangle(key="n"))),
        "transformed": lambda x, g: P.Transform(g, x.e.copy()), "replaced": lambda x, g: R(g, x.e)}


@pytest.mark.parametrize("act", ACTS)
def test_an_action_on_the_group_is_that_action_on_what_is_in_it(act, pld_ir) -> None:
    def drawn(named: bool) -> list:
        x = shapes()
        x.e = P.VGroup(P.Triangle(key="e"), P.Star(key="f")).shift(2 * P.UP)
        g = P.VGroup(x.a, x.c)
        x.s.add(g, x.d)
        f = film(pld_ir, x.s, R(x.a, x.b), ACTS[act](x, P.VGroup(x.b, x.c) if named else g))
        return [f.drawn(k) for k in range(0, f.last + 1, 3)]

    assert drawn(False) == drawn(True)


# -- at one moment ----------------------------------------------------------------------------------------
def middle(f, frame: int) -> dict:
    """`{key: x}`, the middle of each shape as it is drawn at `frame`, which is within a change of all of them."""
    def f32(x: str) -> float:
        return struct.unpack(">f", bytes.fromhex(x[4:]))[0]

    out = {}
    for d in f.drawn(frame):
        a, _, c, _, x, _ = (f32(v) for v in d["transform"]["m"])
        at = [a * f32(p["x"]) + c * f32(p["y"]) + x for p in d["geometry"]["value"]["points"]]
        out[d["entity"]] = round((min(at) + max(at)) / 2, 2)
    return out


@pytest.mark.parametrize("turned", [False, True])
def test_two_that_go_on_by_one_each_start_from_what_was_there(turned, pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.b)
    x.s.add(g)
    its = [R(x.a, x.b), R(x.b, x.c)]
    f = film(pld_ir, x.s, TL.Parallel(*(its[::-1] if turned else its)), g.animate.shift(P.UP))
    assert middle(f, 0) == {"a": -3., "c": -1.} and f.at(10) == {"b": STILL, "c": STILL}
    assert f.at(-1) == {"b": UP, "c": UP}


def test_two_change_places(pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.b)
    x.s.add(g)
    f = film(pld_ir, x.s, TL.Parallel(R(x.a, x.b), R(x.b, x.a)), g.animate.shift(P.UP), x.a.animate.shift(P.UP))
    assert middle(f, 0) == {"a": -3., "b": -1.} and f.at(-1) == {"a": UP2, "b": UP}


@pytest.mark.parametrize("first", ["the copy", "the replacement"])
def test_a_copy_that_begins_with_the_replacement_starts_from_what_was_there(first, pld_ir) -> None:
    x = shapes()
    x.s.add(x.a)
    its = [P.TransformFromCopy(x.a, x.c), R(x.a, x.b)]
    with warnings.catch_warnings():
        warnings.simplefilter("error", OffScreenWarning)
        f = film(pld_ir, x.s, TL.Parallel(*(its if first == "the copy" else its[::-1])))
    assert middle(f, 0) == {"b": -3., "c": -3.} and set(f.at(-1)) == {"b", "c"}


@pytest.mark.parametrize("named", ["a", "its group"])
def test_two_that_take_the_place_of_one_both_stand_for_it(named, pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.d)
    x.s.add(g)
    f = film(pld_ir, x.s, TL.Parallel(R(x.a, x.b), R(x.a, x.c)), (x.a if named == "a" else g).animate.shift(P.UP))
    assert f.at(10) == {"b": STILL, "c": STILL, "d": STILL} and f.at(-1) == {
        "b": UP, "c": UP, "d": STILL if named == "a" else UP}


def test_one_of_several_that_goes_elsewhere_at_the_same_time_is_refused(pld_ir) -> None:
    x = shapes()
    x.s.add(x.a, x.c)
    with pytest.raises(DiagnosticError, match="at the same time, one of them with more beside it"):
        film(pld_ir, x.s, TL.Parallel(R(x.a, x.b), R(P.VGroup(x.a, x.c), x.d)))


# -- a name -----------------------------------------------------------------------------------------
def test_the_old_name_means_what_took_its_place(pld_ir) -> None:
    x = shapes()
    x.s.add(x.a, x.c)
    f = film(pld_ir, x.s, R(x.a, x.b), x.a.animate.shift(P.UP), x.c.animate.next_to(x.a, P.UP, buff=1.), TL.Wait(1),
             R(x.a, x.d), P.FadeOut(x.a))
    assert f.at(20) == {"b": UP, "c": STILL} and f.at(35)["c"] == pytest.approx((-2., 2.6), abs=1e-3)
    assert set(f.at(45)) == {"c", "d"} and set(f.at(-1)) == {"c"}


def test_fading_out_the_old_name_fades_what_is_there(pld_ir) -> None:
    x = shapes()
    x.s.add(x.a)
    f = film(pld_ir, x.s, R(x.a, x.b), P.FadeOut(x.a))
    assert set(f.at(15)) == {"b"} and f.at(-1) == {}


def test_what_was_replaced_comes_back_by_its_name(pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    f = film(pld_ir, x.s, R(x.a, x.b), TL.Parallel(P.FadeOut(x.b), P.FadeIn(x.a)), g.animate.shift(P.UP),
             x.a.animate.shift(P.UP))
    assert f.at(-1) == {"a": UP2, "c": UP}


def test_there_and_back(pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    f = film(pld_ir, x.s, R(x.a, x.b), R(x.b, x.a), g.animate.shift(P.UP), x.b.animate.shift(P.UP))
    assert f.at(-1) == {"a": UP2, "c": UP}


def test_a_name_given_to_a_new_group_brings_that_object_back(pld_ir) -> None:
    x = shapes()
    x.s.add(x.a)
    f = film(pld_ir, x.s, R(x.a, x.b), P.FadeOut(x.b), P.FadeIn(P.VGroup(x.a, x.c)))
    assert set(f.at(-1)) == {"a", "c"}


def test_both_are_there_and_a_group_held_the_place(pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    with pytest.raises(DiagnosticError, match="The first is back, and the second is still there") as e:
        film(pld_ir, x.s, R(x.a, x.b), P.FadeIn(x.a), g.animate.shift(P.UP))
    assert e.value.code == "MANIM_FORM_UNSUPPORTED"
    for gone, left in ((x.b, {"a": UP, "c": UP}), (x.a, {"b": UP, "c": UP})):
        x.s.timeline = None
        assert film(pld_ir, x.s, R(x.a, x.b), P.FadeIn(x.a), P.FadeOut(gone), g.animate.shift(P.UP)).at(-1) == left


# -- several at once -----------------------------------------------------------------------------------
def test_a_group_that_held_all_of_them_has_what_came(pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c, x.d)
    x.s.add(g)
    f = film(pld_ir, x.s, R(P.VGroup(x.a, x.c), x.b), g.animate.shift(P.UP))
    assert f.at(-1) == {"b": UP, "d": UP}


def test_as_many_go_over_each_to_its_own(pld_ir) -> None:
    x = shapes()
    e = P.Dot(3 * P.DOWN, key="e")
    g = P.VGroup(x.a, e)
    x.s.add(g, x.c)
    f = film(pld_ir, x.s, R(P.VGroup(x.a, x.c), P.VGroup(x.b, x.d)), g.animate.shift(P.UP))
    assert f.at(-1) == {"b": UP, "d": STILL, "e": UP}


@pytest.mark.parametrize("what", ["a group", "a name"])
def test_what_held_a_part_of_them_is_refused_while_what_came_is_there(what, pld_ir) -> None:
    def build(*first):
        x = shapes()
        g = P.VGroup(x.a, x.d) if what == "a group" else x.a
        x.s.add(x.a, x.c, x.d)
        return film(pld_ir, x.s, R(P.VGroup(x.a, x.c), x.b), *(item(x) for item in first), g.animate.shift(P.UP))

    with pytest.raises(DiagnosticError, match="in the place of that and of more, all at once"):
        build()
    assert build(lambda x: P.FadeOut(x.b)).at(-1) == {"d": UP if what == "a group" else STILL}


def test_several_go_over_and_come_back(pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    f = film(pld_ir, x.s, R(P.VGroup(x.a, x.c), x.b), R(x.b, P.VGroup(x.a, x.c)), g.animate.shift(P.UP),
             x.a.animate.shift(P.UP))
    assert f.at(-1) == {"a": UP2, "c": UP}


# -- taking off ---------------------------------------------------------------------------------------
def test_removing_what_was_replaced_leaves_what_came_and_says_so(pld_ir) -> None:
    x = shapes()
    old = P.VGroup(x.a, x.c)
    x.s.add(old, x.d)
    with pytest.warns(OffScreenWarning, match="was replaced by .*, which stays: `scene.remove` that one"):
        f = film(pld_ir, x.s, R(x.a, x.b), Remove(x.a), TL.Wait(1), Remove(old))
    assert set(f.at(15)) == {"b", "c", "d"} and set(f.at(-1)) == {"d"}  # what a group holds goes with it


def test_removing_a_group_all_replaced_takes_nothing_off(pld_ir) -> None:
    x = shapes()
    old = P.VGroup(x.a)
    x.s.add(old)
    with pytest.warns(OffScreenWarning, match="which stays"):
        f = film(pld_ir, x.s, R(x.a, x.b), Remove(old))
    assert set(f.at(-1)) == {"b"}


def test_removing_both_says_nothing(pld_ir) -> None:
    x = shapes()
    x.s.add(x.a)
    with warnings.catch_warnings():
        warnings.simplefilter("error", OffScreenWarning)
        f = film(pld_ir, x.s, R(x.a, x.b), Remove(x.a, x.b))
    assert f.at(-1) == {}


# -- what draws something else until it ends -------------------------------------------------------------
@pytest.mark.parametrize("change", [P.FadeTransform, P.TransformMatchingShapes])
def test_after_a_change_that_draws_copies_a_group_has_what_came(change, pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    assert film(pld_ir, x.s, change(x.a, x.b), g.animate.shift(P.UP)).at(-1) == {"b": UP, "c": UP}


def test_an_action_that_overlaps_one_is_refused(pld_ir) -> None:
    x = shapes()
    g = P.VGroup(x.a, x.c)
    x.s.add(g)
    with pytest.raises(NotImplementedError, match="FadeTransform"):
        film(pld_ir, x.s, TL.Parallel(P.FadeTransform(x.a, x.b), g.animate.shift(P.UP)))


# -- what names it beside an action ------------------------------------------------------------------------
def test_a_move_along_the_old_name_goes_along_what_took_its_place(pld_ir) -> None:
    def moved(*first, along="p", beside=False):
        dot, p, q = P.Dot(key="dot"), P.Line(P.LEFT, P.RIGHT, key="p"), P.Line(P.UP, 3 * P.RIGHT, key="q")
        s = TL.Scene(fps=FPS)
        s.add(dot, p)
        path = {"p": p, "q": q}[along]
        move = P.MoveAlongPath(dot, path, rate_func=lambda t: t)
        its = [R(p, q), *(f(p) for f in first), move]
        f = film(pld_ir, s, *([TL.Parallel(*its)] if beside else its))
        return [f.at(k)["dot"] for k in (-15, -13, -11, -1)]

    assert moved() == moved(along="q")
    assert moved(lambda p: p.animate.shift(P.UP))[-1] == (3., 1.)  # where the path is by then
    with pytest.raises(NotImplementedError, match="another takes the place of while it plays"):
        moved(beside=True)


def test_a_group_takes_the_place_of_its_own_member(pld_ir) -> None:
    x = shapes()
    g, h = P.VGroup(x.a, x.b), P.VGroup(x.a, x.c)
    x.s.add(h)
    f = film(pld_ir, x.s, P.TransformMatchingShapes(x.a, g), h.animate.shift(P.UP), g.animate.shift(P.UP), x.a.animate.shift(P.UP))
    assert f.at(-1) == {"a": (0., 3.), "b": UP, "c": UP}


def test_a_text_is_faded_by_letters_under_the_name_it_took(pld_ir) -> None:
    x = shapes()
    x.s.add(x.a)
    text = P.Text("ab")
    x.s.timeline = TL.Sequential(P.FadeTransform(x.a, text), P.FadeOut(x.a, lag_ratio=1.))
    with using_measure_provider(FakeStructures()):
        x.s.to_wire()
        assert len(text.submobjects) == 2


def test_one_change_after_another_by_the_first_name(pld_ir) -> None:
    x = shapes()
    x.s.add(x.a)
    f = film(pld_ir, x.s, P.TransformMatchingShapes(x.a, x.b), P.TransformMatchingShapes(x.a, x.c),
             P.FadeTransform(x.a, x.d), x.a.animate.shift(P.UP))
    assert f.at(-1) == {"d": UP}


# -- what follows something, and what came into it ---------------------------------------------------
@pytest.mark.parametrize("how", ["replaced", "added", "by time", "by an updater"])
def test_a_layer_that_follows_something_takes_what_came_into_it_to_a_place_no_line_reads(pld_ir, how) -> None:
    x = shapes()
    layer = P.Layer(x.a, x.b)
    x.s.add(layer, x.d)
    if how == "by time":
        layer.shift((P.expr.time(), 0, 0))
    else:
        layer.always.next_to(x.d, P.UP)
    x.s.wait(.1)
    layer.add(x.c) if how == "added" else x.s.play(R(x.a, x.c), run_time=.1)
    if how in ("replaced", "added"):  # nothing has moved it yet
        assert x.c.get_x() == pytest.approx(1.)
        x.s.play(x.d.animate.shift(P.UP), run_time=.1)
    elif how == "by an updater":
        x.d.add_updater(lambda m, dt: m.shift(dt * P.UP))
        x.s.wait(.1)
    with pytest.raises(DiagnosticError, match="follows, in which it is since it came"):
        x.c.get_x()
    if how in ("replaced", "added"):
        x.s.wait(.1)
        moved = Film(pld_ir, x.s).at(-1)
        assert moved["c"] == moved["d"] == UP


@pytest.mark.parametrize("nested", [False, True])
def test_a_group_follows_something_from_a_line_after_one_of_its_members_was_replaced(pld_ir, nested) -> None:
    x = shapes()
    group = P.VGroup(P.VGroup(x.a) if nested else x.a, x.b)
    x.s.add(group, x.d)
    x.s.play(R(x.a, x.c), run_time=.1)
    group.always.next_to(x.d, P.UP)
    x.s.play(x.d.animate.shift(P.UP), run_time=.1)
    x.s.wait(.1)
    f = Film(pld_ir, x.s)
    (c, b), (was_c, was_b) = ([f.at(k)[key][1] for key in "cb"] for k in (-1, 1))
    assert (c, b) == pytest.approx((was_c + 1., was_b + 1.)) and was_c != 0.


def test_an_authors_own_item_takes_off_what_stands_for_what_it_names(pld_ir) -> None:
    from palladion.timeline import animation

    class Cut(animation.Animation):
        introducer, remover, suspend_mobject_updating = False, True, False

        def __init__(self, *mobjects):
            super().__init__(P.Group(*mobjects), run_time=0)
            self.gone = mobjects

        def removes(self):
            return self.gone

    x = shapes()
    group = P.VGroup(x.a, x.b)
    x.s.add(group, x.d)
    assert film(pld_ir, x.s, R(x.a, x.c), Cut(group)).at(-1).keys() == {"d"}
