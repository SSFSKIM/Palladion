"""`Remove` (C3 V5): Manim's `Scene.remove(*mobjects)` at a time on the timeline, a leaf of
length 0 standing between two children of the scene's root `Sequential` that takes its
subjects off the scene's lists and suspends nothing. Pinned against Manim 0.20.1 through
a real `Scene`: after `self.remove(d)` between two waits, `d` is off `Scene.mobjects`
and its updater is not called; removing an object neither on the lists nor inside an
entry of them changes nothing. Presence is read off the wire (`wiremodel`): each frame,
whether the node and its ancestors are visible."""

from __future__ import annotations

from fractions import Fraction

import pytest

from palladion import Add, AddUpdater, Dot, Remove, VGroup
from palladion.animation import schedule
from palladion.core.properties import UNSET
from palladion.ir import schema_fb as fb
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline import scenelist as SL
from palladion.timeline.animation import played
from palladion.timeline.tests.wiremodel import Model

from .test_typeset_reveals import _in_succession, _spans
from .test_updater_emit import mover, placed, steps  # noqa: F401  (fixtures)
from .updater_seams import classing, emitting, hooks, suspending  # noqa: F401  (fixtures and theirs)


def _scene(*handles, timeline):
    s = Scene(fps=10)
    s.add(*handles)
    s.timeline = timeline
    return s


def _lists(listed, root) -> list:
    """Manim's scene list after each play of `root`, as V3's model on this base plays it
    (the objects Manim makes itself, a `Wait`'s empty mobject, left out)."""
    return [[m for m in r.mobjects if not isinstance(m, SL.Made)]
            for r in SL.run(SL.SceneList().add(*listed), SL.from_timeline(root, scene_adds=True))]


def _drawn(listed, made, *keys, before=None, after=()) -> dict:
    """Whether each of `keys`' nodes is drawn at each of ten frames (fps 10) of
    `Sequential(before, made, Wait(0.5), *after)` with `listed` added, `before` a
    `Wait(0.5)` unless given (of 0.5 s, keyed "before"): the node and each of its ancestors
    visible on the wire (a node not on the wire is not drawn). `made` is keyed "r"."""
    before = Wait(0.5, key="before") if before is None else before
    s = _scene(*listed, timeline=Sequential(before, made, Wait(0.5, key="after"), *after))
    model = Model(s.to_wire())
    spans = _spans(model, 10, _in_succession(model, 10, ("before", "r", "after")))
    P = fb.PropertyId

    def on(n, k) -> bool:
        while n >= 0:
            if model.value(n, P.Visible, k, spans, unset=UNSET[P.Visible])[0] <= 0:
                return False
            n = model.parents[n]
        return True

    return {key: [key in model.keys and on(model.node(key), k) for k in range(10)] for key in keys}


def _keyed(key):
    d = Dot()
    d.node.key = key
    return d


UP_TO_THE_REMOVE = [True] * 5 + [False] * 5


def test_remove_takes_its_subjects_off_and_puts_nothing_on():
    a, b = Dot(), Dot()
    r = Remove(a, b)
    assert tuple(r.removes()) == (a, b) and tuple(r.introduces()) == ()
    assert r.run_time == 0 and r.suspend_mobject_updating is False and r.changes() == []
    assert not getattr(type(r), "_no_play", False)


EMPTY = {
    Remove: r"^Remove\(\) names nothing, where Manim's scene\.remove\(\) is a no-op\. Name the mobjects to take "
            r"off: Remove\(m\)\.$",
    Add: r"^Add\(\) names nothing, where Manim's Add\(\) puts an empty Group on the scene, which draws nothing\. "
         r"Name the mobjects to put on: Add\(m\)\.$",
}


@pytest.mark.parametrize("cls", [Add, Remove])
def test_a_call_that_names_nothing_is_refused_and_the_remedy_builds(cls):
    """Manim 0.20.1, through a real `Scene`: `scene.remove()` changes nothing; `Add()` is an
    `Add` of an empty `Group`, which `self.play` puts on the scene (with a run time; of
    none, `play` raises for the zero run time)."""
    with pytest.raises(TypeError, match=EMPTY[cls]):
        cls()
    m = Dot()
    _scene(*([m] if cls is Remove else []), timeline=Sequential(Wait(0.5), cls(m), Wait(0.5))).to_wire()


def test_the_camera_frame_is_passed_over():
    """Manim's frame draws nothing, so a `Remove` of it takes nothing off; of it alone, the
    item does nothing."""
    s, d = Scene(fps=10), _keyed("d")
    frame = s.camera.frame
    alone = Remove(frame)
    assert alone.mobjects == () and tuple(alone.removes()) == () and alone._subjects_given == ()
    both = Remove(frame, d)
    assert both.mobject is d and both._subjects_given == (d,) and tuple(both.removes()) == (d,)
    assert _drawn([d], Remove(frame, key="r"), "d") == {"d": [True] * 10}
    e = _keyed("e")
    assert _drawn([e], Remove(frame, e, key="r"), "e") == {"e": UP_TO_THE_REMOVE}


@pytest.mark.parametrize("cls", [Add, Remove])
def test_the_subjects_as_given_are_kept_in_order(cls):
    """V3's model reads the subjects as written (`_subjects_given`), not the `Group` made of
    several."""
    a, b = Dot(), Dot()
    assert cls(a)._subjects_given == (a,)
    got = cls(b, a)._subjects_given
    assert len(got) == 2 and got[0] is b and got[1] is a


def test_the_lists_after_a_remove():
    a, b = Dot(), Dot()
    after = _lists([a, b], Sequential(Wait(0.5), Remove(a), Wait(0.5)))
    assert after[-1] == [b]


def test_the_subject_is_drawn_up_to_the_remove_and_not_after():
    a, b = _keyed("a"), _keyed("b")
    assert _drawn([a, b], Remove(a, key="r"), "a", "b") == {"a": UP_TO_THE_REMOVE, "b": [True] * 10}


def test_removing_an_object_not_on_changes_nothing(emitting):
    a, e = _keyed("a"), _keyed("e")
    root = Sequential(Wait(0.5), Remove(e), Wait(0.5))
    assert _lists([a], root)[-1] == [a]
    assert _drawn([a], Remove(e, key="r"), "a", "e") == {"a": [True] * 10, "e": [False] * 10}


def test_parity_a_subject_not_on_the_lists_takes_nothing_off():
    """Manim 0.20.1, through a real `Scene`, removes a subject only where it is on the
    lists, itself or inside a listed entry (`restructure_mobjects` without families): with
    `f` added alone, `self.remove(VGroup(f))` leaves `[f]`, `f` drawn; with `g = VGroup(a,
    b)` added, `self.remove(VGroup(a))` leaves `[g]`, `a` drawn. Here the same: what the
    lists hold at the `Remove` is what it takes off (`Compiler.on_lists`)."""
    f = _keyed("f")
    r = Remove(VGroup(f), key="r")
    one = _drawn([f], r, "f")
    a, b = _keyed("a"), _keyed("b")
    r2 = Remove(VGroup(a), key="r")
    two = _drawn([VGroup(a, b)], r2, "a", "b")
    assert r._as_given is None and r2._as_given is None
    assert one == {"f": [True] * 10}
    assert two == {"a": [True] * 10, "b": [True] * 10}


def test_where_the_model_does_not_reach_the_remove_the_subjects_go_off_as_given():
    """The model stops at an empty group before the `Remove` (Manim raises at its begin),
    so what the lists hold at the `Remove` is not known: the subjects go off as given, with
    their members, `f` with a `VGroup(f)` not on the lists (the named difference)."""
    from palladion.animation.remove import NOT_REACHED
    from palladion.timeline.composition import AnimationGroup

    f = _keyed("f")
    r = Remove(VGroup(f), key="r")
    got = _drawn([f], r, "f", before=AnimationGroup(run_time=0.5, key="before"))
    assert r._as_given == NOT_REACHED
    assert got == {"f": UP_TO_THE_REMOVE}


def test_a_model_stop_after_the_remove_leaves_its_answer():
    """The model stops at an empty group after the `Remove`, having reached it: `f` alone,
    `Remove(VGroup(f))` takes nothing off, as Manim's `self.remove` does nothing."""
    from palladion.timeline.composition import AnimationGroup

    f = _keyed("f")
    r = Remove(VGroup(f), key="r")
    got = _drawn([f], r, "f", after=(AnimationGroup(run_time=0.5),))
    assert r._as_given is None and r.removes() == ()
    assert got == {"f": [True] * 10}


def test_a_class_on_the_models_table_after_the_remove_leaves_its_answer():
    """`f` alone, `Remove(VGroup(f))`, then a `Create` (on the model's table): Manim's
    `self.remove` does nothing, so `f` stays drawn."""
    from palladion import Circle, Create

    f = _keyed("f")
    r = Remove(VGroup(f), key="r")
    got = _drawn([f], r, "f", after=(Create(Circle()),))
    assert r._as_given is None and got == {"f": [True] * 10}


def test_a_class_off_the_models_table_anywhere_takes_the_subjects_as_given():
    """A class off the model's table anywhere in the scene (`SpinInFromNothing`, after the
    `Remove`) stops the model before the timeline: what the lists hold at the `Remove` is
    not known, so the subjects go off as given, `f` with a `VGroup(f)` not on the lists
    (the named difference)."""
    from palladion import Circle, SpinInFromNothing
    from palladion.animation.remove import NOT_REACHED

    f = _keyed("f")
    r = Remove(VGroup(f), key="r")
    got = _drawn([f], r, "f", after=(SpinInFromNothing(Circle()),))
    assert r._as_given == NOT_REACHED and got == {"f": UP_TO_THE_REMOVE}


def test_removing_a_part_of_a_listed_owner_takes_it_and_the_other_subjects_off():
    """Manim 0.20.1: with `ax = Axes()` added, `self.remove(ax.x_axis)` splits `ax` into its
    other parts, so the x-axis is drawn no more and the y-axis still is. The model stops
    right after that removal (Manim's list then holds a part without its owner, which
    presence draws whole), having applied it: the x-axis's stretch on the lists, and an
    unrelated subject's of the same `Remove`, end at the `Remove`, which takes both off."""
    from palladion import Axes

    ax, d = Axes(key="ax"), _keyed("d")
    r = Remove(ax.x_axis, d, key="r")
    got = _drawn([ax, d], r, "x_axis", "y_axis", "d")
    off = {id(h) for h in r.removes()}
    assert r._as_given is None and {id(ax.x_axis), id(d)} <= off and id(ax.y_axis) not in off
    assert got == {"x_axis": UP_TO_THE_REMOVE, "y_axis": [True] * 10, "d": UP_TO_THE_REMOVE}


def test_a_remove_of_a_wrapper_leaves_the_listed_owner_to_the_owner_refusal():
    """`rows.json`'s `remove_wrapper_of_member`, through a full compile: with `g = VGroup(a,
    b)` listed, Manim's `self.remove(VGroup(a))` changes nothing, so `ReplacementTransform(a,
    t)` writes `t` into `g` and `FadeOut(g)` fades `t` and `b`, where the SDK's `g` still
    holds `a`: the fade is refused as any later use of an owner Manim's clean-up wrote into
    (`owners.refuse`). Replayed as a play, the `Remove` would first add `VGroup(a)`,
    dissolving `g`, and the fade would pass, fading `a` and `b`."""
    from palladion import FadeOut, Indicate, ReplacementTransform, Square, Triangle
    from palladion.timeline import owners as O

    a, b, t = Square(), Dot(), Triangle()
    g = VGroup(a, b)
    fade = FadeOut(g)
    s = _scene(g, timeline=Sequential(Indicate(g), Remove(VGroup(a)), ReplacementTransform(a, t), fade))
    with pytest.raises(O.OwnerRefused) as e:
        s.to_wire()
    assert e.value.item is fade and e.value.owner is g


WRAPPED = (r"^Remove\(.*\) at test_remove\.py:\d+ stands inside {0} at test_remove\.py:\d+\. Put Remove\(.*\) "
           r"between two children of the scene's root Sequential\.$")


@pytest.mark.parametrize("wrap", ["Parallel", "ChangeSpeed"])
def test_a_wrapped_remove_reaches_the_placement_refusal_not_the_owner_refusal(wrap):
    """The owner regression's scene with its `Remove` held by a `Parallel` of one play or a
    `ChangeSpeed`, neither of which the scene's root `Sequential` holds as an instant between
    plays: the owners' table does not replay it as `Scene.remove`, and the compile reaches
    the `Remove`'s own placement refusal."""
    from palladion import ChangeSpeed, FadeOut, Indicate, ReplacementTransform, Square, Triangle

    a, b, t = Square(), Dot(), Triangle()
    g = VGroup(a, b)
    rm = Remove(VGroup(a))
    held = Parallel(rm) if wrap == "Parallel" else ChangeSpeed(rm, speedinfo={0.5: 2.0})
    s = _scene(g, timeline=Sequential(Indicate(g), held, ReplacementTransform(a, t), FadeOut(g)))
    with pytest.raises(ValueError, match=WRAPPED.format(wrap)) as e:
        s.to_wire()
    assert type(e.value) is ValueError  # not `OwnerRefused`, a ValueError too


def test_removing_a_listed_groups_member_takes_it_off_and_leaves_the_rest_drawn():
    a, b = _keyed("a"), _keyed("b")
    r = Remove(a, key="r")
    assert _drawn([VGroup(a, b)], r, "a", "b") == {"a": UP_TO_THE_REMOVE, "b": [True] * 10}
    assert r.removes() == (a,)


def test_a_morph_asks_what_a_remove_takes_off_in_its_compile(monkeypatch):
    """A morph's plan may ask an earlier `Remove` before that item's own plan: it asks in its
    compile (`_removes_in`), not the item's answer as given."""
    asked = []

    def spy(self, compiler):
        asked.append(compiler)
        return ()

    monkeypatch.setattr(Remove, "_removes_in", spy)
    from palladion.morph.morphing import _taken_off_in

    a = Dot()
    r = Remove(a)
    sentinel = object()  # a compile
    assert _taken_off_in(r, sentinel) == [] and asked == [sentinel]
    assert _taken_off_in(Wait(0.5), sentinel) == [] and asked == [sentinel]


REFUSED = (r"^Remove\(<Dot>\) at test_remove\.py:\d+ stands inside Parallel at test_remove\.py:\d+\. Put "
           r"Remove\(<Dot>\) between two children of the scene's root Sequential\.$")


def test_a_remove_off_the_roots_sequential_is_refused_and_the_remedy_builds(emitting):
    d = Dot()
    with pytest.raises(ValueError, match=REFUSED):
        _scene(d, timeline=Sequential(Wait(0.5), Parallel(Remove(d), Wait(0.5)))).to_wire()
    d = Dot()
    _scene(d, timeline=Sequential(Wait(0.5), Remove(d), Wait(0.5))).to_wire()


def test_an_updater_on_a_removed_object_is_cut_at_the_remove(suspending, placed, steps):
    d = Dot()
    d.node.key = "d"
    root = Sequential(Wait(0.5), AddUpdater(d, mover()), Wait(0.5), Remove(d), Wait(0.5))
    _scene(d, timeline=root).to_wire()
    assert placed == [(Fraction(1, 2), 1)]


# -- with V3's scene-list model -----------------------------------------------------------

def _on_during(got, kids, i) -> bool:
    """Whether a `Compiler.on_lists` answer `got` has its handle on the lists while the
    root's child `kids[i]` plays."""
    def at(edge):
        return next(j for j, k in enumerate(kids) if k is edge.child), edge.at

    for span in got.spans:
        j, w = at(span.on)
        if j > i or (j == i and w != "begin"):
            continue
        if span.off is None:
            return True
        j, w = at(span.off)
        if j > i or (j == i and w == "end"):
            return True
    return False


def test_removing_a_listed_groups_member_compiles_to_manims_lists(monkeypatch):
    """Manim 0.20.1, through a real `Scene`: with `g = VGroup(a, b)` added, `self.remove(a)`
    between two waits leaves `[b]`, `g` dissolved into its other member. The compile's
    read of the lists (`on_lists`, asked at the `Remove`'s plan) says the same: `g`, `a`
    and `b` on while the first wait plays, only `b` while the last does."""
    a, b = Dot(), Dot()
    g = VGroup(a, b)
    root = Sequential(Wait(0.5), Remove(a), Wait(0.5))
    got, plan = {}, Remove._plan

    def asking(self, compiler):
        got.update((name, schedule.on_lists(compiler, h)) for name, h in (("g", g), ("a", a), ("b", b)))
        plan(self, compiler)

    monkeypatch.setattr(Remove, "_plan", asking)
    _scene(g, timeline=root).to_wire()
    assert all(x.stop is None for x in got.values())
    kids = [played(k) for k in root.items]
    assert {name for name, x in got.items() if _on_during(x, kids, 0)} == {"g", "a", "b"}
    assert {name for name, x in got.items() if _on_during(x, kids, 2)} == {"b"}
