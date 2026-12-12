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
from palladion.animation import updaters
from palladion.animation.updaters import WAITING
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
            for r in SL.run(SL.SceneList().add(*listed), SL.from_timeline(root))]


def _drawn(listed, made, *keys, before=None) -> dict:
    """Whether each of `keys`' nodes is drawn at each of ten frames (fps 10) of
    `Sequential(before, made, Wait(0.5))` with `listed` added, `before` a `Wait(0.5)`
    unless given (of 0.5 s, keyed "before"): the node and each of its ancestors visible on
    the wire (a node not on the wire is not drawn). `made` is keyed "r"."""
    before = Wait(0.5, key="before") if before is None else before
    s = _scene(*listed, timeline=Sequential(before, made, Wait(0.5, key="after")))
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


class _ModelStops(Exception):
    """V3's model stops on the scene: its table does not play `Remove` yet."""


def _waits_for_the_read(*items) -> None:
    """Raises what a `Remove` fell back on, where it is the read this base lacks or V3's
    model stopping for `Remove` itself (the joint test's two): its strict expected failure."""
    for r in items:
        why = r._as_given
        if isinstance(why, WAITING["on_lists"]):
            raise why
        if why is not None and "Remove is not a class the model plays" in str(why):
            raise _ModelStops(str(why))


@pytest.mark.xfail(strict=True, raises=(WAITING["on_lists"], _ModelStops),
                   reason="waits for c3/v3-model-table on trunk: Remove on the scene-list model's table, read "
                          "through V3's Compiler.on_lists")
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
    _waits_for_the_read(r, r2)
    assert one == {"f": [True] * 10}
    assert two == {"a": [True] * 10, "b": [True] * 10}


def test_past_a_model_stop_the_subjects_go_off_as_given():
    """Where the model stops at or before the `Remove` (an empty group, at whose begin
    Manim raises), or its read is missing, what the lists hold there is not known: the
    subjects go off as given, with their members, `f` with a `VGroup(f)` not on the lists
    (the named difference past a model stop)."""
    from palladion.timeline.composition import AnimationGroup

    f = _keyed("f")
    r = Remove(VGroup(f), key="r")
    got = _drawn([f], r, "f", before=AnimationGroup(run_time=0.5, key="before"))
    assert r._as_given is not None
    assert got == {"f": UP_TO_THE_REMOVE}


def _answering(monkeypatch, answer):
    """`updaters.on_lists` answered by `answer(compiler, handle, root children, the
    Remove)`, V3's shape: every item a played stand-in."""
    from palladion.animation import remove as R

    def read(compiler, handle):
        root = played(compiler.root_item)
        kids = [played(k) for k in root.items]
        me = next(k for k in kids if isinstance(k, Remove))
        return answer(compiler, handle, root, kids, me)

    monkeypatch.setattr(updaters, "on_lists", read)
    return R


def test_what_the_lists_hold_at_the_remove_is_what_goes_off(monkeypatch):
    """The read as V3 gives it for `g = VGroup(a, b)` listed and `Remove(a)`: `a` (and `g`,
    split) off at the `Remove`'s begin, `b` on to the end. `a` goes off, `b` stays drawn."""
    E, S, O = updaters.Edge, updaters.Span, updaters.OnLists
    a, b = _keyed("a"), _keyed("b")

    def answer(compiler, h, root, kids, me):
        on = E(kids[0], root, "begin")
        return O((S(on, E(me, me, "begin")),) if h is a else (S(on, None),), None)

    _answering(monkeypatch, answer)
    r = Remove(a, key="r")
    assert _drawn([VGroup(a, b)], r, "a", "b") == {"a": UP_TO_THE_REMOVE, "b": [True] * 10}
    assert r.removes() == (a,) and r._as_given is None


def test_a_subject_the_lists_do_not_hold_takes_nothing_off(monkeypatch):
    """The read as V3 gives it for `f` added alone and `Remove(VGroup(f))`: the wrapper
    never on, `f` on to the end. Nothing goes off: Manim's no-op."""
    E, S, O = updaters.Edge, updaters.Span, updaters.OnLists
    f = _keyed("f")

    def answer(compiler, h, root, kids, me):
        return O((S(E(kids[0], root, "begin"), None),) if h is f else (), None)

    _answering(monkeypatch, answer)
    r = Remove(VGroup(f), key="r")
    assert _drawn([f], r, "f") == {"f": [True] * 10}
    assert r.removes() == () and r._as_given is None


def test_a_stop_the_read_reports_before_the_remove_takes_the_subjects_as_given(monkeypatch):
    E, S, O = updaters.Edge, updaters.Span, updaters.OnLists
    f = _keyed("f")
    stop = updaters.ModelStops("an empty group at Wait", "the model stops: an empty group")

    def answer(compiler, h, root, kids, me):
        return O((S(E(kids[0], root, "begin"), updaters.STOPPED),) if h is f else (), stop)

    _answering(monkeypatch, answer)
    r = Remove(VGroup(f), key="r")
    assert _drawn([f], r, "f") == {"f": UP_TO_THE_REMOVE}
    assert r._as_given is stop


class _NoRead:
    """A compile without V3's read."""


def test_a_morph_asks_what_a_remove_takes_off_in_its_compile(monkeypatch):
    """A morph's plan may ask an earlier `Remove` before that item's own plan: it asks in its
    compile (`_removes_in`), not the item's answer as given."""
    asked = []
    real = Remove._removes_in

    def spy(self, compiler):
        asked.append(compiler)
        return real(self, compiler)

    monkeypatch.setattr(Remove, "_removes_in", spy)
    from palladion.morph.morphing import _taken_off_in

    a = Dot()
    r = Remove(a)
    sentinel = _NoRead()
    assert _taken_off_in(r, sentinel) is not None and asked == [sentinel]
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


@pytest.mark.xfail(strict=True, raises=(WAITING["on_lists"], _ModelStops),
                   reason="waits for c3/v3-model-table on trunk: Remove on the scene-list model's table, read "
                          "through V3's Compiler.on_lists")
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
        got.update((name, updaters.on_lists(compiler, h)) for name, h in (("g", g), ("a", a), ("b", b)))
        plan(self, compiler)

    monkeypatch.setattr(Remove, "_plan", asking)
    _scene(g, timeline=root).to_wire()
    stops = {name: str(x.stop) for name, x in got.items() if x.stop is not None}
    if stops:  # only the stop this test waits on; any other stop fails it
        assert all("Remove is not a class the model plays" in s for s in stops.values()), \
            f"the scene-list model stops for another cause: {stops}"
        raise _ModelStops(stops)
    kids = [played(k) for k in root.items]
    assert {name for name, x in got.items() if _on_during(x, kids, 0)} == {"g", "a", "b"}
    assert {name for name, x in got.items() if _on_during(x, kids, 2)} == {"b"}
