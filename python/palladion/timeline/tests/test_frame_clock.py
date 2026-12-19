"""`Scene(frame_clock="manim")` (C3's frame-clock plan, part 1; owner V3): the option, Manim's
counts for the root children, the declaration pass and its reads, F2's refusals, F1's alpha
and the guard. Each refusal's remedy is applied as worded and built."""

from __future__ import annotations

import functools
import json
import re
from fractions import Fraction
from pathlib import Path

import numpy as np

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.mobject.handle import Mobject
from palladion.timeline.animation import Animation
from palladion.timeline.composition import AnimationGroup


def _compiler(monkeypatch, scene, refused: str | None = None):
    """The compiler of `scene`'s build, as the emitter's planning hook sees it; with
    `refused`, the build is refused by the frame-clock guard with that text in its message
    (the compiler is still returned: the declarations and bounds are made before the guard)."""
    got: list = []
    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(lambda compiler, _reached: got.append(compiler)))
    if refused is None:
        scene.to_wire()
    else:
        with pytest.raises(NotImplementedError, match=re.escape(refused)):
            scene.to_wire()
    return got[-1]


# -- the option ---------------------------------------------------------------------------

def test_the_option_is_exact_by_default_and_any_other_value_is_refused(monkeypatch) -> None:
    assert TL.Scene(fps=30).frame_clock == "exact"
    assert TL.Scene(fps=30, frame_clock="manim").frame_clock == "manim"
    with pytest.raises(ValueError, match=re.escape("Scene(frame_clock='Manim'): frame_clock is one of 'exact', "
                                                   "'manim'")):
        TL.Scene(fps=30, frame_clock="Manim")
    for clock in ("exact", "manim"):
        s = TL.Scene(fps=30, frame_clock=clock)
        s.timeline = TL.Sequential(P.FadeIn(P.Square()))
        assert _compiler(monkeypatch, s).frame_clock == clock


def test_wait_takes_manims_frozen_frame() -> None:
    assert TL.Wait(1).frozen_frame is None
    assert TL.Wait(1, frozen_frame=True).frozen_frame is True
    assert TL.Wait(1, frozen_frame=False).frozen_frame is False
    with pytest.raises(TypeError, match=re.escape("Wait(frozen_frame=1): True, False or None")):
        TL.Wait(1, frozen_frame=1)


@pytest.mark.parametrize("frozen", [True, False])
def test_frozen_frame_beside_other_animations_has_no_effect_under_the_option(frozen) -> None:
    """Manim ignores it on a Wait that is not played alone (frozen_in_group.out): the play
    builds to the bytes it builds to without the argument."""
    def wire(**kw):
        s = TL.Scene(fps=30, frame_clock="manim")
        s.timeline = TL.Sequential(TL.Parallel(TL.Wait(0.5, **kw), P.FadeIn(P.Square(key="sq"), run_time=0.25)))
        return s.to_wire()

    assert wire(frozen_frame=frozen) == wire()


@pytest.mark.parametrize("frozen", [True, False])
def test_frozen_frame_under_the_default_clock_is_refused_and_the_remedy_builds(frozen) -> None:
    """B8: never accepted and ignored. The remedy as worded: the option set, the same timeline."""
    def scene(**kw):
        s = TL.Scene(fps=30, **kw)
        s.timeline = TL.Sequential(P.FadeIn(P.Square()), TL.Wait(1, frozen_frame=frozen))
        return s

    with pytest.raises(ValueError, match=r"^Wait\(frozen_frame=" + str(frozen) + r"\) at .*test_frame_clock\.py:\d+: "
                       + re.escape("`Wait(frozen_frame=...)` takes effect only under Manim's frame clock; this scene "
                                   "uses the default clock. Set `Scene(frame_clock=\"manim\")`.") + "$"):
        scene().to_wire()
    scene(frame_clock="manim").to_wire()


# -- B2's counts and B3's declaration pass -------------------------------------------------

def _declaring(handle, declare) -> None:
    """A test-only declaration: `handle` declares through `declare(compiler)` in the pass
    (what V5's attach surface does from its records)."""
    handle._declare_steps = declare


def _counts(monkeypatch, scene) -> list:
    c = _compiler(monkeypatch, scene)
    kids, _ = c._root_children()
    return [c.frames(k) for k in kids if c._positive(k)]


R, G, B = P.PURE_RED, P.PURE_GREEN, P.PURE_BLUE
SOLID = {"fill_opacity": 1, "stroke_width": 0}


def _fractional_play_and_waits():
    """v10_composed.json's FractionalPlayAndWaits: a time-step updater on b between the two
    waits (`add_updater` after the first, `clear_updaters` after the second)."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square(side_length=1.0, color=R, **SOLID).move_to([-5.0, 2.0, 0])
    b = P.Square(side_length=1.0, color=G, **SOLID).move_to([-5.0, 0.0, 0])
    c = P.Rectangle(width=2.0, height=0.5, color=B, **SOLID).move_to([-4.5, -2.0, 0])
    s.add(a, b, c)
    stepped = TL.Wait(0.52)
    s.timeline = TL.Sequential(a.animate(run_time=0.52).shift(4 * P.RIGHT), TL.Wait(0.52), stepped,
                               c.animate(run_time=1.37, rate_func=P.linear).shift(6 * P.RIGHT), TL.Wait(0.25))
    _declaring(b, lambda compiler: compiler.declare_steps(b.node, (stepped, stepped)))
    return s


def _short_member_in_a_play():
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square(side_length=1.0, color=R, **SOLID).move_to([-5.0, 2.0, 0])
    b = P.Circle(radius=0.5, color=G, **SOLID).move_to([-5.0, 0.0, 0])
    c = P.Rectangle(width=2.0, height=0.5, color=B, **SOLID).move_to([0.0, -2.0, 0])
    s.add(a, b, c)
    s.timeline = TL.Sequential(TL.Parallel(a.animate(run_time=0.52).shift(4 * P.RIGHT),
                                           b.animate(run_time=1.3).shift(6 * P.RIGHT),
                                           c.animate(run_time=0.8, rate_func=P.linear).stretch(2.0, 0)),
                               TL.Wait(0.5))
    return s


def _time_step_across_plays():
    """Two time-step updaters attached before the first wait and never removed: one span
    from the scene's start to its end."""
    s = TL.Scene(fps=30, frame_clock="manim")
    tile = P.Square(side_length=0.8, color=G, **SOLID).move_to([-5.0, 0, 0])
    bar = P.Rectangle(width=2.0, height=0.3, color=B, **SOLID).move_to([-4.0, -2.0, 0])
    s.add(tile, bar)
    first = TL.Wait(0.5)
    s.timeline = TL.Sequential(first, bar.animate(run_time=1).shift(3 * P.RIGHT),
                               bar.animate(run_time=0.52).shift(0.8 * P.DOWN), TL.Wait(0.37), TL.Wait(1))
    _declaring(tile, lambda compiler: compiler.declare_steps(tile.node, (first, None)))
    return s


def test_frames_gives_the_counts_v10_registered(monkeypatch) -> None:
    """tests/parity/goldens/v10_composed.json (scenes/registry.py's CLOCK_SCENES `plays`)."""
    assert _counts(monkeypatch, _fractional_play_and_waits()) == [16, 15, 16, 42, 7]
    assert _counts(monkeypatch, _short_member_in_a_play()) == [39, 15]
    assert _counts(monkeypatch, _time_step_across_plays()) == [15, 30, 16, 12, 30]


def test_frames_gives_manims_counts_for_plays_and_for_a_wait_uncovered_and_covered(monkeypatch) -> None:
    """clock.out:168-176: plays of 23/30, 31/30 and 46/30 s; a 4.1 s wait, static and stepped."""
    d = P.Dot()
    s = TL.Scene(fps=30, frame_clock="manim")
    s.add(d)
    plays = [d.animate(run_time=r).shift(P.RIGHT) for r in (23 / 30, 31 / 30, 46 / 30)]
    static, stepped = TL.Wait(4.1), TL.Wait(4.1)
    s.timeline = TL.Sequential(*plays, static, stepped)
    _declaring(d, lambda compiler: compiler.declare_steps(d.node, (stepped, stepped)))
    c = _compiler(monkeypatch, s)
    assert [c.frames(p) for p in plays] == [24, 32, 47]
    assert (c.static(static), c.frames(static)) == (True, 122)
    assert (c.static(stepped), c.frames(stepped)) == (False, 123)
    assert [c.first_frame(x) for x in (*plays, static, stepped)] == [0, 24, 56, 103, 225]


def test_a_play_or_wait_shorter_than_a_frame_takes_one_and_a_child_of_no_length_none(monkeypatch) -> None:
    d = P.Dot()
    s = TL.Scene(fps=30, frame_clock="manim")
    s.add(d)
    short, wait, none = d.animate(run_time=0.01).shift(P.RIGHT), TL.Wait(0.02), P.Add(P.Square())
    s.timeline = TL.Sequential(short, none, wait)
    c = _compiler(monkeypatch, s)
    assert (c.frames(short), c.frames(wait), c.first_frame(wait)) == (1, 1, 1)
    with pytest.raises(ValueError, match="has no length: a root child of zero length takes no frame and has no count"):
        c.frames(none)


@pytest.mark.parametrize("frozen,covered,count", [(True, True, 15), (False, False, 16)])
def test_frozen_frame_overrides_the_span_test(monkeypatch, frozen, covered, count) -> None:
    """Q10 item 4: True makes a covered wait static, `int(d / (1/fps))` frames; False makes an
    uncovered one stepped, the `np.arange` count (0.52 s: 15 against 16)."""
    d = P.Dot()
    s = TL.Scene(fps=30, frame_clock="manim")
    s.add(d)
    w = TL.Wait(0.52, frozen_frame=frozen)
    s.timeline = TL.Sequential(d.animate.shift(P.RIGHT), w)
    if covered:
        _declaring(d, lambda compiler: compiler.declare_steps(d.node, (w, w)))
    c = _compiler(monkeypatch, s)
    assert (c.static(w), c.frames(w)) == (frozen, count)


def _waits(n: int):
    d = P.Dot()
    s = TL.Scene(fps=30, frame_clock="manim")
    s.add(d)
    return s, d


def test_a_declared_span_covers_both_its_ends_and_the_children_between(monkeypatch) -> None:
    s, d = _waits(5)
    w = [TL.Wait(0.5) for _ in range(5)]
    s.timeline = TL.Sequential(*w)
    _declaring(d, lambda compiler: compiler.declare_steps(d.node, (w[1], w[3])))
    c = _compiler(monkeypatch, s)
    assert [c.static(x) for x in w] == [True, False, False, False, True]


def test_q4s_move_is_made_inside_declare_steps(monkeypatch) -> None:
    """A start on a child of zero length moves to the next child of positive length, an end
    to the previous one; the caller passes the zero-length children as they are."""
    s, d = _waits(4)
    w = [TL.Wait(0.5) for _ in range(4)]
    on, off = P.Add(P.Square()), P.Add(P.Circle())  # zero-length children, as AddUpdater and RemoveUpdater are
    s.timeline = TL.Sequential(w[0], on, w[1], w[2], off, w[3])
    _declaring(d, lambda compiler: compiler.declare_steps(d.node, (on, off)))
    c = _compiler(monkeypatch, s)
    assert [c.static(x) for x in w] == [True, False, False, True]
    assert c._steps[id(d.node)][1] == [(2, 3)]


def test_a_span_empty_after_the_move_declares_nothing(monkeypatch) -> None:
    s, d = _waits(2)
    w = [TL.Wait(0.5) for _ in range(2)]
    on, off = P.Add(P.Square()), P.Add(P.Circle())
    s.timeline = TL.Sequential(w[0], on, off, w[1])
    _declaring(d, lambda compiler: compiler.declare_steps(d.node, (on, off)))
    c = _compiler(monkeypatch, s)
    assert [c.static(x) for x in w] == [True, True]
    assert id(d.node) not in c.__dict__.get("_steps", {})


def test_a_span_to_the_scenes_end_has_one_form(monkeypatch) -> None:
    """`end=None` and the same span ended at the last child are one span; a last child of zero
    length moves back."""
    seen = []
    for end in ("none", "last", "zero"):
        s, d = _waits(3)
        w = [TL.Wait(0.5) for _ in range(3)]
        tail = P.Add(P.Square())
        s.timeline = TL.Sequential(*w, tail)
        stop = {"none": None, "last": w[2], "zero": tail}[end]
        _declaring(d, lambda compiler, stop=stop: compiler.declare_steps(d.node, (w[1], stop)))
        c = _compiler(monkeypatch, s)
        seen.append((c._steps[id(d.node)][1], [c.static(x) for x in w], c._declared_over(d.node, w[2])))
    assert seen[0] == seen[1] == seen[2] == ([(1, 2)], [True, False, False], True)


def test_declare_steps_refuses_a_reversed_span_and_a_call_outside_the_pass(monkeypatch) -> None:
    s, d = _waits(2)
    w = [TL.Wait(0.5) for _ in range(2)]
    s.timeline = TL.Sequential(*w)
    _declaring(d, lambda compiler: compiler.declare_steps(d.node, (w[1], w[0])))
    with pytest.raises(ValueError, match=re.escape("declare_steps: the span starts at root child 2 (Wait) after it "
                                                   "ends at root child 1 (Wait)")):
        s.to_wire()
    del d._declare_steps
    c = _compiler(monkeypatch, s)
    with pytest.raises(RuntimeError, match="declare_steps is called outside the frame clock's declaration pass"):
        c.declare_steps(d.node, (w[0], w[1]))


def test_the_pass_runs_before_any_interval_and_a_waits_count_is_known_when_its_interval_is(monkeypatch) -> None:
    s, d = _waits(1)
    w = TL.Wait(0.52)
    s.timeline = TL.Sequential(d.animate.shift(P.RIGHT), w)
    seen = []

    def declare(compiler) -> None:
        seen.append((dict(compiler.intervals), compiler.frames(s.timeline.items[0])))
        with pytest.raises(RuntimeError, match=re.escape(
                "internal: frames of a wait is asked before the frame clock's declarations are closed (its count "
                "depends on whether a declared span covers it; ask it from Animation._plan on)")):
            compiler.frames(w)
        compiler.declare_steps(d.node, (w, w))

    _declaring(d, declare)
    c = _compiler(monkeypatch, s)
    assert seen == [({}, 30)]
    assert c.frames(w) == 16


def test_first_frame_answers_under_the_option_alone(monkeypatch) -> None:
    s = TL.Scene(fps=30)
    w = TL.Wait(0.5)
    s.timeline = TL.Sequential(w)
    c = _compiler(monkeypatch, s)
    with pytest.raises(ValueError, match=re.escape("first_frame answers under Scene(frame_clock=\"manim\") alone: "
                                                   "under the default clock the solve places the root children")):
        c.first_frame(w)
    assert c.frames(w) == 15  # Manim's count, beside the solve's length


def test_root_child_flattens_sequentials_reached_only_through_sequentials(monkeypatch) -> None:
    d, e = P.Dot(), P.Square()
    s = TL.Scene(fps=30, frame_clock="manim")
    s.add(d, e)
    a, b, x = d.animate.shift(P.RIGHT), e.animate.shift(P.UP), TL.Wait(0.5)
    par = TL.Parallel(a, b)
    s.timeline = TL.Sequential(TL.Sequential(x, TL.Sequential(par)))
    c = _compiler(monkeypatch, s)
    assert c._root_children()[0] == [x, par]
    assert [c.root_child(i) for i in (a, b, par, x, s.timeline)] == [par, par, par, x, x]
    assert c.first_frame(par) == 15
    lone, f = TL.Scene(fps=30), P.Dot()
    lone.add(f)
    anim = f.animate.shift(P.LEFT)
    lone.timeline = anim
    assert _compiler(monkeypatch, lone).root_child(anim) is anim


# -- child_bound: the read a declared span's mapping uses (V3's contract) -------------------

def _map_span(compiler, span):
    """The caller's mapping (V5's `_declare_steps`, V3's rule) of one `on_lists` span to
    `declare_steps`' `(start, end)`: each end its `Edge.child`, except an `on` at the child's
    end, which starts at the next child, and an `off` at the child's begin, which ends at
    the previous one; an `off` of None or STOPPED is the scene's end."""
    from palladion.timeline import listpresence as LP

    kids, _ = compiler._root_children()
    on, off = span
    start = on.child
    if compiler.child_bound(on) == "end":
        start = kids[kids.index(on.child) + 1]
    if off is None or off is LP.STOPPED:
        return start, None
    end = off.child
    if compiler.child_bound(off) == "begin":
        end = kids[kids.index(off.child) - 1]
    return start, end


def _declared_from_lists(handle, *waits):
    """A test-only declaration of `handle`'s updater over every span `on_lists` gives it,
    mapped through `child_bound` (`_map_span`); records each span's ends' bounds."""
    from palladion.timeline import listpresence as LP

    seen: list = []

    def declare(compiler) -> None:
        for span in compiler.on_lists(handle).spans:
            off = span.off if isinstance(span.off, LP.Edge) else None
            seen.append((compiler.child_bound(span.on), None if off is None else compiler.child_bound(off)))
            compiler.declare_steps(handle.node, _map_span(compiler, span))

    handle._declare_steps = declare
    return seen


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_child_bound_of_the_roots_begin_and_of_a_play_that_is_the_whole_child(monkeypatch, clock) -> None:
    s = TL.Scene(fps=30, frame_clock=clock)
    x, y = P.Square(), P.Circle()
    s.add(x)
    w0, w1, w2 = TL.Wait(0.5), TL.Wait(0.5), TL.Wait(0.5)
    fade_out, fade_in = P.FadeOut(x), P.FadeIn(y)
    s.timeline = TL.Sequential(w0, fade_out, w1, fade_in, w2)
    sx, sy = _declared_from_lists(x), _declared_from_lists(y)
    c = _compiler(monkeypatch, s)
    assert sx == [("begin", "end")] and sy == [("begin", None)]  # the root's begin; the plays' own edges
    # x from the root's begin to FadeOut's end: w0 covered, w1 not; y from FadeIn's begin on
    assert [c.static(w) for w in (w0, w1, w2)] == [False, True, False]


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_child_bound_of_a_parallel_branchs_begin(monkeypatch, clock) -> None:
    s = TL.Scene(fps=30, frame_clock=clock)
    y, z = P.Circle(), P.Triangle()
    w0, w1 = TL.Wait(0.5), TL.Wait(0.5)
    fade_in = P.FadeIn(y, run_time=0.5)
    par = TL.Parallel(fade_in, P.FadeIn(z, run_time=1))
    s.timeline = TL.Sequential(w0, par, w1)
    sy = _declared_from_lists(y)
    # under the option the short FadeIn writes y, which steps over the child: the guard's G2
    c = _compiler(monkeypatch, s, refused=None if clock == "exact" else "updater to the play's end")
    assert sy == [("begin", None)]
    assert c.child_bound(c.on_lists(y).spans[0].on) == "begin"
    assert [c.static(w) for w in (w0, w1)] == [True, False]


def test_child_bound_of_a_shorter_branchs_end_covers_the_child(monkeypatch) -> None:
    """Under the option a branch's end inside the child is None, so an `off` there covers the
    child; under the default clock every branch's end that is not the whole child is None."""
    for clock in ("manim", "exact"):
        s = TL.Scene(fps=30, frame_clock=clock)
        x, z = P.Square(), P.Circle()
        s.add(x, z)
        w0, w1 = TL.Wait(0.5), TL.Wait(0.5)
        fade_out = P.FadeOut(x, run_time=0.5)
        s.timeline = TL.Sequential(w0, TL.Parallel(fade_out, P.Indicate(z, run_time=1)), w1)
        sx = _declared_from_lists(x)
        # under the option the short FadeOut suspends x, which steps over the child: the guard's G2
        c = _compiler(monkeypatch, s, refused=None if clock == "exact" else "updater to the play's end")
        assert sx == [("begin", None)], clock
        assert [c.static(w) for w in (w0, w1)] == [False, True], clock


def test_child_bound_of_a_branch_as_long_as_the_child_ends_it(monkeypatch) -> None:
    """Under the option a branch whose frames are the child's ends at the child's end: an `on`
    there (a replacement's target) starts at the next child."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a, b, z = P.Square(), P.Circle(), P.Triangle()
    s.add(a, z)
    w0, w1 = TL.Wait(0.5), TL.Wait(0.5)
    swap = P.ReplacementTransform(a, b, run_time=1)
    s.timeline = TL.Sequential(w0, TL.Parallel(swap, P.Indicate(z, run_time=0.5)), w1)
    sb = _declared_from_lists(b)
    c = _compiler(monkeypatch, s)
    assert sb == [("end", None)]
    assert [c.static(w) for w in (w0, w1)] == [True, False]


def test_child_bound_of_a_succession_members_set_up_and_of_a_child_of_no_length(monkeypatch) -> None:
    from palladion.timeline import listpresence as LP

    s = TL.Scene(fps=30, frame_clock="manim")
    x, y = P.Square(), P.Circle()
    first, second = P.FadeIn(x, run_time=0.5), P.FadeIn(y, run_time=0.5)
    succession = P.Succession(first, second)
    none = P.Add(P.Triangle())
    w = TL.Wait(0.5)
    s.timeline = TL.Sequential(succession, w, none)
    c = _compiler(monkeypatch, s)  # the model stops at a mid-timeline Add; child_bound reads the tree alone
    assert c.child_bound(LP.Edge(succession, first, "setup")) == "begin"
    assert c.child_bound(LP.Edge(succession, second, "setup")) is None
    assert c.child_bound(LP.Edge(none, none, "begin")) == "begin"
    assert c.child_bound(LP.Edge(none, none, "end")) == "begin"
    s.timeline = TL.Sequential(TL.Wait(0.5), succession, w)
    sy = _declared_from_lists(y)
    c = _compiler(monkeypatch, s)
    assert sy == [(None, None)]  # on at the second member's set-up: inside the child, which it covers
    assert c.static(w) is False


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_child_bound_of_member_0s_set_up_is_its_successions_begin(monkeypatch, clock) -> None:
    """On an anchored branch (the default clock) the Succession's begin is not the child's, so
    its member 0's set-up is not either; on a plain branch it is."""
    from palladion.timeline import listpresence as LP

    s = TL.Scene(fps=30, frame_clock=clock)
    first, second = P.FadeIn(P.Square(), run_time=0.5), P.FadeIn(P.Circle(), run_time=0.5)
    succession = P.Succession(first, second)
    if clock == "exact":
        succession.at(0.25)
    par = TL.Parallel(succession, P.FadeIn(P.Triangle(), run_time=2))
    s.timeline = TL.Sequential(par)
    c = _compiler(monkeypatch, s)
    assert c.child_bound(LP.Edge(par, first, "setup")) == (None if clock == "exact" else "begin")


def test_child_bound_counts_a_wait_on_a_branch_as_a_play(monkeypatch) -> None:
    """A `Wait` beside other animations is part of their play, whose count is the play's
    (Manim's static count is a lone `Wait`'s): as long as the child, its end is the child's."""
    from palladion.timeline import listpresence as LP

    s = TL.Scene(fps=30, frame_clock="manim")
    wait, fade = TL.Wait(0.52), P.FadeIn(P.Square(), run_time=0.25)
    par = TL.Parallel(wait, fade)
    s.timeline = TL.Sequential(par)
    c = _compiler(monkeypatch, s)
    assert c.frames(par) == 16
    assert c.child_bound(LP.Edge(par, wait, "end")) == "end"
    assert c.child_bound(LP.Edge(par, fade, "end")) is None


# -- F2: what Manim's frame clock refuses, each remedy applied as worded ---------------------

CLOCK = "Manim's frame clock (Scene(frame_clock=\"manim\"))"


def _nesting(outer: str, inner: str) -> str:
    """The admitted-shapes refusal of a nesting (`Compiler._admitted_shapes`)."""
    return (re.escape(f"{outer} at ") + ".*" + re.escape(f" holds the {inner} at ") + ".*" + re.escape(
        f": this build does not yet draw this nesting under {CLOCK}. Use the default clock to build the scene today: "
        "drop frame_clock=\"manim\"."))


def _refused(scene, message: str, kind=NotImplementedError) -> None:
    with pytest.raises(kind, match="^" + message + "$"):
        scene.to_wire()


def _manim(*items, mobjects=()):
    s = TL.Scene(fps=30, frame_clock="manim")
    s.add(*mobjects)
    s.timeline = TL.Sequential(*items)
    return s


def test_f2_an_elastic_length_is_refused_and_a_fixed_one_builds() -> None:
    d = P.Dot()
    _refused(_manim(P.FadeIn(d, run_time=(1, 3))),
             r"FadeIn at .*test_frame_clock\.py:\d+ has an elastic run_time \(1, 3\): " + re.escape(
                 f"the solve stretches it, and under {CLOCK} every animation plays a fixed count of Manim's frames. "
                 "Give it a fixed run_time."))
    _manim(P.FadeIn(d, run_time=1)).to_wire()
    _refused(_manim(P.FadeIn(d), TL.Hold()), r"Hold\(\) at .*test_frame_clock\.py:\d+ is elastic: " + re.escape(
        f"the solve stretches it, and under {CLOCK} every child of the root Sequential plays a fixed count of "
        "Manim's frames. Write a Wait of the seconds it holds in its place."))
    _manim(P.FadeIn(d), TL.Wait(1)).to_wire()


def test_f2_at_is_refused_and_a_wait_of_the_gap_builds() -> None:
    d, e = P.Dot(), P.Square()
    _refused(_manim(P.FadeIn(d, run_time=1), P.FadeIn(e, run_time=1).at(2.0)),
             r"FadeIn at .*test_frame_clock\.py:\d+ " + re.escape(
                 f"is placed by .at(2.0), which the solve resolves; under {CLOCK} each child of the root Sequential "
                 "starts where the one before it ends. Remove the .at(...) and put a Wait of the gap before it."))
    _manim(P.FadeIn(d, run_time=1), TL.Wait(1), P.FadeIn(e, run_time=1)).to_wire()


def test_f2_until_is_refused_and_the_run_time_that_ends_it_there_builds() -> None:
    d, e = P.Dot(), P.Square()
    first = P.FadeIn(d, run_time=1)
    _refused(_manim(first, P.FadeIn(e, run_time=1).until(first.end)),
             r"FadeIn at .*test_frame_clock\.py:\d+ " + re.escape(
                 f"is ended by .until(FadeIn.end), which the solve resolves; under {CLOCK} every animation plays a "
                 "fixed count of Manim's frames. Remove the .until(...) and give it the run_time that ends it "
                 "there."))
    _manim(P.FadeIn(d, run_time=1), P.FadeIn(e, run_time=1)).to_wire()


def test_f2_a_narration_is_refused_and_the_default_clock_builds_it(tmp_path) -> None:
    from palladion.narration.tests.test_narration import FIXTURE, REQUEST, SPEC, fake_store

    def scene(**kw):
        s = TL.Scene(fps=30, **kw)
        s.lock_dir, s.blob_store = FIXTURE / "riemann.lock", fake_store(tmp_path / f"blobs{len(kw)}")
        s.timeline = TL.Sequential(s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC))
        return s

    _refused(scene(frame_clock="manim"), re.escape(f"the narration {REQUEST['id']!r} at ") + r".*test_frame_clock\.py:\d+"
             + re.escape(f" is a speech asset, whose length the build reads from the asset; {CLOCK} plays a "
                         "translation of Manim's scenes, each child of the root Sequential a fixed count of Manim's "
                         "frames. Build the narrated scene with the default clock: drop frame_clock=\"manim\"."))
    scene().to_wire()


def test_f2_a_sequential_below_a_parallel_is_refused_and_its_succession_builds() -> None:
    d, e, f = P.Dot(), P.Square(), P.Circle()
    _refused(_manim(TL.Parallel(TL.Sequential(P.FadeIn(d), P.FadeIn(e)), P.FadeIn(f, run_time=2))),
             r"the Sequential at .*test_frame_clock\.py:\d+ sits below a Parallel \(at .*test_frame_clock\.py:\d+\): "
             + re.escape(f"its later items begin after its root child does, and under {CLOCK} every animation of a "
                         "root child runs on Manim's progress from the child's start. Write it as "
                         "`Succession(FadeIn, FadeIn)`."))
    _manim(TL.Parallel(P.Succession(P.FadeIn(d), P.FadeIn(e)), P.FadeIn(f, run_time=2))).to_wire()


def test_f2_the_succession_remedy_writes_a_nested_parallel_as_an_animation_group() -> None:
    """Review finding 6: the remedy names the Succession (a Parallel inside is an AnimationGroup
    there, an `.animate` its subject's); that Succession holds a group, a nesting the admitted
    shapes refuse under the option, and it builds on the default clock."""
    def scene(fixed: bool, clock: str = "manim"):
        a, b, c, d = P.Dot(), P.Square(), P.Circle(), P.Triangle()
        inner = (P.AnimationGroup(P.FadeIn(a), P.FadeIn(b)) if fixed else TL.Parallel(P.FadeIn(a), P.FadeIn(b)),
                 c.animate.shift(P.RIGHT))
        first = P.Succession(*inner) if fixed else TL.Sequential(*inner)
        s = TL.Scene(fps=30, frame_clock=clock)
        s.add(c)
        s.timeline = TL.Sequential(TL.Parallel(first, P.FadeIn(d, run_time=3)))
        return s

    _refused(scene(False), r"the Sequential at .*test_frame_clock\.py:\d+ sits below a Parallel \(at .*\): "
             + re.escape(f"its later items begin after its root child does, and under {CLOCK} every animation of a "
                         "root child runs on Manim's progress from the child's start. Write it as "
                         "`Succession(AnimationGroup(FadeIn, FadeIn), Circle.animate)`."))
    _refused(scene(True), _nesting("Succession", "AnimationGroup"))
    scene(True, "exact").to_wire()


def test_f2_a_sequential_reached_only_through_sequentials_is_flattened_not_refused(monkeypatch) -> None:
    d, e = P.Dot(), P.Square()
    a, b = P.FadeIn(d, run_time=0.52), P.FadeIn(e, run_time=0.52)
    c = _compiler(monkeypatch, _manim(TL.Sequential(a, TL.Sequential(b))))
    assert [c.frames(x) for x in (a, b)] == [16, 16] and c.first_frame(b) == 16


# -- F1: Manim's alpha over the root child (B4), compared in evaluation ------------------

def _parity():
    """tests/parity's evaluation and V10's measurement rule (`measure.agree`)."""
    import sys
    from pathlib import Path

    here = Path(__file__).resolve().parents[4] / "tests" / "parity"
    for p in (str(here), str(here / "scenes")):
        if p not in sys.path:
            sys.path.insert(0, p)
    import evaluated
    import measure
    import registry

    return evaluated, measure, registry, here


def test_short_member_in_a_play_reads_as_manims_at_every_registered_frame(pld_ir) -> None:
    """The Pictures acceptance: v10_composed.json's ShortMemberInAPlay, built under the option,
    read by V10's rule (one pixel at 1080p) at each of its 54 registered frames."""
    import json

    evaluated, measure, registry, here = _parity()
    golden = next(c for c in json.loads((here / "goldens" / "v10_composed.json").read_text())["cases"]
                  if c["scene"] == "ShortMemberInAPlay")
    entry = registry.BY_NAME["ShortMemberInAPlay"]
    p = pld_ir.build(_short_member_in_a_play())
    assert p.returncode == 0, p.stderr
    package = pld_ir.tmp / "scene.pldn"
    assert pld_ir.spans()[-1][1:] == (0, golden["frames"]) or golden["frames"] == 54
    for frame, expected in zip(golden["registered"], golden["geometry"], strict=True):
        got = evaluated.quantities(evaluated.draws(pld_ir.exe, package, frame), entry["quantities"])
        for q, ours, manims in zip(entry["quantities"], got, expected, strict=True):
            where = f"frame {frame}, {q.get('name', q['colour'])}"
            assert (ours is None) == (manims is None), where
            if manims is not None:
                assert measure.agree(ours, manims), f"{where}: {measure.worst(ours, manims):.3f} px"


T30 = 1 / 30


def _centres(pld_ir, scene, frames) -> dict:
    """Each colour's draw's centre (x, y) at each frame, from evaluation."""
    evaluated, _, _, _ = _parity()
    p = pld_ir.build(scene)
    assert p.returncode == 0, p.stderr
    out: dict = {}
    for k in frames:
        for d in evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", k):
            if d["colour"] is not None and d["box"] is not None and d["opacity"] > 0:
                x0, y0, x1, y1 = d["box"]
                out.setdefault(d["colour"], []).append(((x0 + x1) / 2, (y0 + y1) / 2))
    return {c: np.array(v) for c, v in out.items()}


def _dot(colour, at=(0.0, 0.0, 0.0)):
    return P.Dot(point=list(at), color=colour)


def _sq(colour, at=(0.0, 0.0, 0.0)):
    return P.Square(side_length=0.5, color=colour, **SOLID).move_to(list(at))


def _moved(xy, start=None) -> np.ndarray:
    return xy - (xy[0] if start is None else np.asarray(start))


@pytest.mark.parametrize("label", ["t", "t*t"])
def test_snap_an_undecorated_rate_overshoots_in_the_play_and_shows_f1_on_the_next(pld_ir, label) -> None:
    """snap.py's scene (V10's `snap` case): a dot's 0.2 s leaf under f(t) = t or t*t beside a
    0.25 s leaf (8 frames), then a 0.1 s play. Its alpha is k T / 0.2 unclamped, so it
    overshoots at the play's last frame; the next play's first frame shows f(1) = 1."""
    f = (lambda t: t) if label == "t" else (lambda t: t * t)
    a, b, c = _dot(R), _sq(G, (0.0, -1.0, 0.0)), _sq(B, (0.0, -2.0, 0.0))
    s = _manim(TL.Parallel(a.animate(run_time=0.2, rate_func=f).shift(P.RIGHT),
                           b.animate(run_time=0.25).shift(P.UP)),
               c.animate(run_time=0.1).shift(P.UP), mobjects=(a, b, c))
    x = _moved(_centres(pld_ir, s, range(12))["red"])[:, 0]
    want = [f(k * T30 / 0.2) for k in range(8)] + [1.0] * 4
    np.testing.assert_allclose(x, want, atol=1e-5)
    assert x[7] > 1.0  # the overshoot (1.1667, 1.3611)


SUCCESSION_OUT = {  # succession.out: Manim's (x of a, x of b) at frames 0..8, 8 the next play's first frame
    "linear": [(0.0, 0.0), (0.303030303, 0.0), (0.606060606, 0.0), (0.909090909, 0.0), (1.0, 0.166666667),
               (1.0, 0.404761905), (1.0, 0.642857143), (1.0, 0.880952381), (1.0, 1.0)],
    "smooth": [(0.0, 0.0), (0.041997566, 0.0), (0.188216746, 0.0), (0.604105859, 0.0), (1.0, 0.256590111),
               (1.0, 0.724569864), (1.0, 0.926275608), (1.0, 0.988668179), (1.0, 1.0)],
}


@pytest.mark.parametrize("rate", sorted(SUCCESSION_OUT))
def test_a_succession_composes_from_its_alpha_on_the_plays_frames(pld_ir, rate) -> None:
    """succession.py's scene (V10's `succession` cases): a 0.11 s and a 0.14 s linear member in
    a 0.25 s play (8 frames), under a linear and a smooth group rate function."""
    a, b, c = _dot(R), _dot(G, (0.0, 1.0, 0.0)), _sq(B, (0.0, -2.0, 0.0))
    g = P.Succession(a.animate(run_time=0.11, rate_func=P.linear).shift(P.RIGHT),
                     b.animate(run_time=0.14, rate_func=P.linear).shift(P.RIGHT),
                     rate_func=P.linear if rate == "linear" else P.smooth)
    s = _manim(g, c.animate(run_time=0.1).shift(P.UP), mobjects=(a, b, c))
    got = _centres(pld_ir, s, range(9))
    xa, xb = _moved(got["red"])[:, 0], _moved(got["green"])[:, 0]
    np.testing.assert_allclose(np.stack([xa, xb], axis=1), SUCCESSION_OUT[rate], atol=1e-5)


def test_a_play_and_waits_shorter_than_a_frame_and_a_zero_length_member(pld_ir, monkeypatch) -> None:
    """V10's `subframe` case: a 0.02 s play, a 0.02 s static wait and a 0.02 s stepped wait, each
    one frame; then a group whose zero-length member shows its end from the group's first frame."""
    a, b = _dot(R), _dot(G, (0.0, -1.0, 0.0))
    static, stepped = TL.Wait(0.02), TL.Wait(0.02)
    group = P.AnimationGroup(a.animate(run_time=0, rate_func=P.linear).shift(P.UP),
                             b.animate(run_time=0.25, rate_func=P.linear).shift(P.RIGHT))
    s = _manim(a.animate(run_time=0.02, rate_func=P.linear).shift(P.RIGHT), static, stepped, group, TL.Wait(0.1),
               mobjects=(a, b))
    _declaring(b, lambda compiler: compiler.declare_steps(b.node, (stepped, stepped)))
    c = _compiler(monkeypatch, s)
    assert [c.frames(x) for x in (s.timeline.items[0], static, stepped, group)] == [1, 1, 1, 8]
    got = _centres(pld_ir, s, range(13))
    xa, ya = _moved(got["red"])[:, 0], _moved(got["red"])[:, 1]
    np.testing.assert_allclose(xa, [0.0] + [1.0] * 12, atol=1e-5)  # the play's one frame, then f(1)
    np.testing.assert_allclose(ya, [0.0] * 3 + [1.0] * 10, atol=1e-5)  # from the group's first frame (3)
    xb = _moved(got["green"])[:, 0]
    np.testing.assert_allclose(xb, [0.0] * 3 + [k * T30 / 0.25 for k in range(8)] + [1.0] * 2, atol=1e-5)


def test_a_lagged_group_in_a_play_that_is_not_whole_frames(pld_ir) -> None:
    """V10's `lagged` case: three linear 1 s shifts at lag 0.3 given run_time 0.55 s, 17 frames;
    each member's alpha clip(alpha_group · 1.6 − start, 0, 1), alpha_group = k T / 0.55."""
    a, b, c = _dot(R), _dot(G, (0.0, -1.0, 0.0)), _dot(B, (0.0, -2.0, 0.0))
    g = P.LaggedStart(*(m.animate(rate_func=P.linear).shift(P.RIGHT) for m in (a, b, c)), lag_ratio=0.3, run_time=0.55)
    s = _manim(g, TL.Wait(0.1), mobjects=(a, b, c))
    got = _centres(pld_ir, s, range(19))
    ag = np.array([k * T30 / 0.55 for k in range(17)] + [1.0, 1.0])
    want = np.clip(ag[:, None] * 1.6 - np.array([0.0, 0.3, 0.6])[None, :], 0.0, 1.0)
    for col, colour in enumerate(("red", "green", "blue")):
        np.testing.assert_allclose(_moved(got[colour])[:, 0], want[:, col], atol=1e-5)


def test_two_succession_members_on_one_object_as_builders_are_refused() -> None:
    """V10's `succession_one_object (absolute; part 1's acceptance case)` written with two `.animate`
    builders of one dot (move_to (1, 0) in 0.13 s, then move_to (0, 1) in 0.12 s): under the option
    two builders of one object are refused in any placement (C3's floor; the release's builders
    of one object share one target when both are made before the play, writers_partition.out 924,
    builders_order.out), so the case is no longer built here; under the default clock it builds."""
    for clock in ("manim", "exact"):
        a = _dot(R)
        g = P.Succession(a.animate(run_time=0.13, rate_func=P.linear).move_to([1.0, 0.0, 0.0]),
                         a.animate(run_time=0.12, rate_func=P.linear).move_to([0.0, 1.0, 0.0]))
        s = _manim(g, TL.Wait(0.1), mobjects=(a,))
        if clock == "manim":
            _refused(s, re.escape("AnimationBuilder at ") + ".*" + re.escape(
                " are two .animate builders of Dot in the play at ") + ".*")
        else:
            s.frame_clock = "exact"
            s.to_wire()


def test_two_succession_members_on_one_object_without_builders_are_refused() -> None:
    """The same acceptance case with no builder, along (0, 0)->(1, 0) in 0.13 s then (1, 0)->(0, 1)
    in 0.12 s of one dot: two members of one Succession on one object, refused under the option
    (C3's ruling, 2026-12-12)."""
    a = _dot(R)
    lin = P.linear
    g = P.Succession(P.MoveAlongPath(a, P.Line([0.0, 0.0, 0.0], [1.0, 0.0, 0.0]), run_time=0.13, rate_func=lin),
                     P.MoveAlongPath(a, P.Line([1.0, 0.0, 0.0], [0.0, 1.0, 0.0]), run_time=0.12, rate_func=lin))
    _refused(_manim(g, TL.Wait(0.1), mobjects=(a,)), _group_cowrite("MoveAlongPath", "MoveAlongPath", "Dot",
                                                                     "Succession"))


# -- succession()'s refusals under the option (limit (f)) ------------------------------------

def _swap(r):
    """A member that is not a value of its progress and removes nothing (row 5 refuses a remover before the
    last member)."""
    return P.SpringTo(P.Square(), (1.0, 0.0, 0.0), stiffness=100.0, damping=10.0, run_time=r)


def _fade(r):
    return P.FadeIn(P.Dot(), run_time=r)


def _succession(clock, *members):
    s = TL.Scene(fps=30, frame_clock=clock)
    s.add(*[m.mobjects[0] for m in members if isinstance(m, P.SpringTo)])  # what a `_swap` acts on
    s.timeline = TL.Sequential(P.Succession(*members))
    return s


def test_a_successions_elastic_length_or_anchored_member_meets_f2_first() -> None:
    """The default clock's two wordings (write the members in a Sequential) are never reached
    under the option: F2 refuses first, with a remedy that builds there."""
    s = TL.Scene(fps=30, frame_clock="manim")
    s.timeline = TL.Sequential(P.Succession(_fade(1), _fade(1), run_time=(1, 2)))
    _refused(s, r"Succession at .*test_frame_clock\.py:\d+ has an elastic run_time \(1, 2\): .* Give it a fixed "
                r"run_time\.")
    s.timeline = TL.Sequential(P.Succession(_fade(1), _fade(1), run_time=1))
    s.to_wire()
    _refused(_succession("manim", _fade(1), _fade(1).at(2.0)),
             r"FadeIn at .*test_frame_clock\.py:\d+ is placed by \.at\(2\.0\), .* Remove the \.at\(\.\.\.\) and put a "
             r"Wait of the gap before it\.")
    _succession("manim", _fade(1), TL.Wait(1), _fade(1)).to_wire()


def test_a_nested_group_whose_window_is_not_its_own_names_the_clock() -> None:
    """0.1 s members, a Succession in a Succession: a nesting, refused by the admitted shapes under
    the option; the remedy as worded, the default clock, builds it."""
    def members():
        return _fade(0.1), P.Succession(_fade(0.1), _fade(0.1)), _fade(0.1)

    _refused(_succession("manim", *members()), _nesting("Succession", "Succession"))
    _succession("exact", *members()).to_wire()


def test_a_member_not_a_value_of_its_progress_whose_window_is_not_its_own_names_the_clock() -> None:
    """23/30 s: 23 · (1/30) < 23/30 in floats, so Manim hands off a frame late (24, not 23)."""
    def members():
        return _fade(23 / 30), _swap(23 / 30), _fade(23 / 30)

    _refused(_succession("manim", *members()), re.escape(
        "SpringTo in Succession: under Manim's frame clock (Scene(frame_clock=\"manim\")) its window, "
        "frames 24 to 47 of the play, where Manim's progress hands off to it and from it, is not its own run time "
        "of 0.7666666666666667 s in whole frames from a frame, and its motion is not a value of its progress, so the "
        "group's clock cannot be applied to it. Use the default clock: drop frame_clock=\"manim\"."), TypeError)
    _succession("exact", *members()).to_wire()


def test_members_that_take_no_frame_and_fold_name_the_frame_and_the_property_to_reach() -> None:
    """No single edit builds every fold (a member given a frame is then judged by its window), so
    the refusal states the property; the test applies its plainest instance."""
    _refused(_succession("manim", _fade(1), _swap(0), _fade(0), _fade(1)), re.escape(
        "Succession: members 2 (SpringTo, run_time 0.0 s), 3 (FadeIn, run_time 0.0 s) take no frame of "
        "their own under Manim's frame clock (Scene(frame_clock=\"manim\")), whose frames are 1/30 s, so they "
        "finish at one frame in member order, and SpringTo is not a value of its progress, so its finish "
        "cannot be folded with the others into one step. Give SpringTo a window of its own: its whole "
        "run time on frames of the play, from a frame on."))
    # Why "at least one frame" is not the remedy: Succession(FadeIn(1), FadeIn(0.005),
    # ReplacementTransform(1/30), FadeIn(1/30), FadeIn(1)) gives the swap a frame, and its window
    # then starts inside one (the 0.005 s member before it), so it is refused as not own.
    _succession("manim", _fade(1), _swap(1), _fade(0), _fade(1)).to_wire()


# -- part 1's guard (G1-G3): a short item whose end would differ from Manim's play end ------

def _short(item, *beside, mobjects=()):
    """`item` beside a 1 s Indicate in one play (a Parallel at the root, 30 frames)."""
    s = TL.Scene(fps=30, frame_clock="manim")
    z = P.Triangle()
    s.add(z, *mobjects)
    s.timeline = TL.Sequential(TL.Parallel(item, P.Indicate(z, run_time=1), *beside))
    return s


def _guard_text(name: str, R_leaf: float, differs: str, manim: str) -> str:
    return (re.escape(f"{name} at ") + r".*test_frame_clock\.py:\d+" + re.escape(
        f" under Manim's frame clock (Scene(frame_clock=\"manim\")): {differs}. {name} lasts {R_leaf!r} s and its "
        f"play 1.0 s (30 frames); {manim}. Taking the remedy changes {name}'s length, so its frames move. Give "
        f"`{name}` its play's run time, `run_time=1.0`."))


def _followed_pair():
    a, b = P.Square(), P.Circle().shift(2 * P.RIGHT)
    a.always.next_to(b, P.UP)
    return a, b


def test_g1_a_short_item_on_an_object_that_follows_is_refused_and_the_remedy_builds() -> None:
    for r, ok in ((0.5, False), (1.0, True)):
        a, b = _followed_pair()
        s = _short(P.Indicate(a, run_time=r), mobjects=(a, b))
        if ok:
            s.to_wire()
            continue
        _refused(s, _guard_text("Indicate", 0.5, "what Square follows and Indicate does not write would follow "
                                "again from Indicate's end, while what it writes holds",
                                "Manim keeps Square, rebuilt by always_redraw or written through a captured "
                                "name, frozen until the play ends"))


def test_g1_holds_under_the_default_clock() -> None:
    a, b = _followed_pair()
    s = TL.Scene(fps=30)
    z = P.Triangle()
    s.add(z, a, b)
    s.timeline = TL.Sequential(TL.Parallel(P.Indicate(a, run_time=0.5), P.Indicate(z, run_time=1)))
    s.to_wire()


def test_g2_a_step_declared_over_the_child_on_what_a_short_item_writes_is_refused(monkeypatch) -> None:
    for r in (0.5, 1.0):
        c = P.Circle()
        _declared_from_lists(c)
        s = _short(P.Indicate(c, run_time=r), mobjects=(c,))
        if r == 1.0:
            _compiler(monkeypatch, s)
            continue
        _refused(s, _guard_text("Indicate", 0.5, "Circle's step would part from Manim's at Indicate's end",
                                "Manim runs Circle's updater to the play's end"))


def test_g2_a_property_declared_stepped_below_what_a_short_item_writes_is_refused(monkeypatch) -> None:
    """`stepped` on a member of the written group's family (G2: the node or below it)."""
    for r in (0.5, 1.0):
        dot = P.Dot()
        group = P.VGroup(dot, P.Square())
        s = _short(P.Indicate(group, run_time=r), mobjects=(group,))
        monkeypatch.setattr(Mobject, "_plan_updaters",
                            staticmethod(lambda compiler, _reached, n=dot.node: compiler.stepped(n, "opacity")))
        if r == 1.0:
            s.to_wire()
            continue
        _refused(s, _guard_text("Indicate", 0.5, "Dot's step would part from Manim's at Indicate's end",
                                "Manim runs Dot's updater to the play's end"))


def test_g3_a_short_remover_still_drawn_at_its_end_is_refused() -> None:
    """`FadeOut` under `there_and_back` ends where it began, fully drawn: the plain-class mark
    would be unsound (section 4)."""
    for r in (0.5, 1.0):
        x = P.Square()
        s = _short(P.FadeOut(x, run_time=r, rate_func=P.there_and_back), mobjects=(x,))
        if r == 1.0:
            s.to_wire()
            continue
        _refused(s, _guard_text("FadeOut", 0.5, "Square would leave the screen at FadeOut's end, still drawn",
                                "Manim keeps Square on screen to the play's end"))


def test_g3_a_short_fade_out_that_ends_invisible_builds() -> None:
    x = P.Square()
    assert P.FadeOut(x)._ends_invisible() and not P.FadeOut(x, rate_func=P.there_and_back)._ends_invisible()
    assert not P.FadeOut(x, reverse_rate_function=True)._ends_invisible()
    assert not P.FadeIn(x)._ends_invisible()
    k = P.ValueTracker(1)  # a rate whose value at 1 is an expression, not a number (V5's owner read, PR #332)
    assert not P.FadeOut(x, rate_func=lambda t: t * k.get_value())._ends_invisible()
    _short(P.FadeOut(x, run_time=0.5), mobjects=(x,)).to_wire()


def test_g3_a_short_fade_out_whose_rate_reads_a_tracker_is_refused_by_the_guard() -> None:
    """V5's owner read (PR #332): a rate function that reads a tracker traces, so the compile's
    rate check passes it, but its value at 1 is an expression, not a number. The exemption does
    not hold there (`_ends_invisible` is False), so G3 refuses the short remover by name, where
    the build used to stop at the expression's own error from an SDK line the author never wrote."""
    x, k = P.Square(), P.ValueTracker(1)
    fade = P.FadeOut(x, run_time=0.5, rate_func=lambda t: t * k.get_value())
    _refused(_short(fade, mobjects=(x, k)), _guard_text("FadeOut", 0.5, "Square would leave the screen at FadeOut's end, still drawn",
                                                     "Manim keeps Square on screen to the play's end"))


def test_g3_a_short_replacement_is_refused_and_the_remedy_builds() -> None:
    for r in (0.5, 1.0):
        a = P.Square()
        s = _short(P.ReplacementTransform(a, P.Circle(), run_time=r), mobjects=(a,))
        if r == 1.0:
            s.to_wire()
            continue
        _refused(s, _guard_text("ReplacementTransform", 0.5, "Circle would come on screen at "
                                "ReplacementTransform's end", "Manim puts Circle on screen when the play ends"))


def _short_succession(play: float, members):
    """A Succession beside an Indicate of `play` s, in one play at the root."""
    s = TL.Scene(fps=30, frame_clock="manim")
    z, x = P.Triangle(), P.Square()
    s.add(z, x)
    succ = P.Succession(*members(x))
    s.timeline = TL.Sequential(TL.Parallel(succ, P.Indicate(z, run_time=play)))
    return s, succ


def _fade_pair(a, b):
    """A FadeIn, then a member that places its object in the paint order at its end (no remover: a Wait
    appended after a remover would leave it before the last member, which row 5 refuses)."""
    return lambda x: (P.FadeIn(P.Dot(), run_time=a), _PlacesAtEnd(x, b))


def _succession_text(R_leaf, play, N, end: str, removes: bool = False) -> str:
    differs, manim = (("Square would leave the screen at Succession's end, still drawn",
                       "Manim keeps Square on screen to the play's end") if removes else
                      ("Square would take its paint order at Succession's end",
                       "Manim places Square in the paint order when the play ends"))
    return (r"Succession at .*test_frame_clock\.py:\d+" + re.escape(
        f" under Manim's frame clock (Scene(frame_clock=\"manim\")): {differs}. Succession lasts {R_leaf!r} s and its "
        f"play {play!r} s ({N} frames); {manim}. {end}"))


def test_g3_on_a_succession_ending_in_a_remover_offers_no_wait() -> None:
    """A short Succession whose last member removes (here FadeOut under there_and_back, drawn at its end) is
    refused for its end (G3) with no Wait to append: a Wait after the remover leaves it before the last
    member, which the admitted shapes refuse (row 5: the release keeps it removed from its hand-off on).
    With FadeOut the clean-up cut refuses first (its Succession is shorter than the play); G3 and row 5 are
    held with Uncreate, a remover whose clean-up restores nothing."""
    def members(x, cls=P.Uncreate):
        return P.FadeIn(P.Dot(), run_time=0.2), cls(x, run_time=0.2, rate_func=P.there_and_back)
    s, _ = _short_succession(1.0, lambda x: members(x, P.FadeOut))
    _refused(s, re.escape("FadeOut at ") + ".*" + re.escape(" removes the Square inside the Succession at ") + ".*")
    s, _ = _short_succession(1.0, members)
    _refused(s, _succession_text(0.4, 1.0, 30, "No Wait appended builds: it would leave Uncreate, which removes, before "
                                               "the Succession's last member, and this build does not yet draw a "
                                               "remover inside a Succession the way the release does.", removes=True))
    s, _ = _short_succession(1.0, lambda x: (*members(x), TL.Wait(0.6)))
    _refused(s, re.escape("Uncreate at ") + ".*" + re.escape(", member 2 of the Succession at ") + ".*" + re.escape(
        f", is not its last member and it removes Square: under {CLOCK} this build does not yet draw a remover inside "
        "a Succession the way the release does") + ".*")


def test_g3_on_a_successions_member_is_remedied_by_a_wait_appended(monkeypatch) -> None:
    """C3's ruling: a Succession refused for its end takes a Wait appended (its members keep
    their lengths); the remedy as worded builds, and its members' windows are, by hand,
    frames 0-6, 6-12 and the Wait's 12-30."""
    s, _ = _short_succession(1.0, _fade_pair(0.2, 0.2))
    _refused(s, _succession_text(0.4, 1.0, 30, "Append `Wait(0.6)` to the Succession, so that it ends with its play."))
    s, succ = _short_succession(1.0, lambda x: (*_fade_pair(0.2, 0.2)(x), TL.Wait(0.6)))
    c = _compiler(monkeypatch, s)
    n, bounds, _, _ = c._f1_bounds(succ, None)
    assert (n, list(bounds)) == (30, [0, 6, 12, 30])


def test_g3_on_a_succession_whose_wait_would_not_land_states_the_property(monkeypatch) -> None:
    """Where the Wait the arithmetic gives would make the Succession take another count of
    frames (here 0.5 s after members of 0.1 and 1/6 s in a play of 23/30 s: their sum floats
    to 0.7666666666666666 s, 23 frames, where the play takes 24), no length is printed."""
    s, succ = _short_succession(23 / 30, _fade_pair(3 / 30, 5 / 30))
    c = _compiler(monkeypatch, s, refused="End the Succession with its play")
    assert c._count(float(succ.max_end_time + Fraction(0.5))) == 23 and c.frames(c.root_child(succ)) == 24
    _refused(s, _succession_text(float(succ.max_end_time), 23 / 30, 24,
                                 "End the Succession with its play: give it a last member, a Wait, that makes its "
                                 "run time take the play's 24 frames."))
    # its plainest instance: the next float above 0.5 s
    s, succ = _short_succession(23 / 30, lambda x: (*_fade_pair(3 / 30, 5 / 30)(x), TL.Wait(0.5000000000000001)))
    c = _compiler(monkeypatch, s)
    assert c._own_frames(succ) == c.frames(c.root_child(succ)) == 24


class _PlacesAtEnd(Animation):
    """A clean-up's `scene.add` of a handle already on screen at its end, with no
    introduction."""

    def __init__(self, target, run_time):
        super().__init__(target, run_time=run_time)

    def places_at_end(self):
        return [(self.mobjects[0], "front")]


def test_g3_a_short_placement_at_its_end_is_refused_and_the_remedy_builds() -> None:
    """G3's placement branch on its own. No shipped class reaches it alone: FadeTransform and
    TransformMatchingShapes, the two that place at their end, also introduce the same target
    there, and introductions are checked first (that wording is theirs)."""
    for r in (0.5, 1.0):
        x = P.Square()
        s = _short(_PlacesAtEnd(x, r), mobjects=(x,))
        if r == 1.0:
            s.to_wire()
            continue
        _refused(s, _guard_text("_PlacesAtEnd", 0.5, "Square would take its paint order at _PlacesAtEnd's end",
                                "Manim places Square in the paint order when the play ends"))


def test_a_short_item_whose_end_changes_nothing_builds() -> None:
    """Every other short item builds (F1's clamp, accepted by ShortMemberInAPlay)."""
    x = P.Square()
    _short(P.Indicate(x, run_time=0.5), P.FadeIn(P.Dot(), run_time=0.25), mobjects=(x,)).to_wire()


# -- the raise rows: what a translation writes under the option for wait_until, pause and a
# wait's stop_condition (compat/table.py), whose counts are the run's ---------------------

def _lone_wait_frames(monkeypatch, wait) -> int:
    s = TL.Scene(fps=30, frame_clock="manim")
    s.timeline = TL.Sequential(wait)
    return _compiler(monkeypatch, s).frames(wait)


@pytest.mark.parametrize("F", [1, 15, 23])
def test_a_measured_non_static_run_of_f_frames_is_written_as_a_wait_of_f_less_a_half(monkeypatch, F) -> None:
    """`wait_until`, or a wait with a `stop_condition` (which Manim forces non-static), that ran
    F frames: `Wait((F - 0.5) / fps, frozen_frame=False)` takes F frames, Manim's `np.arange`
    count of the run's R. F / fps alone would not: at F = 23 it takes 24 (clock.out:168)."""
    R = (F - 0.5) / 30
    assert _lone_wait_frames(monkeypatch, TL.Wait(R, frozen_frame=False)) == F == len(np.arange(0, R, 1 / 30))
    if F == 23:
        assert _lone_wait_frames(monkeypatch, TL.Wait(F / 30, frozen_frame=False)) == 24


@pytest.mark.parametrize("d", [1 / 30, 0.5, 23 / 30])
def test_pause_is_written_as_a_frozen_wait_of_its_own_length(monkeypatch, d) -> None:
    """`pause(d)` is Manim's `wait(d, frozen_frame=True)`: `Wait(d, frozen_frame=True)` takes
    Manim's static count, `int(d / (1 / fps))` (a covered wait's, B2)."""
    assert _lone_wait_frames(monkeypatch, TL.Wait(d, frozen_frame=True)) == int(d / (1 / 30))


def test_the_three_rows_name_the_form_under_the_option() -> None:
    """compat/table.py's rows for `wait_until`, `pause` and the `Wait` row's `stop_condition`
    say what a translation writes under the option, one remedy each (the Wait row keeps the
    default clock's `Hold()` beside it, one per clock); `wait_until` and `pause` raise with it."""
    from palladion.compat.table import ROWS

    clock = "under Manim's frame clock (`Scene(frame_clock=\"manim\")`), "
    row = {(r.name, r.section): r.form for r in ROWS}
    assert row["wait_until", "scenes"].endswith(
        "For example: " + clock + "a `wait_until` that ran F frames is `Wait((F - 0.5) / fps, frozen_frame=False)`")
    assert row["pause", "scenes"].endswith("For example: " + clock + "`pause(d)` is `Wait(d, frozen_frame=True)`")
    assert row["Wait", "animations"].endswith(
        "end an elastic `Hold()` at a cue; " + clock + "a wait with a `stop_condition` that ran F frames is "
        "`Wait((F - 0.5) / fps, frozen_frame=False)`")
    s = TL.Scene(fps=30, frame_clock="manim")
    for name, form in (("wait_until", "`Wait((F - 0.5) / fps, frozen_frame=False)`"),
                       ("pause", "`Wait(d, frozen_frame=True)`")):
        with pytest.raises(Exception, match=re.escape(form)):
            getattr(s, name)(1)


# -- group timings in the release's float64 (review finding 1), and a Succession whose time
# runs past its own length in its play (finding 4): read from V10's group_timings golden ------

GROUP_TIMINGS = Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" / "group_timings.json"
_GROUP_RATES = {"linear": P.linear, "smooth": P.smooth, "rush_into": P.rush_into, "rush_from": P.rush_from,
                "double_smooth": P.double_smooth, "ease_in_out_sine": P.ease_in_out_sine,
                "short (0.8 t)": lambda t: 0.8 * t}
_GROUP_KINDS = {"LaggedStart": P.LaggedStart, "AnimationGroup": P.AnimationGroup, "Succession": P.Succession}


@functools.cache
def _group_timings() -> dict:
    """The golden, read in place: absent is a failure, never a skip."""
    assert GROUP_TIMINGS.is_file(), f"{GROUP_TIMINGS} is absent: V10's group-timings golden is needed"
    return json.loads(GROUP_TIMINGS.read_text())


def _golden_case(name: str) -> dict:
    return next(c for c in _group_timings()["cases"] if c["name"] == name)


def _group_of(spec, member=lambda r: TL.Wait(r), clock="manim"):
    """A spec of the golden as the SDK's group (its members `member(run_time)`, "FadeIn" one of
    1 s), marked with the clock as the compile marks it."""
    if isinstance(spec, dict):
        kw = {"rate_func": _GROUP_RATES[spec["rate"]]}
        if spec["lag"] is not None:
            kw["lag_ratio"] = spec["lag"]
        if spec["run_time"] is not None:
            kw["run_time"] = spec["run_time"]
        g = _GROUP_KINDS[spec["kind"]](*[_group_of(m, member, clock) for m in spec["members"]], **kw)
        g._frame_clock = clock
        return g
    return member(1.0 if spec == "FadeIn" else spec)


def test_group_timings_are_the_releases_at_every_case_of_the_golden() -> None:
    """Every case of V10's golden (3,007, at 15, 30 and 60 fps): the group's run time is the
    release's float exactly; the play's count is the golden's; a Succession's hand-offs to and
    from each member (its begin and finish) are the golden's; a lagged group's member first
    moves and reaches 1 on the golden's frames (its alpha over float end - start, clipped),
    the clean-up's finish counting where the loop does not reach it."""
    from palladion.timeline import compile as C

    for case in _group_timings()["cases"]:
        g = _group_of(case["spec"]["group"])
        _, ends, M, R = C._manim_timings(g)
        assert R == case["run_time"], case["name"]
        for fps, got in case["fps"].items():
            T_ = 1 / int(fps)
            frames = C._count_at(max(R, case["spec"].get("beside") or 0.0), T_)
            assert frames == got["frames"], (case["name"], fps)
            top = {k: v for k, v in got["members"].items() if "." not in k}

            def alpha(k):
                return (k * T_) / R if R else 1.0
            if isinstance(g, P.Succession):
                b = C._handoffs(g.rate_func, M, ends, alpha, frames, True)
                assert {str(i): [b[i] if i else -1, b[i + 1]] for i in range(len(g.animations))} == \
                    {k: v[:2] for k, v in top.items()}, (case["name"], fps)
                continue
            for k, a in enumerate(g.animations):
                p = [g.member_progress(k, g.group_time(alpha(f))) for f in range(frames)]
                moving = next((f for f, x in enumerate(p) if x > 0), None)
                done = next((f for f, x in enumerate(p) if x >= 1), None)
                if isinstance(a, AnimationGroup):  # a nested group: its own progress is not interpolated to 1
                    assert moving == top[str(k)][3], (case["name"], fps, k)
                    continue
                assert [frames if moving is None else moving, frames if done is None else done] == \
                    top[str(k)][3:5], (case["name"], fps, k)


@pytest.mark.parametrize("name", ["review: LaggedStart of 10 FadeIn at lag 0.1", "review: Succession(0.1, 0.2, 0.3)",
                                  "review: Succession(0.2, 0.7, 0.15, run_time=0.7)"])
@pytest.mark.parametrize("fps", ["15", "30", "60"])
def test_the_reviews_three_groups_build_the_releases_count_and_hand_offs(monkeypatch, name, fps) -> None:
    """Built: LaggedStart of 10 FadeIn at lag 0.1 takes 57 frames at 30 fps (58 by the exact
    rationals); Succession(0.1, 0.2, 0.3) 19 (18); Succession(0.2, 0.7, 0.15, run_time=0.7)
    hands off at frame 5 (4), its max_end_time 1.0499999999999998 in the release."""
    case = _golden_case(name)
    s = TL.Scene(fps=int(fps), frame_clock="manim")
    g = _group_of(case["spec"]["group"], member=lambda r: P.FadeIn(P.Dot(), run_time=r))
    s.timeline = TL.Sequential(g)
    c = _compiler(monkeypatch, s)
    got = case["fps"][fps]
    assert c.frames(c.root_child(g)) == got["frames"]
    if isinstance(g, P.Succession):
        _, bounds, _, _ = c._f1_bounds(g, None)
        assert [[b if i else -1, bounds[i + 1]] for i, b in enumerate(bounds[:-1])] == \
            [got["members"][str(i)][:2] for i in range(len(g.animations))]


@pytest.mark.parametrize("beside", [True, False])
@pytest.mark.parametrize("fps", ["15", "30", "60"])
def test_a_succession_whose_time_passes_its_own_length_runs_on_in_its_play(monkeypatch, beside, fps) -> None:
    """Review finding 4, by the golden's two cases: Succession(0.2, 0.3) under 0.8 t. Beside a
    1 s animation its alpha passes 1 after its own 0.5 s (the release does not clip it), and its
    last member finishes when the time reaches its end (frame 19 of 30 at 30 fps); alone it never
    does, and finishes in the clean-up (frame 15, its count)."""
    name = ("a Succession(0.2, 0.3) under 0.8 t beside a 1 s animation (its alpha passes 1 after its 0.5 s, "
            "unclipped)" if beside else
            "a Succession(0.2, 0.3) under 0.8 t alone (never reaches its last member's end; finish after the loop)")
    case = _golden_case(name)
    s = TL.Scene(fps=int(fps), frame_clock="manim")
    z = P.Triangle()
    s.add(z)
    g = _group_of(case["spec"]["group"], member=lambda r: P.FadeIn(P.Dot(), run_time=r))
    s.timeline = TL.Sequential(TL.Parallel(g, P.Indicate(z, run_time=1)) if beside else g)
    c = _compiler(monkeypatch, s)
    got = case["fps"][fps]
    assert c.frames(c.root_child(g)) == got["frames"]
    n, bounds, _, _ = c._f1_bounds(g, None)
    assert [[b if i else -1, bounds[i + 1]] for i, b in enumerate(bounds[:-1])] == \
        [got["members"][str(i)][:2] for i in range(2)]
    assert n == got["members"]["1"][1]


def test_a_succession_members_alpha_is_over_its_own_run_time() -> None:
    """V3's condition, by divisor.out (the release's alphas for Succession(0.1, 0.2, 0.3) at 30
    fps, where member 1's float end - start is 0.20000000000000004 and its run time 0.2): the
    member's value is the release's (time - start) / run time, within the clip's own rounding
    (its alpha is `frame / (R / T)` where the release's is `frame · T / R`). No frame of the
    golden parts on this divisor (none of its 3,000 Successions reaches 1 a frame early by it);
    a lagged group's, float end - start, is pinned by the golden's frames above (the review's
    LaggedStart's member 4 reaches 1 at frame 42 at 30 fps, 43 by its own run time)."""
    from palladion.timeline import compile as C

    release = {1: [0.0, 0.16666666666666663, 0.33333333333333326, 0.5, 0.6666666666666666, 0.8333333333333333,
                   0.9999999999999999, 1.0],
               2: [0.11111111111111091, 0.222222222222222, 0.33333333333333326, 0.44444444444444436,
                   0.5555555555555555, 0.6666666666666665, 0.7777777777777777, 0.8888888888888887,
                   0.9999999999999998, 1.0]}
    g = P.Succession(TL.Wait(0.1), TL.Wait(0.2), TL.Wait(0.3))
    g._frame_clock = "manim"
    _, ends, M, R = C._manim_timings(g)
    T_ = 1 / 30
    b = C._handoffs(g.rate_func, M, ends, lambda k: k * T_ / R, C._count_at(R, T_), True)
    assert b == [0, 3, 10, 19]

    class _Q:
        def value(self, q, cur):
            return (q,)
    for k, want in release.items():
        v = g.member_value(k, (b[k], b[k + 1], R / T_), _Q())
        got = [v((f - b[k]) / (b[k + 1] - b[k]), None)[0] for f in range(b[k], b[k + 1] + 1)]
        np.testing.assert_allclose(got, want, rtol=0, atol=4e-16)


def test_g3_on_a_succession_given_its_members_run_time_drops_it_with_the_wait(monkeypatch) -> None:
    """Review finding 5: a Wait appended to a Succession with a run_time of its own (here its
    members' 0.4 s) would not lengthen it; the remedy drops the run_time first, and applied as
    worded it builds."""
    def scene(fixed: bool):
        s = TL.Scene(fps=30, frame_clock="manim")
        z, x = P.Triangle(), P.Square()
        s.add(z, x)
        members = (P.FadeIn(P.Dot(), run_time=0.2), _PlacesAtEnd(x, 0.2))
        succ = P.Succession(*members, TL.Wait(0.6)) if fixed else P.Succession(*members, run_time=0.4)
        s.timeline = TL.Sequential(TL.Parallel(succ, P.Indicate(z, run_time=1)))
        return s

    _refused(scene(False), _succession_text(0.4, 1.0, 30, "Drop its `run_time=0.4` and append `Wait(0.6)` to the "
                                                          "Succession, so that it ends with its play."))
    scene(True).to_wire()


def test_an_option_compile_leaves_no_mark_on_a_group_for_the_default_clock() -> None:
    """One group object compiled under the default clock, then under the option, then under
    the default clock again: the last wire is the first's (each compile marks every group it
    reaches with its own clock before any timing is read)."""
    dots = [P.Dot(key=f"d{i}") for i in range(10)]
    g = P.LaggedStart(*[P.FadeIn(d) for d in dots], lag_ratio=0.1)
    exact, manim = TL.Scene(fps=30), TL.Scene(fps=30, frame_clock="manim")
    exact.timeline = TL.Sequential(g)
    manim.timeline = TL.Sequential(g)
    first = exact.to_wire()
    assert manim.to_wire() != first
    assert g._frame_clock == "manim"
    assert exact.to_wire() == first
    assert g._frame_clock == "exact"


def test_a_succession_two_levels_into_a_lagged_group_names_the_clock() -> None:
    """A Succession inside a nested group of a lagged group: a nesting, refused by the admitted
    shapes under the option; the remedy as worded (the default clock) builds."""
    def scene(clock):
        s = TL.Scene(fps=30, frame_clock=clock)
        inner = P.AnimationGroup(P.Succession(P.FadeIn(P.Dot(), run_time=0.2), P.FadeIn(P.Dot(), run_time=0.3)),
                                 P.FadeIn(P.Dot(), run_time=0.5))
        s.timeline = TL.Sequential(P.AnimationGroup(P.FadeIn(P.Dot(), run_time=1), inner, lag_ratio=0.5))
        return s

    _refused(scene("manim"), _nesting("AnimationGroup", "AnimationGroup"))
    scene("exact").to_wire()


# -- co-written properties under the option (the plan's section 10): refused, but for the gap --------
# Runs in docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/: gap_edges.out, writers_partition.out
# ("wp"), builders_order.out, changespeed_short.out, f1_items_path.out.

_COWRITE = (re.escape(f": under {CLOCK} this build does not draw an object two animations of one play write on "
                      "one frame.") + r"(?: (?:Manim shows|FadeIn copies).*?)?" +
            re.escape(" To show both animations, put them in separate plays, one after the other in a root "
                      "Sequential. This changes the frames."))


def _cowrite(a: str, b: str, node: str, why: str = "", rel: str = "", other: str = "") -> str:
    """A co-written object's refusal: two animations, one object (or `node` and its `rel`
    `other`), the play, and why the gap's shape does not hold where it nearly does (`why`, a
    regular expression)."""
    who = (re.escape(f" and {b} at ") + ".*" + re.escape(f" both write {node} in the play at ") if not rel else
           re.escape(f" writes {node} and {b} at ") + ".*" + re.escape(f" its {rel} {other} in the play at "))
    return re.escape(f"{a} at ") + ".*" + who + ".*" + why + _COWRITE


def _group_cowrite(a: str, b: str, node: str, group: str = "AnimationGroup") -> str:
    """Two members of one group writing one object: refused, in turn or not."""
    return (re.escape(f"{a} at ") + ".*" + re.escape(f" and {b} at ") + ".*" + re.escape(f" both write {node}, members "
            f"of the {group} at ") + ".*" + re.escape(" in the play at ") + ".*" + re.escape(
            f": under {CLOCK} this build does not draw an object two members of one group write."))


RUNS = Path(__file__).resolve().parents[4] / "docs" / "doperpowers" / "ledgers" / "2026-12-11-p1-c3-frame-clock-runs"


def _gap_scene(rate, *, order="leaf, succ", wait=0.6, turn=0.4, tail=0.0, fps=30):
    """gap_edges.py's G2/G2c in the SDK: a 0.5 s a.animate.shift(RIGHT) and
    Succession(Wait(wait), Rotate(a, PI/2, about_point=ORIGIN, run_time=turn)[, Wait(tail)]) in one play,
    then a 0.1 s play of another object. Returns the scene, the leaf and the Rotate."""
    s = TL.Scene(fps=fps, frame_clock="manim")
    a = P.Square(side_length=0.5, color=R, fill_opacity=0.5, stroke_width=0)
    c = _sq(G, (3.0, -2.0, 0.0))
    s.add(a, c)
    leaf = a.animate(run_time=0.5, **({"rate_func": rate} if rate else {})).shift(P.RIGHT)
    turn_ = P.Rotate(a, np.pi / 2, about_point=P.ORIGIN, run_time=turn)
    succ = P.Succession(TL.Wait(wait), turn_, *([TL.Wait(tail)] if tail else []))
    s.timeline = TL.Sequential(TL.Parallel(*((leaf, succ) if order == "leaf, succ" else (succ, leaf))),
                               c.animate(run_time=0.1).shift(P.UP))
    return s, leaf, turn_


@pytest.mark.parametrize("rate", ["f(t) = t", "smooth"])
def test_the_gap_is_refused_as_a_co_write(rate) -> None:
    """The gap was built for one pinned pair and withdrawn (C3, 2026-12-12): gap_edges.out G2 and
    G2c (frames 15-18 as wp:704-707 and wp:740-743) are AD18's named cases, and the shape is a
    co-written object here."""
    s, _, _ = _gap_scene((lambda t: t) if rate == "f(t) = t" else P.smooth)
    _refused(s, _cowrite("AnimationBuilder", "Rotate", "Square"))


@pytest.mark.parametrize("case", ["reversed", "at the end", "finishes early", "two animations"])
def test_writers_never_names_a_refused_writer(monkeypatch, case) -> None:
    """A co-write is refused before any clip is written: when the pass refuses, the compile's
    author map (what `Compiler.writers` answers from), read after the refusal, is empty, and no
    planning step is reached (the base warps, the animations' `_plan`, the generated clips, the
    updaters' plan: each after the pass)."""
    from palladion.timeline.compile import Compiler

    if case == "two animations":
        s = TL.Scene(fps=30, frame_clock="manim")
        a = P.Square()
        s.add(a)
        s.timeline = TL.Sequential(TL.Parallel(a.animate.shift(P.RIGHT), P.Rotate(a, 1.0, about_point=P.ORIGIN)))
    else:
        s, _, _ = _gap_scene(lambda t: t, **{"reversed": {"order": "succ, leaf"},
                                             "at the end": {"wait": 0.96, "turn": 0.04, "fps": 10},
                                             "finishes early": {"turn": 0.2, "tail": 0.2}}[case])
    compilers, planned = [], []
    orig = Compiler._f1_cowrites

    def spy(self):
        compilers.append(self)
        return orig(self)

    def step(name):
        def reached(self, *args, **kwargs):
            planned.append(name)
        return reached
    monkeypatch.setattr(Compiler, "_f1_cowrites", spy)
    for name in ("_emit_base_warps", "_hooks", "_write_generated"):
        monkeypatch.setattr(Compiler, name, step(name))
    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(lambda compiler, _reached: planned.append("updaters")))
    with pytest.raises(NotImplementedError, match=_COWRITE + "$"):
        s.to_wire()
    assert len(compilers) == 1 and compilers[0].authors == {} and planned == []


def test_the_gap_listed_the_other_way_is_a_refused_co_write() -> None:
    """The member listed before the leaf."""
    s, _, _ = _gap_scene(lambda t: t, order="succ, leaf")
    _refused(s, _cowrite("Rotate", "AnimationBuilder", "Square"))


@pytest.mark.parametrize("case", ["at the play's end", "finishing early"])
def test_the_gaps_edges_are_refused_as_co_writes(case) -> None:
    """gap_edges.out G1u (the member begins at frame 10, the play's end) and wp:541 (R3, the member
    finishes before the play's end): co-written objects, named as any other."""
    s, _, _ = (_gap_scene(lambda t: t, wait=0.96, turn=0.04, fps=10) if case == "at the play's end"
               else _gap_scene(lambda t: t, turn=0.2, tail=0.2))
    _refused(s, _cowrite("AnimationBuilder", "Rotate", "Square"))


@pytest.mark.parametrize("first", ["builder", "Rotate"])
def test_a_property_two_animations_of_a_play_write_is_refused(first) -> None:
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    s.add(a)
    pair = [a.animate.shift(P.RIGHT), P.Rotate(a, 1.0, about_point=P.ORIGIN)]
    if first == "Rotate":
        pair.reverse()
    s.timeline = TL.Sequential(TL.Parallel(*pair))
    names = ["AnimationBuilder", "Rotate"] if first == "builder" else ["Rotate", "AnimationBuilder"]
    _refused(s, _cowrite(*names, "Square"))


@pytest.mark.parametrize("case", ["FadeIn, shift", "Rotate, set_fill", "FadeOut, fill_opacity"])
def test_an_object_two_animations_write_on_disjoint_properties_is_refused(case) -> None:
    """Keyed on the drawn object, whatever properties each writes: in the release each leaf of a
    play writes its whole object every frame from its begin copy toward its target, so no
    per-property composition is what it draws."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    s.add(a)
    pair = {"FadeIn, shift": lambda: (P.FadeIn(a), a.animate.shift(P.RIGHT)),
            "Rotate, set_fill": lambda: (P.Rotate(a, 1.0), a.animate.set_fill(opacity=1.0)),
            "FadeOut, fill_opacity": lambda: (P.FadeOut(a), _Writes(a, "fill_opacity", (0.25,), 1.0))}[case]()
    s.timeline = TL.Sequential(TL.Parallel(*pair))
    _refused(s, _cowrite(type(pair[0]).__name__, type(pair[1]).__name__, "Square"))


@pytest.mark.parametrize("parent_first", [True, False])
def test_a_parent_and_its_child_written_in_one_play_are_refused(parent_first) -> None:
    """One family: a node and one above it, whatever each writes."""
    from palladion.core.nodes import Group

    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    g = Group()
    g.add(a.node)
    parent = Mobject(g)
    s.add(parent)
    pw, cw = _Writes(parent, "opacity", (0.5,), 1.0), _Writes(a, "translation", (1.0, 0.0, 0.0), 1.0)
    s.timeline = TL.Sequential(TL.Parallel(*((pw, cw) if parent_first else (cw, pw))))
    _refused(s, _cowrite("_Writes", "_Writes", "Group" if parent_first else "Square",
                         rel="descendant" if parent_first else "ancestor",
                         other="Square" if parent_first else "Group"))


class _OwnClipsOnly(Animation):
    """A test animation that writes clips of its own and reports no changes."""

    def changes(self):
        return []

    def _write_clips(self, compiler, interval) -> None:
        return None


@pytest.mark.parametrize("first", [True, False])
def test_a_writer_of_its_own_clips_with_no_changes_counts_by_its_handles(first) -> None:
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    s.add(a)
    pair = [_OwnClipsOnly(a, run_time=1.0), _Writes(a, "fill_opacity", (0.25,), 1.0)]
    if not first:
        pair.reverse()
    s.timeline = TL.Sequential(TL.Parallel(*pair))
    _refused(s, _cowrite(type(pair[0]).__name__, type(pair[1]).__name__, "Square"))


def test_a_wait_beside_a_writer_builds_and_a_pair_in_turn_is_refused() -> None:
    """A Wait writes nothing; a builder then a FadeOut of one object in one Succession is two
    writers of it (succession_turns.out, builder->FadeOut, refused since the table's withdrawal)."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    s.add(a)
    s.timeline = TL.Sequential(TL.Parallel(TL.Wait(1.0), a.animate.shift(P.RIGHT)))
    s.to_wire()
    s.timeline = TL.Sequential(TL.Parallel(TL.Wait(1.0), a.animate.shift(P.RIGHT)),
                               P.Succession(a.animate(run_time=1.0).shift(P.UP), P.FadeOut(a, run_time=0.2)))
    _refused(s, _group_cowrite("AnimationBuilder", "FadeOut", "Square", "Succession"))


@pytest.mark.parametrize("lag", [1.0, 0.5])
@pytest.mark.parametrize("pair", ["Rotate, MoveAlongPath", "MoveAlongPath, MoveAlongPath"])
def test_group_members_on_one_object_are_refused_in_turn_or_not(lag, pair) -> None:
    """C3's cut (a): a lagged member's window opens on the copy taken when the group begins
    (writers_adversarial.out F2a, writers_partition.out R6); group_turns.out (a pair in turn at lag
    1) stays a run file, and no pair is admitted."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    s.add(a)
    first = (P.Rotate(a, 1.0, run_time=0.5) if pair.startswith("Rotate")
             else P.MoveAlongPath(a, P.Line(P.ORIGIN, P.UP), run_time=0.5))
    s.timeline = TL.Sequential(P.AnimationGroup(first, P.MoveAlongPath(a, P.Line(P.ORIGIN, P.RIGHT), run_time=0.5),
                                                lag_ratio=lag))
    _refused(s, _group_cowrite(type(first).__name__, "MoveAlongPath", "Square"))


@pytest.mark.parametrize("case", ["MoveAlongPath member", "set_fill leaf", "Rotate writing a fill too"])
def test_other_gap_shapes_are_refused(case) -> None:
    """The gap's shape with other members or leaves: the release's member writes the whole object
    from its begin copy toward its own target, so a property only the leaf wrote is pulled back."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square(side_length=0.5, color=R, fill_opacity=0.5, stroke_width=0)
    c = _sq(G, (3.0, -2.0, 0.0))
    s.add(a, c)
    leaf = (a.animate(run_time=0.5).set_fill(opacity=1.0) if case == "set_fill leaf"
            else a.animate(run_time=0.5, rate_func=lambda t: t).shift(P.RIGHT))
    member = (P.MoveAlongPath(a, P.Line([1.0, 0.0, 0.0], [0.0, 1.0, 0.0]), run_time=0.4)
              if case == "MoveAlongPath member" else P.Rotate(a, np.pi / 2, about_point=P.ORIGIN, run_time=0.4))
    extra = [_Writes(a, "fill_opacity", (0.25,), 0.4)] if case == "Rotate writing a fill too" else []
    succ = P.Succession(TL.Wait(0.6), member) if not extra else \
        P.Succession(TL.Wait(0.6), P.AnimationGroup(member, *extra))
    s.timeline = TL.Sequential(TL.Parallel(leaf, succ), c.animate(run_time=0.1).shift(P.UP))
    _refused(s, _nesting("Succession", "AnimationGroup") if extra else
             _cowrite("AnimationBuilder", type(member).__name__, "Square"))


@pytest.mark.parametrize("placement", ["top-level", "Succession", "Succession alone"])
def test_two_builders_of_one_object_are_refused_in_any_placement(placement) -> None:
    """They share one target in the release (wp:906, 924, 1056; builders_order.out). "Succession
    alone" is a scene of that play only, which the option reads with no leaf of its own on a play
    (f1_items_path.out)."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a, c = P.Square(), _sq(G, (3.0, -2.0, 0.0))
    s.add(a, c)
    one, two = a.animate.shift(P.RIGHT), a.animate.set_fill(opacity=1.0)
    play = TL.Parallel(one, two) if placement == "top-level" else P.Succession(one, two)
    observer = [] if placement == "Succession alone" else [c.animate(run_time=0.1).shift(P.UP)]
    s.timeline = TL.Sequential(play, *observer)
    _refused(s, re.escape("AnimationBuilder at ") + ".*" + re.escape(" and AnimationBuilder at ") + ".*" + re.escape(
        " are two .animate builders of Square in the play at ") + ".*" + re.escape(
        f": under {CLOCK} this build does not draw them (in the release the builders of one object share one "
        "target)."))


@pytest.mark.parametrize("order", ["leaf, succ", "succ, leaf"])
@pytest.mark.parametrize("kind", ["position", "opacity", "move, then fade"])
def test_later_writers_two_builders_are_refused_and_build_on_the_default_clock(kind, order) -> None:
    """later_writer.py's scene written with two builders of one object: refused under the option
    (the release's builders share one target), built under the default clock as before."""
    _refused(_later_scene(kind, order), re.escape("AnimationBuilder at ") + ".*" +
             re.escape(" are two .animate builders of Square in the play at ") + ".*")
    _later_scene(kind, order, "exact").to_wire()


def test_every_change_speed_is_refused() -> None:
    """changespeed_short.out, writers_edge.out C1-C8 and V10's cs.out: the release's frames for a
    ChangeSpeed depend on its speed profile's float rounding and its held rate's return type."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    s.add(a)
    s.timeline = TL.Sequential(P.ChangeSpeed(a.animate(run_time=0.35).shift(P.RIGHT), speedinfo={0.5: 2.0}))
    _refused(s, re.escape("ChangeSpeed at ") + ".*" + re.escape(
        f" under {CLOCK}: this build does not draw a ChangeSpeed under Manim's frame clock; the release's frames for "
        "one depend on its speed profile's float rounding and on the return type of its held animation's rate "
        "function."))


def _past_end() -> str:
    return re.escape("FadeOut at ") + ".*" + re.escape(
        f" under {CLOCK}: Square would leave the screen at FadeOut's end, where its rate function, at progress 1 and "
        "past it, gives a value other than 1. FadeOut lasts 0.5 s and its play 1.0 s (10 frames); Manim applies "
        "FadeOut at its progress past 1 on each frame to the play's end and keeps Square in the scene until then. "
        "Taking the remedy changes FadeOut's length, so its frames move. Give `FadeOut` its play's run time, "
        "`run_time=1.0`.")


def _past_end_scene(rate):
    """past_end.py's scene: a red square of side 1, FadeOut(a, 0.5 s) beside Wait(1) at 10 fps,
    then a 0.1 s play of another object."""
    s = TL.Scene(fps=10, frame_clock="manim")
    a, z = P.Square(side_length=1.0, color=R, **SOLID), _sq05(G).move_to([0.0, 3.0, 0.0])
    s.add(z, a)
    s.timeline = TL.Sequential(TL.Parallel(P.FadeOut(a, run_time=0.5, rate_func=rate), TL.Wait(1.0)),
                               z.animate(run_time=0.1).shift(P.UP))
    return s


def test_a_short_remover_whose_rate_passes_1_past_its_end_is_refused_for_that_rate(pld_ir) -> None:
    """past_end.out (the re-read's finding 11): FadeOut(a, 0.5 s) beside Wait(1). Under t -> t the
    release applies it at progress 1.2 to 1.8 on frames 6 to 9, its opacity below 0 and drawn as
    nothing (the centre pixel black): the refusal says what differs, the rate past the end, not that
    the square comes back. Under linear (which holds 1 past 1) it builds, every frame the run's."""
    _refused(_past_end_scene(lambda t: t), re.escape("FadeOut at ") + ".*" + re.escape(
        f" under {CLOCK}: Square would leave the screen at FadeOut's end, where its rate function, at progress 1 and "
        "past it, gives a value other than 1. FadeOut lasts 0.5 s and its play 1.0 s (10 frames); Manim applies "
        "FadeOut at its progress past 1 on each frame to the play's end and keeps Square in the scene until then. ")
        + ".*")
    _compare_run(pld_ir, _past_end_scene(P.linear), "FadeOut(a, 0.5 s, linear) beside Wait(1)", "centre",
                 run="past_end.out", after=1, names={"a": "red"})


def test_a_short_remover_drawn_again_past_its_end_is_refused() -> None:
    """gap_edges.out R1: FadeOut under t * (2 - t) is drawn again past its end (fill 0.16 at frame 7,
    0.64 at 9), where this build's presence takes it off at its end (gap_edges_p1.out)."""
    s = TL.Scene(fps=10, frame_clock="manim")
    a, w = P.Square(), P.Circle().shift(2 * P.UP)
    s.add(a, w)
    s.timeline = TL.Sequential(TL.Parallel(P.FadeOut(a, run_time=0.5, rate_func=lambda t: t * (2 - t)),
                                           P.Indicate(w, run_time=1.0)))
    _refused(s, _past_end())
    s.timeline = TL.Sequential(TL.Parallel(P.FadeOut(a, run_time=1.0, rate_func=lambda t: t * (2 - t)),
                                           P.Indicate(w, run_time=1.0)))
    s.to_wire()  # the remedy as worded
    s.timeline = TL.Sequential(TL.Parallel(P.FadeOut(a, run_time=0.5), P.Indicate(w, run_time=1.0)))
    s.to_wire()  # smooth holds at 1 past its end


def _later_scene(kind: str, order: str, clock: str = "manim"):
    """later_writer.py's scene in the SDK: a 0.5 s leaf on `a` and Succession(Wait(0.5), a 0.5 s
    leaf on `a`) in one 1 s play, then a 0.1 s play of another object. Each leaf writes an
    absolute target, as the run's Transform to a copy made when the play is written does."""
    s = TL.Scene(fps=30, frame_clock=clock)
    a = P.Square(side_length=0.5, color=R, fill_opacity=0.5, stroke_width=0)
    c = _sq(G, (3.0, -2.0, 0.0))
    s.add(a, c)
    first, later = {
        "position": (a.animate(run_time=0.5).move_to([1.0, 0.0, 0.0]), a.animate(run_time=0.5).move_to([0.0, 1.0, 0.0])),
        "opacity": (a.animate(run_time=0.5).set_fill(opacity=1.0), a.animate(run_time=0.5).set_fill(opacity=0.25)),
        "move, then fade": (a.animate(run_time=0.5).move_to([1.0, 0.0, 0.0]),
                            a.animate(run_time=0.5).set_fill(opacity=0.25)),
    }[kind]
    succ = P.Succession(TL.Wait(0.5), later)
    s.timeline = TL.Sequential(TL.Parallel(*((first, succ) if order == "leaf, succ" else (succ, first))),
                               c.animate(run_time=0.1).shift(P.UP))
    return s


class _Writes(Animation):
    """A test animation that writes one property of its subject to a constant."""

    def __init__(self, target, prop, value, run_time):
        super().__init__(target, run_time=run_time)
        self.prop, self.value = prop, value

    def changes(self):
        from palladion.timeline.animation import Change

        return [Change(self.mobjects[0].node, self.prop, lambda q, cur: self.value)]


class _WritesAndOwnClips(_Writes):
    def _write_clips(self, compiler, interval) -> None:
        return None


def _dropped_scene(later, first_before: bool):
    """`later` (listed before or after a short leaf writing the same property) in a
    Succession after a 0.5 s Wait, beside the leaf, in one 1 s play."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    s.add(a)
    leaf, succ = later(a, "leaf"), P.Succession(TL.Wait(0.5), later(a, "later"))
    s.timeline = TL.Sequential(TL.Parallel(*((succ, leaf) if first_before else (leaf, succ))))
    return s


def test_a_co_written_property_of_a_writer_of_its_own_clips_is_refused_in_either_order() -> None:
    def make(a, which):
        return (_WritesAndOwnClips if which == "later" else _Writes)(a, "fill_opacity", (0.25,), 0.5)

    _refused(_dropped_scene(make, True), _cowrite("_WritesAndOwnClips", "_Writes", "Square"))
    _refused(_dropped_scene(make, False), _cowrite("_Writes", "_WritesAndOwnClips", "Square"))


def test_a_co_written_visibility_is_refused_in_either_order() -> None:
    def make(a, which):
        return _Writes(a, "visible", (1.0,), 0.5)

    for before in (True, False):
        _refused(_dropped_scene(make, before), _cowrite("_Writes", "_Writes", "Square"))


# -- G1/G2 and a Succession (review finding 3): resume.out --------------------------------------

def _resume_scene(item, extra=()):
    """`item(a, ...)` beside a 1 s Indicate, `a` following `b` (`always`)."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a, b, z = P.Square(), P.Circle().shift(2 * P.RIGHT), P.Triangle()
    a.always.next_to(b, P.UP)
    s.add(a, b, z)
    s.timeline = TL.Sequential(TL.Parallel(item(a), P.Indicate(z, run_time=1)))
    return s


def test_a_short_succession_on_an_object_that_follows_builds() -> None:
    """The release resumes the object at the Succession's hand-offs and at its own end (resume.out:
    frame 12 of 30), where this build's freezes end: G1 does not refuse it. Inside an
    AnimationGroup it is a nesting, refused by the admitted shapes. resume.out's two Indicates of one object are two writers of it in one
    Succession, refused; one Indicate then a Wait builds."""
    _resume_scene(lambda a: P.Succession(P.Indicate(a, run_time=0.2), TL.Wait(0.2))).to_wire()
    _refused(_resume_scene(lambda a: P.AnimationGroup(P.Succession(P.Indicate(a, run_time=0.2), TL.Wait(0.2)),
                                                      P.FadeIn(P.Dot(), run_time=0.4))),
             _nesting("AnimationGroup", "Succession"))
    _refused(_resume_scene(lambda a: P.Succession(P.Indicate(a, run_time=0.2), P.Indicate(a, run_time=0.2))),
             _group_cowrite("Indicate", "Indicate", "Square", "Succession"))


def test_the_reviews_succession_is_g3s_and_its_wait_builds() -> None:
    """The review's repro with its Indicate made a Wait (an Indicate then a ReplacementTransform
    of one object are two writers of it in one Succession, refused), Succession(Wait(0.2),
    ReplacementTransform(a, Circle(), 0.2)), is refused for its end (G3: the target comes on at
    the play's end), not by G1. The ReplacementTransform removes its source, so no Wait is offered:
    after one it would be a remover before the last member, which the admitted shapes refuse."""
    def make(wait):
        return lambda a: P.Succession(TL.Wait(0.2), P.ReplacementTransform(a, P.Circle(), run_time=0.2),
                                      *((TL.Wait(0.6),) if wait else ()))

    _refused(_resume_scene(make(False)), r"Succession at .* under " + re.escape(
        f"{CLOCK}: Circle would come on screen at Succession's end. Succession lasts 0.4 s and its play 1.0 s (30 "
        "frames); Manim puts Circle on screen when the play ends. No Wait appended builds: it would leave "
        "ReplacementTransform, which removes, before the Succession's last member, and this build does not yet draw a "
        "remover inside a Succession the way the release does."))
    _refused(_resume_scene(make(True)), re.escape("ReplacementTransform at ") + ".*" + re.escape(
        ", member 2 of the Succession at ") + ".*" + re.escape(", is not its last member and it removes ") + ".*")


def test_a_lagged_group_around_a_succession_is_a_nesting_with_its_wait_or_without() -> None:
    """A short group around a Succession is a nesting, refused by the admitted shapes under the
    option before the guard reads it, with the Wait the guard's remedy appended or without."""
    def make(wait):
        return lambda a: P.AnimationGroup(P.Succession(P.FadeIn(P.Dot(), run_time=0.2),
                                                       P.FadeIn(P.Dot(), run_time=0.2)),
                                          P.Indicate(a, run_time=0.4), *((TL.Wait(1.0),) if wait else ()))

    for wait in (False, True):
        _refused(_resume_scene(make(wait)), _nesting("AnimationGroup", "Succession"))


def test_a_follower_under_two_indicates_in_a_succession_is_refused() -> None:
    """resume.out's moving case, Succession(Indicate(a, 0.2), Indicate(a, 0.2)) beside b's 1 s move,
    whose frames this build matched from the Succession's end: two Indicates of one object are two
    writers of it in one Succession, so it is refused under the option."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square(side_length=3.0, color=R, **SOLID)
    b = P.Circle(radius=1.0, color=G, **SOLID)
    a.always.next_to(b, P.UP)
    s.add(a, b)
    s.timeline = TL.Sequential(TL.Parallel(P.Succession(P.Indicate(a, run_time=0.2), P.Indicate(a, run_time=0.2)),
                                           b.animate(run_time=1).shift(P.RIGHT)))
    _refused(s, _group_cowrite("Indicate", "Indicate", "Square", "Succession"))


# -- a root child's length is its play's, not its Succession's last finish (re-review R1, R2) ----

def _next_starts(pld_ir, first, frames, mobjects=()):
    """`first`, then a 0.2 s shift of a square: the square's x at `frames`, by evaluation
    (its play's first frame shows it unmoved, the next one moved)."""
    c = _sq(B, (0.0, -2.0, 0.0))
    s = _manim(*first, c.animate(run_time=0.2).shift(P.RIGHT), mobjects=(*mobjects, c))
    return _moved(_centres(pld_ir, s, frames)["blue"], (0.0, -2.0))[:, 0]


def test_a_succession_whose_last_member_finishes_early_lasts_its_play(pld_ir) -> None:
    """play_length.out, R1a: Succession(FadeIn(dot, 1), rate_func=2t) takes frames 0-29 though
    its member finishes at frame 15; the wait(0.5) after it 30-44, and the next play starts at
    45 (unmoved there, moved at 46)."""
    dot = _dot(R)
    x = _next_starts(pld_ir, (P.Succession(P.FadeIn(dot, run_time=1), rate_func=lambda t: 2 * t), TL.Wait(0.5)),
                     [16, 31, 44, 45, 46], mobjects=(dot,))
    np.testing.assert_allclose(x[:4], 0.0, atol=1e-5)
    assert x[4] > 1e-3


def test_a_succession_whose_time_reaches_its_end_a_frame_before_its_play_lasts_its_play(pld_ir) -> None:
    """play_length.out, R1b: Succession(Wait(125 * (1/30))) is 126 frames (its run time
    4.166666666666667 s, np.arange's count), though its member finishes at frame 125; the next
    play starts at 126."""
    x = _next_starts(pld_ir, (P.Succession(TL.Wait(125 * (1 / 30))),), [125, 126, 127])
    np.testing.assert_allclose(x[:2], 0.0, atol=1e-5)
    assert x[2] > 1e-3



def test_a_change_speed_around_a_succession_is_refused() -> None:
    """play_length.out's R2, ChangeSpeed(Succession(FadeIn(a, 0.5), Wait(0.5)), speedinfo={0: 2}):
    a ChangeSpeed holding a group is refused under the option like any other."""
    a = _dot(R)
    cs = P.ChangeSpeed(P.Succession(P.FadeIn(a, run_time=0.5), TL.Wait(0.5)), speedinfo={0: 2})
    _refused(_manim(cs, mobjects=(a,)), re.escape("ChangeSpeed at ") + ".*" + re.escape(
        f" under {CLOCK}: this build does not draw a ChangeSpeed") + ".*")


def test_g3_on_a_succession_given_another_run_time_drops_it_with_the_wait(monkeypatch) -> None:
    """Re-review R8: a Succession refused for its end whose run_time (0.4 s) is not its members'
    (0.2 s) is remedied by one rewrite, its run_time dropped and a Wait appended that lands on
    the play's last frame; the members then play at their own pace, which the message states.
    Applied as worded it builds."""
    def scene(fixed: bool):
        s = TL.Scene(fps=30, frame_clock="manim")
        z, x = P.Triangle(), P.Square()
        s.add(z, x)
        out = _PlacesAtEnd(x, 0.2)
        succ = P.Succession(out, TL.Wait(0.8)) if fixed else P.Succession(out, run_time=0.4)
        s.timeline = TL.Sequential(TL.Parallel(succ, P.Indicate(z, run_time=1)))
        return s

    _refused(scene(False), _succession_text(0.4, 1.0, 30, "Taking the remedy changes the Succession's pace (its "
                                                          "members' 0.2 s, not 0.4 s), so their frames move. Drop "
                                                          "its `run_time=0.4` and append `Wait(0.8)` to the "
                                                          "Succession, so that it ends with its play."))
    scene(True).to_wire()


# group_winner.out: the release's fill opacity at frames 0-31 (31 the next play's first frame)
HANDOFF_OUT = Path(__file__).resolve().parents[4] / "docs" / "doperpowers" / "ledgers" / \
    "2026-12-11-p1-c3-frame-clock-runs" / "handoff_paths.out"


def _handoff_run() -> dict:
    """handoff_paths.out, read in place (absent is a failure): per case, per frame, the centre."""
    import ast

    assert HANDOFF_OUT.is_file(), f"{HANDOFF_OUT} is absent"
    cases: dict = {}
    for line in HANDOFF_OUT.read_text().splitlines():
        if not line.startswith(" "):
            rows = cases[line.rstrip(":")] = []
        elif "frame " in line:
            rows.append(ast.literal_eval(line.split("centre ", 1)[1]))
    return cases


def _along(d, a, b, r):
    """handoff_paths.py's member: the dot along a Line from a to b, rate smooth."""
    return P.MoveAlongPath(d, P.Line([*a, 0.0], [*b, 0.0]), run_time=r, rate_func=P.smooth)


def test_the_member_a_group_shows_where_two_windows_meet_is_refused() -> None:
    """Re-review R9 in both forms (group_winner.out, two builders; group_turns.out, two
    MoveAlongPaths at lag 1): members of one group on one object are refused under the option."""
    a, z = P.Square(color=R, fill_opacity=0.5, stroke_width=0), _sq(B, (0.0, -2.0, 0.0))
    g = P.AnimationGroup(TL.Wait(0.1), TL.Wait(0.2), a.animate(run_time=0.3).set_fill(opacity=1.0),
                         a.animate(run_time=0.4).set_fill(opacity=0.1), lag_ratio=1)
    _refused(_manim(g, z.animate(run_time=0.1).shift(P.UP), mobjects=(a, z)),
             r"AnimationBuilder at .* and AnimationBuilder at .* are two \.animate builders of Square .*")
    d, z = _dot(R), _sq(B, (0.0, -2.0, 0.0))
    g = P.AnimationGroup(TL.Wait(0.1), TL.Wait(0.2), _along(d, (0, 0), (1, 0), 0.3), _along(d, (0, 0), (0, 1), 0.4),
                         lag_ratio=1)
    _refused(_manim(g, z.animate(run_time=0.1).shift(P.UP), mobjects=(d, z)),
             _group_cowrite("MoveAlongPath", "MoveAlongPath", "Dot"))


def test_a_members_read_under_the_default_clock_costs_the_same_at_any_group_size() -> None:
    """Re-review R10: under the default clock, group_time and member_progress of one member
    cost the same in a group of 100, 400 or 800 members (each read used to rebuild every
    member's floats: 277 ms for the 800 reads at 800). Timed per read, best of five."""
    import time

    per = {}
    for n in (100, 400, 800):
        g = P.AnimationGroup(*[TL.Wait(0.1) for _ in range(n)], lag_ratio=1)
        best = float("inf")
        for _ in range(5):
            t0 = time.perf_counter()
            for k in range(n):
                g.member_progress(k, g.group_time(0.5))
            best = min(best, (time.perf_counter() - t0) / n)
        per[n] = best
    assert per[800] < 3 * per[100] and per[400] < 3 * per[100], per


# -- Succession members whose window is not their own (V10's corpus classes): nonown_members.out --

NONOWN_OUT = Path(__file__).resolve().parents[4] / "docs" / "doperpowers" / "ledgers" / \
    "2026-12-11-p1-c3-frame-clock-runs" / "nonown_members.out"


def _nonown_run() -> dict:
    """nonown_members.out, read in place (absent is a failure): per case, per frame, (on, value)."""
    import ast

    assert NONOWN_OUT.is_file(), f"{NONOWN_OUT} is absent"
    cases: dict = {}
    for line in NONOWN_OUT.read_text().splitlines():
        if not line.startswith(" "):
            rows = cases[line.rstrip(":")] = []
        else:
            on, value = line.split(": ", 1)[1].split(" ", 1)
            rows.append((on == "on", ast.literal_eval(value)))
    return cases


_LINE = lambda: P.Line(P.LEFT, P.RIGHT, color=R)  # noqa: E731
_FILLED = lambda: P.Square(color=R, fill_opacity=1, stroke_width=0)  # noqa: E731
_NONOWN = {  # name: (make, its animation, what is read, on the scene from the start)
    "ShowPassingFlash": (_LINE, lambda m, r: P.ShowPassingFlash(m, run_time=r), "extent", False),
    "FadeOut": (_FILLED, lambda m, r: P.FadeOut(m, run_time=r), "opacity", True),
    ".animate": (_FILLED, lambda m, r: m.animate(run_time=r).shift(P.RIGHT), "centre", True),
    "Create": (_LINE, lambda m, r: P.Create(m, run_time=r), "extent", False),
    "FadeIn": (_FILLED, lambda m, r: P.FadeIn(m, run_time=r), "opacity", False),
    "Wait": (lambda: _dot(R), None, "x", True),
    "MoveAlongPath": (lambda: _dot(R), lambda m, r: P.MoveAlongPath(m, P.Line(P.LEFT, P.RIGHT), run_time=r), "centre",
                      True),
    "GrowFromCenter": (_FILLED, lambda m, r: P.GrowFromCenter(m, run_time=r), "width", False),
    "Write": (_LINE, lambda m, r: P.Write(m, run_time=r), "extent", False),
}
_SHAPES = {"23/30, X(23/30), 23/30": (23 / 30, 23 / 30, 23 / 30), "0.1, X(0.2), 0.1": (0.1, 0.2, 0.1)}


def _drawn(read: str, on: bool, value):
    """What a frame shows of the property: None where nothing of it is seen (off the scene, a
    trim window of no length, no opacity, no width)."""
    if not on or value is None:
        return None
    if read == "extent":
        return None if value[1] - value[0] < 1e-6 else value
    if read in ("opacity", "width"):
        return None if value < 1e-6 else value
    return value


def _built(pld_ir, scene, read: str, frames) -> list:
    evaluated, _, _, _ = _parity()
    p = pld_ir.build(scene)
    assert p.returncode == 0, p.stderr
    out = []
    for k in frames:
        ds = [d for d in evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", k)
              if d["colour"] == "red" and d["box"] is not None and d["opacity"] > 0]
        if not ds:
            out.append(None)
            continue
        (x0, y0, x1, y1), op = ds[0]["box"], ds[0]["opacity"]
        value = {"extent": (x0, x1), "opacity": op, "width": x1 - x0, "centre": ((x0 + x1) / 2, (y0 + y1) / 2),
                 "x": (x0 + x1) / 2}[read]
        out.append(_drawn(read, True, value))
    return out


def _compare(got, want, what) -> None:
    for k, (g, w) in enumerate(zip(got, want, strict=True)):
        assert (g is None) == (w is None), f"{what}: frame {k}: built {g}, the release {w}"
        if w is not None:
            np.testing.assert_allclose(g, w, atol=1e-5, err_msg=f"{what}: frame {k}")


@pytest.mark.parametrize("shape", sorted(_SHAPES))
@pytest.mark.parametrize("name", [n for n in _NONOWN if n not in ("ShowPassingFlash", "FadeOut")])
def test_a_succession_member_whose_window_is_not_its_own_draws_the_releases_frames(pld_ir, name, shape) -> None:
    """V10's priority check: each class counted as a Succession member with a window not its
    own (.animate 156, Create 142, FadeIn 90, Wait 80, MoveAlongPath 58, GrowFromCenter 20, Write
    1) runs on the group's clock under the option, and every frame of its drawn property is the
    release's (nonown_members.out): the trim window, the opacity, the centre, the width; for a
    Wait, the shift after it. The two removers (ShowPassingFlash 1,760, FadeOut 174) are not
    here: their restore at the end shows between their own end and the Succession's clean-up,
    under either clock, where the release keeps them at their end state (held for C3's route)."""
    make, anim, read, on0 = _NONOWN[name]
    a, x, b = _SHAPES[shape]
    m, z = make(), _sq(B, (0.0, -2.0, 0.0))
    members = (TL.Wait(a), TL.Wait(x), m.animate(run_time=0.1).shift(P.RIGHT), TL.Wait(b)) if anim is None else \
        (TL.Wait(a), anim(m, x), TL.Wait(b))
    s = _manim(P.Succession(*members), z.animate(run_time=0.1).shift(P.UP), mobjects=((m, z) if on0 else (z,)))
    run = _nonown_run()[f"{name} [{shape}]"]
    want = [_drawn(read, on, v) for on, v in run]
    got = _built(pld_ir, s, read, range(len(run)))
    if read == "x":
        got = [None if g is None else g - got[0] for g in got]
    _compare(got, want, f"{name} [{shape}]")


@pytest.mark.parametrize("shape", sorted(_SHAPES))
@pytest.mark.parametrize("name", ["ShowPassingFlash", "FadeOut"])
def test_a_succession_remover_before_its_last_member_is_refused(name, shape) -> None:
    """The two removers of V10's priority check (ShowPassingFlash 1,760, FadeOut 174) with a window not their
    own: nonown_members.out keeps each at its end state from its hand-off to the play's end, where this build
    draws it restored (issue #2, under either clock; AD18's to fix). A remover before a Succession's last member
    is refused under the option (the admitted shapes' row 5), with no default clock named."""
    make, anim, read, on0 = _NONOWN[name]
    a, x, b = _SHAPES[shape]
    m, z = make(), _sq(B, (0.0, -2.0, 0.0))
    s = _manim(P.Succession(TL.Wait(a), anim(m, x), TL.Wait(b)), z.animate(run_time=0.1).shift(P.UP),
               mobjects=((m, z) if on0 else (z,)))
    _refused(s, re.escape(f"{name} at ") + ".*" + re.escape(", member 2 of the Succession at ") + ".*" + re.escape(
        f", is not its last member and it removes ") + r"\w+" + re.escape(
        f": under {CLOCK} this build does not yet draw a remover inside a Succession the way the release does") + ".*")


def test_a_remover_at_a_succession_hand_off_is_refused_on_the_default_clock() -> None:
    """handoff_restore.out: Succession(FadeOut(a, 0.5 s), Wait(0.5)) at 10 fps, a a red square of side 1 at (0, 0)
    on the scene, then a 0.1 s marker play. The release holds a at opacity 0 on frames 5-9 and takes it off at
    frame 10; this build writes the FadeOut's restore at its own end, so it would draw a at 1 there (issue #2,
    comment 7649985243): refused by name on the default clock (`Compiler._check_clean_ups`: the FadeOut is not the
    Succession's last member)."""
    want = [(m.group(1) == "on", float(m.group(2))) for m in re.finditer(
        r"^  frame \d+: a (on|off) opacity (\S+)$", (RUNS / "handoff_restore.out").read_text(), re.M)]
    assert [op if on else None for on, op in want][5:10] == [0.0] * 5
    s = TL.Scene(fps=10)
    z, a = _sq_at(G, 0, 3), P.Square(side_length=1, color=R, **SOLID)
    s.add(z, a)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(a, run_time=0.5), TL.Wait(0.5)),
                               z.animate(run_time=0.1).shift(P.UP))
    with pytest.raises(NotImplementedError, match=r"FadeOut at .* removes the Square inside the Succession at .*This "
                       r"build writes that restore at FadeOut's own end; Manim CE writes it only at the "
                       r"Succession's clean-up, when the play ends\. Between the two, the picture may differ"):
        s.to_wire()


@pytest.mark.parametrize("case", ["zero-length member", "ease_in_sine"])
def test_moves_of_one_dot_in_turn_in_a_succession_are_refused(case) -> None:
    """Two members of one Succession on one dot (V10's two small populations, nonown_members.out,
    handoff_paths.out)."""
    d, z = _dot(R), _sq(B, (0.0, -2.0, 0.0))
    g = (P.Succession(_along(d, (0, 0), (1, 0), 0.2), _along(d, (1, 0), (1, 1), 0), _along(d, (1, 1), (2, 1), 0.2))
         if case == "zero-length member" else
         P.Succession(_along(d, (0, 0), (1, 0), 0.3), _along(d, (1, 0), (1, 1), 0.4), rate_func=P.ease_in_sine))
    _refused(_manim(g, z.animate(run_time=0.1).shift(P.UP), mobjects=(d, z)),
             _group_cowrite("MoveAlongPath", "MoveAlongPath", "Dot", "Succession"))


def test_a_succession_member_of_no_length_shows_its_end_at_its_hand_off(pld_ir) -> None:
    """The review's P2-10 (succession_turns.out, zero-length member): Succession(Wait(0.2), the dot
    along (0, 0)->(1, 1) in 0 s, Wait(0.2)); the member's finish is the only thing that moves the
    dot, so losing it shows. Every frame is the run's."""
    d = _dot(R)
    g = P.Succession(TL.Wait(0.2), _move(d, (0, 0), (1, 1), 0), TL.Wait(0.2))
    _compare_run(pld_ir, _turn_scene(g, (d,), (d,)), "zero-length member", "centre")


# -- runs read in place: succession_turns.out, tfc_writers.out, lag_parts.out ----------------------

def _runs_out(name: str = "succession_turns.out") -> dict:
    """A run file in the frame format of succession_turns.py, read in place (absent is a failure):
    per block, per frame, per subject, None where nothing is drawn (off the scene, no ink, no
    opacity), else (centre, box, opacity)."""
    import ast

    out, rows = {}, None
    for line in (RUNS / name).read_text().splitlines():
        if ": covered " in line and not line.startswith(" "):
            rows = out[line.split(": covered ", 1)[0]] = []
        elif line.startswith("  frame ") and rows is not None:
            row = {}
            for part in line.split(": ", 1)[1].split("; "):
                colour, on, rest = part.split(" ", 2)
                centre = ast.literal_eval(rest.split("centre ", 1)[1].split(" box ", 1)[0])
                box = ast.literal_eval(rest.split(" box ", 1)[1].split(" opacity ", 1)[0])
                op = float(rest.split(" opacity ", 1)[1])
                inked = box is not None and (box[2] - box[0] > 1e-6 or box[3] - box[1] > 1e-6)
                row[colour] = (centre, box, op) if on == "on" and op > 1e-6 and inked else None
            rows.append(row)
    return out


def _turn_scene(item, subjects, others=()):
    s = TL.Scene(fps=30, frame_clock="manim")
    z = P.Square(side_length=0.5, color=G, **SOLID).move_to([0.0, 3.0, 0.0])
    s.add(z, *others)
    s.timeline = TL.Sequential(item, z.animate(run_time=0.1).shift(P.UP))
    return s


def _solved_bounds(pld_ir) -> tuple:
    """The built package's solved intervals (`pld-ir dump`, `baked.solved`, in frames): the start of
    the last clip's interval (the marker play after the block's) and the root's end."""
    import subprocess

    dump = subprocess.run([pld_ir.exe, "dump", str(pld_ir.tmp / "scene.pldn")], capture_output=True, text=True,
                          check=True).stdout
    package = json.loads(dump[dump.index("\n{") + 1:] if not dump.lstrip().startswith('{"_type"') else dump)
    solved = package["baked"]["solved"]
    starts = [solved[c["interval"]]["start"] for t in package["composition"]["tracks"] for c in t["clips"]]
    return max(starts), max(e["end"] for e in solved)


def _compare_run(pld_ir, scene, block: str, read: str, run: str = "succession_turns.out", after: int = 3,
                 names: dict | None = None) -> None:
    """The build's frames against the run's block: the build's two plays last the block's play
    and the `after` frames of the play after it (the release's frame count), and on each frame
    what is drawn per colour (presence, and the centre, or the box, and the opacity), N included.
    `names`: the run's subject -> the colour the build draws it in (each subject's own by default).
    Under `read="centres"` the subjects share one colour and are compared as one sorted list of
    centres and opacities."""
    evaluated, _, _, _ = _parity()
    want = _runs_out(run)[block]
    p = pld_ir.build(scene)
    assert p.returncode == 0, p.stderr
    assert _solved_bounds(pld_ir) == (len(want) - after, len(want)), block
    names = names or {}

    def inked(d):
        return d["box"] is not None and d["opacity"] > 1e-6 and \
            (d["box"][2] - d["box"][0] > 1e-6 or d["box"][3] - d["box"][1] > 1e-6)
    for k, row in enumerate(want):
        ds = evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", k)
        if read == "centres":
            colour = next(iter(set(names.values())))
            got = sorted((((d["box"][0] + d["box"][2]) / 2, (d["box"][1] + d["box"][3]) / 2), d["opacity"])
                         for d in ds if d["colour"] == colour and inked(d))
            w = sorted((v[0], v[2]) for v in row.values() if v is not None)
            assert len(got) == len(w), f"{block}: frame {k}: built {got}, the release {w}"
            for (gc, go), (wc, wo) in zip(got, w):
                np.testing.assert_allclose(gc, wc, atol=1e-5, err_msg=f"{block}: frame {k}")
                np.testing.assert_allclose(go, wo, atol=1e-5, err_msg=f"{block}: frame {k} opacity")
            continue
        for subject, w in row.items():
            got = [d for d in ds if d["colour"] == names.get(subject, subject) and inked(d)]
            assert (not got) == (w is None), f"{block}: frame {k}: {subject}: built {got}, the release {w}"
            if w is None:
                continue
            (x0, y0, x1, y1), op = got[0]["box"], got[0]["opacity"]
            if read == "box":
                np.testing.assert_allclose((x0, y0, x1, y1), w[1], atol=2e-3, err_msg=f"{block}: frame {k}: {subject}")
            else:
                np.testing.assert_allclose(((x0 + x1) / 2, (y0 + y1) / 2), w[0], atol=1e-5,
                                           err_msg=f"{block}: frame {k}: {subject}")
            np.testing.assert_allclose(op, w[2], atol=1e-5, err_msg=f"{block}: frame {k}: {subject} opacity")


def _sq05(colour):
    return P.Square(side_length=0.5, color=colour, **SOLID)


def _move(d, a, b, r, rate=None):
    return P.MoveAlongPath(d, P.Line([*a, 0.0], [*b, 0.0]), run_time=r, rate_func=rate or P.linear)


def _block(name):
    """succession_turns.py's block `name` in the SDK: (scene, how it is read)."""
    if name == "Create->FadeOut, Circumscribe alone":
        a = _sq05(B)
        return _turn_scene(P.Circumscribe(a, fade_out=True, run_time=1.4, stroke_width=0.01, color=R), (), (a,)), "box"
    if name == "Create->FadeOut, two Circumscribes in a LaggedStart":
        a, b = _sq05(G), _sq05(G).shift(2 * P.RIGHT)
        g = P.LaggedStart(P.Circumscribe(a, fade_out=True, run_time=1.2, stroke_width=0.01, color=R),
                          P.Circumscribe(b, fade_out=True, run_time=1.2, stroke_width=0.01, color=B), lag_ratio=0.5)
        return _turn_scene(g, (), (a, b)), "box"
    if name == "FadeIn->FadeOut":
        a = _sq05(R)
        return _turn_scene(P.Succession(P.FadeIn(a, run_time=0.1), TL.Wait(1.35), P.FadeOut(a, run_time=0.15)),
                           (a,)), "centre"
    if name == "MoveAlongPath->FadeOut":
        d = _dot(R)
        return _turn_scene(P.Succession(_move(d, (-1, 0), (1, 0), 1.1), TL.Wait(0.25), P.FadeOut(d, run_time=0.15)),
                           (d,), (d,)), "centre"
    if name == "FadeIn->MoveAlongPath":
        d = _dot(R)
        return _turn_scene(P.Succession(P.FadeIn(d, run_time=0.1), _move(d, (-1, 0), (1, 0), 1.1)), (d,)), "centre"
    if name == "FadeIn->MoveAlongPath->FadeOut, the owner's shape":
        d = _dot(R)
        return _turn_scene(P.Succession(P.FadeIn(d, run_time=0.1), _move(d, (-1, 0), (1, 0), 1.1), TL.Wait(0.25),
                                        P.FadeOut(d, run_time=0.15)), (d,)), "centre"
    if name == "FadeIn->MoveAlongPath->FadeOut, two in a LaggedStart":
        d, e = _dot(R), _dot(B)
        s1 = P.Succession(P.FadeIn(d, run_time=0.08), _move(d, (-1, 0), (1, 0), 0.56), P.FadeOut(d, run_time=0.08))
        s2 = P.Succession(P.FadeIn(e, run_time=0.08), _move(e, (-1, -1), (1, -1), 0.56), P.FadeOut(e, run_time=0.08))
        return _turn_scene(P.LaggedStart(s1, s2, lag_ratio=0.45), (d, e)), "centre"
    if name == "builder->FadeOut, ease_in_quad":
        a = _sq05(R)
        return _turn_scene(P.Succession(a.animate(run_time=0.383, rate_func=P.ease_in_quad).shift(P.RIGHT),
                                        P.FadeOut(a, run_time=0.067)), (a,), (a,)), "centre"
    if name == "builder->FadeOut, smooth":
        a = _sq05(R)
        return _turn_scene(P.Succession(a.animate(run_time=1.0).shift(P.RIGHT), P.FadeOut(a, run_time=0.2)),
                           (a,), (a,)), "centre"
    raise KeyError(name)


# succession_turns.out's blocks: the first pair the pass meets, (earlier, later, object, group)
_PAIRS_RUNS = {
    "Create->FadeOut, Circumscribe alone": ("Create", "FadeOut", "RoundedRectangle", "Circumscribe"),
    "Create->FadeOut, two Circumscribes in a LaggedStart": ("Create", "FadeOut", "RoundedRectangle", "Circumscribe"),
    "FadeIn->FadeOut": ("FadeIn", "FadeOut", "Square", "Succession"),
    "MoveAlongPath->FadeOut": ("MoveAlongPath", "FadeOut", "Dot", "Succession"),
    "FadeIn->MoveAlongPath": ("FadeIn", "MoveAlongPath", "Dot", "Succession"),
    "FadeIn->MoveAlongPath->FadeOut, the owner's shape": ("FadeIn", "MoveAlongPath", "Dot", "Succession"),
    "FadeIn->MoveAlongPath->FadeOut, two in a LaggedStart": ("FadeIn", "MoveAlongPath", "Dot", "Succession"),
    "builder->FadeOut, ease_in_quad": ("AnimationBuilder", "FadeOut", "Square", "Succession"),
    "builder->FadeOut, smooth": ("AnimationBuilder", "FadeOut", "Square", "Succession"),
}


@pytest.mark.parametrize("block", sorted(_PAIRS_RUNS))
def test_the_five_pairs_runs_are_refused_as_two_writers_of_one_object(block) -> None:
    """C3's ruling (2026-12-12): the Succession turns table is withdrawn, so every block of
    succession_turns.out (its five pairs, alone, in the owner's shape and inside a LaggedStart)
    is two members of one group writing one object, refused by name under the option. The
    blocks stay as run files; the zero-length member's is a fixture of its own."""
    assert set(_PAIRS_RUNS) | {"zero-length member"} == set(_runs_out())
    scene, _ = _block(block)
    if block.endswith("in a LaggedStart"):  # a group in a group: refused first as a nesting
        _refused(scene, _nesting("LaggedStart", _PAIRS_RUNS[block][3]))
        return
    _refused(scene, _group_cowrite(*_PAIRS_RUNS[block]))


class _Wrap(Animation):
    """A minimal wrapper (tests/test_stand_in.py's `Stand`, at its held run time): plays a copy of
    what it holds in its place."""

    def __init__(self, anim):
        held = anim.copy()
        super().__init__(*held.mobjects, run_time=held.run_time, rate_func=P.linear)
        self.anim = held

    @property
    def animations(self) -> list:
        return [self.anim]

    def _stands_for(self):
        return self.anim

    def _hold(self, held) -> None:
        self.anim = held

    def _stand_in_rate(self, rate):
        return rate


@pytest.mark.parametrize("case", ["F5a", "5e"])
def test_a_builder_after_another_writer_in_a_succession_is_refused(case) -> None:
    """writers_adversarial.out F5a (Rotate then a builder: the release shrinks the square to width 0
    at frame 45, the builder's target being made with it) and writers_partition.out 5e (a builder
    of VGroup(a, c), then one of a): two writers of one family in one Succession."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a, c = P.Square(side_length=2.0), P.Circle().shift(2 * P.RIGHT)
    s.add(a, c)
    if case == "F5a":
        s.timeline = TL.Sequential(P.Succession(P.Rotate(a, np.pi), a.animate(rate_func=P.linear).set_fill(opacity=0.8)))
        _refused(s, _group_cowrite("Rotate", "AnimationBuilder", "Square", "Succession"))
    else:
        g = P.VGroup(a, c)
        s.timeline = TL.Sequential(P.Succession(g.animate.shift(P.RIGHT), a.animate.shift(0.5 * P.UP)))
        _refused(s, _group_cowrite("AnimationBuilder", "AnimationBuilder", "Square", "Succession"))


@pytest.mark.parametrize("case", ["empty builder", "SpringTo"])
def test_a_writer_whose_changes_name_nothing_counts_by_its_receiver(case) -> None:
    """The review's P2-3 (a.animate.set_fill() with no arguments beside a Rotate) and P2-5 (a
    SpringTo, which writes clips of its own, beside a builder)."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    s.add(a)
    if case == "empty builder":
        pair = (a.animate.set_fill(), P.Rotate(a, 1.0))
    else:
        pair = (P.SpringTo(a, (1.0, 0.0, 0.0), stiffness=100.0, damping=10.0, run_time=1.0),
                a.animate.set_fill(opacity=1.0))
    s.timeline = TL.Sequential(TL.Parallel(*pair))
    _refused(s, _cowrite(type(pair[0]).__name__, type(pair[1]).__name__, "Square"))


@pytest.mark.parametrize("case", ["next_to one object", "one path"])
def test_what_a_leaf_only_reads_is_not_its_footprint(case) -> None:
    """The review's P2-6 (two builders placing a and b beside c) and P2-7 (two dots along one
    path): an argument or a path a leaf reads is no object it writes."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a, b, c = P.Square(), P.Circle(), P.Triangle()
    s.add(a, b, c)
    if case == "next_to one object":
        s.timeline = TL.Sequential(TL.Parallel(a.animate.next_to(c, P.LEFT), b.animate.next_to(c, P.RIGHT)))
    else:
        path = P.Line(P.LEFT, P.RIGHT)
        d, e = P.Dot(), P.Dot()
        s.add(d, e)
        s.timeline = TL.Sequential(TL.Parallel(P.MoveAlongPath(d, path), P.MoveAlongPath(e, path)))
    s.to_wire()


def test_a_change_speed_inside_another_wrapper_is_refused() -> None:
    """The review's P2-8: a ChangeSpeed held by another wrapper is in the play's tree."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    s.add(a)
    s.timeline = TL.Sequential(_Wrap(P.ChangeSpeed(a.animate(run_time=0.5).shift(P.RIGHT), speedinfo={0.5: 2.0})))
    _refused(s, re.escape("ChangeSpeed at ") + ".*" + re.escape(f" under {CLOCK}: this build does not draw a "
                                                                 "ChangeSpeed") + ".*")


def test_writers_on_two_branches_of_a_play_are_refused_as_unordered() -> None:
    """The review's P2-9: Rotates of one square in two Successions of a Parallel, far apart in
    time; the build has no order between two branches."""
    s = TL.Scene(fps=30, frame_clock="manim")
    a = P.Square()
    s.add(a)
    s.timeline = TL.Sequential(TL.Parallel(P.Succession(P.Rotate(a, 1.0, run_time=0.2), TL.Wait(1.0)),
                                           P.Succession(TL.Wait(1.0), P.Rotate(a, 1.0, run_time=0.2))))
    _refused(s, re.escape("Rotate at ") + ".*" + re.escape(" and Rotate at ") + ".*" + re.escape(
        " both write Square in the play at ") + ".*" + re.escape(
        f", on two of its branches: under {CLOCK} this build has no order between animations on two branches of a "
        "play, so it does not draw an object both write."))


def _tt(t):
    return t * (2 - t)


def _sq_at(colour, x, y):
    return _sq05(colour).move_to([float(x), float(y), 0.0])


def _short_lagged_scene(form: str, lag, rate, cls: str = "FadeOut"):
    """short_lagged.py's scene: squares a (red, (0, 0)) and b (blue, (0, 1)) on the scene,
    FadeOut(a, b, 0.5 s) under `lag` and `rate`, in the form named, beside Wait(1) at 10 fps,
    then a 0.1 s play of another object. `cls="Uncreate"` plays `Uncreate(VGroup(a, b))` in
    its place: a remover of the same two parts whose clean-up restores nothing."""
    s = TL.Scene(fps=10, frame_clock="manim")
    a, b, z = _sq_at(R, 0, 0), _sq_at(B, 0, 1), _sq05(G).move_to([0.0, 3.0, 0.0])
    s.add(z, a, b)
    x = (P.FadeOut(a, b, run_time=0.5, lag_ratio=lag, rate_func=rate) if cls == "FadeOut" else
         P.Uncreate(P.VGroup(a, b), run_time=0.5, lag_ratio=lag, rate_func=rate))
    item = {"AnimationGroup": lambda: P.AnimationGroup(x), "Succession": lambda: P.Succession(x),
            "leaf": lambda: x}[form]()
    s.timeline = TL.Sequential(TL.Parallel(item, TL.Wait(1.0)), z.animate(run_time=0.1).shift(P.UP))
    return s


@pytest.mark.parametrize("form", ["AnimationGroup", "Succession"])
@pytest.mark.parametrize("lag", [-0.5, -1])
def test_a_short_group_whose_member_lags_its_parts_backwards_is_refused(form, lag) -> None:
    """short_lagged.out (the fourth read's finding 4; G4): a short group holding FadeOut(a, b, 0.5 s)
    under lag -0.5 or -1 and t(2-t), beside Wait(1); the release holds a at 0.25 (lag -0.5) or 1
    (lag -1) on frames 5-9, where this build would take it off at the group's end. The group gives
    the member no exemption, and its ending invisible at progress 1 does not admit it. In the
    Succession the FadeOut meets the clean-up cut first (its group is shorter than its play's
    Wait), so that form's own refusal is held with Uncreate, a remover of the same two parts
    whose clean-up restores nothing."""
    cls = "Uncreate" if form == "Succession" else "FadeOut"
    if form == "Succession":
        with pytest.raises(NotImplementedError, match="FadeOut at .* removes the .* inside the Succession at "):
            _short_lagged_scene(form, lag, _tt).to_wire()
    _refused(_short_lagged_scene(form, lag, _tt, cls), re.escape(f"{form} at ") + ".*" + re.escape(
        f" under {CLOCK}: {cls} at ") + ".*" + re.escape(
        f" lags its 2 parts (lag_ratio {lag!r}) under the rate function _tt, and each part would hold from "
        f"{form}'s end what it shows there. {form} lasts 0.5 s and its play 1.0 s (10 frames); Manim applies {cls} "
        "past its end on each frame to the play's end, each part at its own progress, and only a positive lag under "
        "a rate function that holds its ends keeps every part at its end. ") + ".*")


def test_a_short_lagged_remover_under_a_proved_rate_and_a_positive_lag_builds_the_releases_frames(pld_ir) -> None:
    """short_lagged.out: FadeOut(a, b, 0.5 s, lag_ratio 0.5, smooth) beside Wait(1) builds, every frame
    the run's, N included; so does a short FadeToColor of two squares under its authored smooth (the
    rate checked is the author's, not the one its lowering installs)."""
    _compare_run(pld_ir, _short_lagged_scene("leaf", 0.5, P.smooth), "FadeOut(a, b, lag 0.5, smooth)", "centre",
                 run="short_lagged.out", after=1)
    s = TL.Scene(fps=10, frame_clock="manim")
    a, b = _sq_at(R, 0, 0), _sq_at(B, 0, 1)
    s.add(a, b)
    s.timeline = TL.Sequential(TL.Parallel(P.FadeToColor(P.VGroup(a, b), P.GREEN, run_time=0.5, lag_ratio=0.5,
                                                         rate_func=P.smooth), TL.Wait(1.0)))
    s.to_wire()


def _tfc_scene(block):
    """tfc_writers.py's scene for `block`."""
    s = TL.Scene(fps=10, frame_clock="manim")
    z = _sq05(G).move_to([0.0, 3.0, 0.0])
    a = _sq_at(R, 0, 0)
    if block == "b.animate beside TransformFromCopy(a, b)":
        b = _sq_at(B, 1, 1)
        s.add(z, a, b)
        play = TL.Parallel(b.animate.shift(P.RIGHT), P.TransformFromCopy(a, b))
    else:
        s.add(z, a)
        play = TL.Parallel(P.TransformFromCopy(a, _sq_at(R, 1, 1)), P.TransformFromCopy(a, _sq_at(R, 2, -1)))
    s.timeline = TL.Sequential(play, z.animate(run_time=0.1).shift(P.UP))
    return s


def test_a_transform_from_copy_beside_a_writer_of_its_target_is_refused() -> None:
    """tfc_writers.out (the re-read's finding 1): TransformFromCopy(a, b) writes b, the release's
    Transform(b, a.copy()) run backwards (the later of the two writers, it draws b from a's copy to
    b's start: (0.5, 0.5) on frame 5); beside b.animate it is two writers of b."""
    _refused(_tfc_scene("b.animate beside TransformFromCopy(a, b)"), _cowrite("AnimationBuilder",
                                                                              "TransformFromCopy", "Square"))


def test_two_transforms_from_copies_of_one_source_build_the_releases_frames(pld_ir) -> None:
    """tfc_writers.out: TransformFromCopy(a, b) beside TransformFromCopy(a, c) only reads a, so it
    builds; every frame the run's (a, b and c, all red, compared as one sorted list), N included."""
    _compare_run(pld_ir, _tfc_scene("TransformFromCopy(a, b) beside TransformFromCopy(a, c)"),
                 "TransformFromCopy(a, b) beside TransformFromCopy(a, c)", "centres", run="tfc_writers.out", after=1,
                 names={"a": "red", "b": "red", "c": "red"})


def test_a_move_along_a_path_beside_a_create_of_the_path_meets_the_older_refusal() -> None:
    """read_rows_build.out: a MoveAlongPath beside a Create of its path stays refused by the older
    refusal (the path's drawn range changes while the object walks it), on both clocks."""
    for clock in ("manim", "exact"):
        s = TL.Scene(fps=10, frame_clock=clock)
        d, path = P.Dot(), P.Line(P.LEFT, P.RIGHT)
        s.add(d)
        s.timeline = TL.Sequential(TL.Parallel(P.MoveAlongPath(d, path), P.Create(path)))
        _refused(s, re.escape("MoveAlongPath walks the whole of its path, and this path's visible range changes "
                              "while the object moves along it") + ".*")


def _exported_fixtures(a, b, line, arrow):
    """One of each exported class: name -> animation, on `a` (and `b`, `line`, `arrow` where it takes them)."""
    return {
        "Add": P.Add(a, b, run_time=1.0), "Create": P.Create(a), "Uncreate": P.Uncreate(a),
        "DrawBorderThenFill": P.DrawBorderThenFill(a), "Write": P.Write(a), "Unwrite": P.Unwrite(a),
        "SpiralIn": P.SpiralIn(P.VGroup(a)), "ShowIncreasingSubsets": P.ShowIncreasingSubsets(P.VGroup(a)),
        "ShowSubmobjectsOneByOne": P.ShowSubmobjectsOneByOne(P.VGroup(a)),
        "FadeIn": P.FadeIn(a, target_position=b), "FadeOut": P.FadeOut(a, target_position=b),
        "GrowFromPoint": P.GrowFromPoint(a, b), "GrowFromCenter": P.GrowFromCenter(a),
        "GrowFromEdge": P.GrowFromEdge(a, P.UP), "GrowArrow": P.GrowArrow(arrow),
        "SpinInFromNothing": P.SpinInFromNothing(a),
        "ComplexHomotopy": P.ComplexHomotopy(lambda z, t: z, a), "ApplyWave": P.ApplyWave(a),
        "FocusOn": P.FocusOn(b), "Indicate": P.Indicate(a), "ShowPassingFlash": P.ShowPassingFlash(a),
        "ShowPassingFlashWithThinningStrokeWidth": P.ShowPassingFlashWithThinningStrokeWidth(a),
        "Flash": P.Flash(b), "Wiggle": P.Wiggle(a), "Circumscribe": P.Circumscribe(a),
        "Blink": P.Blink(a), "Homotopy": P.Homotopy(lambda x, y, z, t: (x, y, z), a),
        "MoveAlongPath": P.MoveAlongPath(a, line), "PhaseFlow": P.PhaseFlow(lambda p: p, a),
        "ApplyPointwiseFunction": P.ApplyPointwiseFunction(lambda p: p, a),
        "ApplyComplexFunction": P.ApplyComplexFunction(lambda z: z, a),
        "ApplyMatrix": P.ApplyMatrix([[1, 0], [0, 1]], a), "MatrixTransform": P.MatrixTransform([[1, 0], [0, 1]], a),
        "ApplyPointwiseFunctionToCenter": P.ApplyPointwiseFunctionToCenter(lambda p: p, a),
        "Rotate": P.Rotate(a), "Rotating": P.Rotating(a), "Broadcast": P.Broadcast(a),
        "SpringTo": P.SpringTo(a, (1.0, 0.0, 0.0), stiffness=100.0, damping=10.0, run_time=1.0),
        "FadeToColor": P.FadeToColor(a, P.RED), "ScaleInPlace": P.ScaleInPlace(a, 2.0),
        "ShrinkToCenter": P.ShrinkToCenter(a), "CyclicReplace": P.CyclicReplace(a, b),
        "Swap": P.Swap(a, b), "FadeTransform": P.FadeTransform(a, b),
        "FadeTransformPieces": P.FadeTransformPieces(a, b), "TransformFromCopy": P.TransformFromCopy(b, a),
        "ClockwiseTransform": P.ClockwiseTransform(a, b), "CounterclockwiseTransform": P.CounterclockwiseTransform(a, b),
        "TransformMatchingShapes": P.TransformMatchingShapes(a, b),
        "ReplacementTransform": P.ReplacementTransform(a, b),
        "Wait": TL.Wait(1.0), "Hold": TL.Hold(),
        "SmoothedVectorizedHomotopy": P.SmoothedVectorizedHomotopy(lambda x, y, z, t: (x, y, z), a),
        "AnimationGroup": P.AnimationGroup(P.Rotate(a)),
        "LaggedStart": P.LaggedStart(P.Rotate(a)), "Succession": P.Succession(P.Rotate(a)),
        "LaggedStartMap": P.LaggedStartMap(P.Rotate, P.VGroup(a)),
        "ChangeSpeed": P.ChangeSpeed(P.Rotate(a), speedinfo={0.5: 2.0}),
        "AnimationBuilder": a.animate.next_to(b, P.LEFT),
        "AddUpdater": P.AddUpdater(a, lambda m, dt: m.shift(P.RIGHT * dt)),
        "RemoveUpdater": P.RemoveUpdater(a, lambda m, dt: m.shift(P.RIGHT * dt)),
        "ClearUpdaters": P.ClearUpdaters(a),
        "SuspendUpdating": P.SuspendUpdating(a), "ResumeUpdating": P.ResumeUpdating(a),
        "Do": P.Do(lambda: None),
        "ChangingDecimal": _on_a_number(lambda d: P.ChangingDecimal(d, lambda t: 5 * t)),
        "ChangeDecimalToValue": _on_a_number(lambda d: P.ChangeDecimalToValue(d, 5)),
    }


def _on_a_number(make):
    """`make(number)` on a DecimalNumber of its own, under a provider that answers its structure
    (V6's numbers declare their glyphs when made, and a value animation makes the number a
    following one at its line)."""
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        return make(P.DecimalNumber(0))


# The ratchet's table (C3's rulings of 2026-12-12): every exported class and what it writes, declared
# by hand from the release's source (manim 0.20.1) and this build's presence, as `_exported_fixtures`
# builds it: `a` its first object, `b` a second, `line` a path, `arrow` an Arrow, `own` objects the
# animation makes (which no author reaches). A target this build puts on screen at the end is
# written (it reads the target there, where the release copies it at the start). What a class only
# reads (a source, a point, a path, a builder's argument) is no write.
_A_ = ("a",)
_RECEIVERS = {
    **{n: _A_ for n in (
        "AnimationGroup", "ApplyComplexFunction", "ApplyMatrix", "ApplyPointwiseFunction",
        "ApplyPointwiseFunctionToCenter", "ApplyWave", "Blink", "ChangeSpeed", "ComplexHomotopy", "Create",
        "DrawBorderThenFill", "FadeToColor", "GrowFromCenter", "GrowFromEdge", "Homotopy", "Indicate", "LaggedStart",
        "LaggedStartMap", "MatrixTransform", "PhaseFlow", "Rotate", "Rotating", "ScaleInPlace",
        "ShowIncreasingSubsets", "ShowPassingFlash", "ShowSubmobjectsOneByOne", "ShrinkToCenter",
        "SmoothedVectorizedHomotopy", "SpinInFromNothing", "SpiralIn", "SpringTo", "Succession", "Uncreate", "Unwrite",
        "Wiggle", "Write", "FadeIn", "FadeOut", "GrowFromPoint", "MoveAlongPath", "AnimationBuilder")},
    "Wait": (), "Hold": (),
    "Add": ("a", "b"),  # puts both on
    "GrowArrow": ("arrow",),
    "TransformFromCopy": ("a", "own"),  # made as (b, a): the release's Transform(a, b.copy()) backwards
    "ReplacementTransform": ("a", "b", "own"),  # writes a, then puts b on in its place
    "ClockwiseTransform": ("a", "b", "own"),  # the release's Transform(a, b) copies b; this build puts b on
    "CounterclockwiseTransform": ("a", "b", "own"),
    "FadeTransform": ("a", "b", "own"),  # Group(a, b.copy()), then b put on
    "FadeTransformPieces": ("a", "b", "own"),
    "TransformMatchingShapes": ("a", "b", "own"),  # a's pieces, then b put on
    "CyclicReplace": ("a", "b"),  # Group(a, b)
    "Swap": ("a", "b"),
    "FocusOn": ("own",),  # a Dot it makes
    "Flash": ("own",),  # lines it makes around b's centre when made
    "Circumscribe": ("own",),  # a frame it makes around a when made
    "Broadcast": ("own",),  # copies of a made when made
    "ShowPassingFlashWithThinningStrokeWidth": ("own",),  # copies of a made when made
    # An updater item writes no property and stands only between the root Sequential's children:
    # its footprint is its handle's.
    "AddUpdater": ("a",), "RemoveUpdater": ("a",), "ClearUpdaters": ("a",),
    "SuspendUpdating": ("a",), "ResumeUpdating": ("a",),
    # A `Do` runs a Python function at its instant and names no object: it writes nothing.
    "Do": (),
    # V6: the number's value tracker (its one key) and the number it puts on screen, both of its own
    "ChangingDecimal": ("own",),
    "ChangeDecimalToValue": ("own",),
}


def test_every_exported_animation_writes_exactly_what_its_class_declares() -> None:
    """C3's rulings (2026-12-12; the fourth read's finding 10), an exact ratchet: every exported
    class is declared in `_RECEIVERS`, built on its fixture under the option, and its leaves'
    footprints (`_footprint`), read as the pass reads them, touch exactly the
    declared objects' families (and nodes of its own only where `own` is declared for writes). A
    new class fails until it is declared, whatever objects it takes, directly or in a group."""
    from palladion.animation.updaters import UpdaterRefused
    from palladion.timeline.compile import Compiler

    def leaves(x):
        if isinstance(x, AnimationGroup):
            for m in x.animations:
                yield from leaves(m)
        else:
            yield x

    def objects():
        return (P.Square(), P.Circle().shift(2 * P.RIGHT), P.Line(3 * P.LEFT, 3 * P.LEFT + P.UP),
                P.Arrow(P.DOWN, 2 * P.DOWN))

    exported = {n for n in P.__all__ if isinstance(getattr(P, n), type) and issubclass(getattr(P, n), Animation)}
    names = set(_exported_fixtures(*objects()))
    assert names == exported | {"AnimationBuilder"} == set(_RECEIVERS), \
        (sorted(exported - names), sorted(names ^ set(_RECEIVERS)))
    fp = Compiler._footprint
    for name in sorted(names):
        a, b, line, arrow = objects()
        x = _exported_fixtures(a, b, line, arrow)[name]
        W: dict = {}
        with pytest.MonkeyPatch.context() as mp:
            mp.setattr(Compiler, "_footprint", staticmethod(lambda leaf: W.update(fp(leaf)) or fp(leaf)))
            s = TL.Scene(fps=10, frame_clock="manim")
            s.add(a, b, line, arrow)
            s.timeline = TL.Sequential(x)
            try:
                s.to_wire()
            except (NotImplementedError, UpdaterRefused):  # a refusal after the pass read them (Blink, an
                pass  # updater item under this clock), or before it
        if not W:  # refused before the pass (ChangeSpeed, an elastic Hold): read on its own
            for leaf in leaves(x):
                W.update(fp(leaf))
        fam = {k: {id(n) for n in o.family_nodes()} for k, o in (("a", a), ("b", b), ("line", line),
                                                                  ("arrow", arrow))}
        every = set().union(*fam.values())
        declared, got = _RECEIVERS[name], set(W)
        for k, ids in fam.items():
            if k in declared:
                assert ids <= got, (name, k)
            else:
                assert not (ids & got), (name, k)
        assert bool(got - every) == ("own" in declared), (name, "own")


def test_rate_functions_taken_as_proved_hold_their_ends_and_rise() -> None:
    """`_PROVED_RATES`: each holds 0 below 0 and 1 above 1, is 0 at 0 and 1 at 1, and does not fall
    within [0, 1] (sampled)."""
    from palladion import rate as RATE
    from palladion.timeline.compile import Compiler

    t = np.linspace(0.0, 1.0, 4001)
    for n in Compiler._PROVED_RATES:
        f = getattr(RATE, n)
        assert float(f(-0.5)) == 0.0 and float(f(1.5)) == 1.0 and float(f(0.0)) == 0.0 and \
            abs(float(f(1.0)) - 1.0) < 1e-12, n
        v = np.array([float(f(x)) for x in t])
        assert np.all(np.diff(v) >= -1e-12) and v.max() <= 1.0 + 1e-12, n


# -- the fifth read: nested frames, scaled members, a rigid carrier, read rows, the frame-count property --

def _nested_out() -> dict:
    """nested_frames.out (the release): per block, (marker start, root end) and its frame lines' text."""
    out, cur = {}, None
    for line in (RUNS / "nested_frames.out").read_text().splitlines():
        if ": marker start " in line and not line.startswith(" "):
            name, rest = line.split(": marker start ")
            start, end = (int(v) for v in rest.split(", root end "))
            cur = out[name] = ((start, end), [])
        elif line.startswith("  frame ") and cur is not None:
            cur[1].append(line.split(": ", 1)[1])
    return out


def _nested_scene(name: str, clock: str = "manim", rate=P.linear):
    """nested_frames.py's scene for block `name` (squares of side 0.5, filled; a 0.1 s play of
    another object after it), as nested_frames_build.py builds it; `rate` is the Homotopy's."""
    fps = 30 if name in ("nested Succession", "scaled member, one member") else 10
    s = TL.Scene(fps=fps, frame_clock=clock)
    z = _sq_at(G, 0, 3)
    s.add(z)
    shift_x = lambda x, y, z, t: (x + t, y, z)  # noqa: E731
    if name == "nested Succession":
        a, b = _sq_at(R, 0, 0), _sq_at(R, 0, 1)
        s.add(a, b)
        play = P.AnimationGroup(P.Succession(P.FadeToColor(P.VGroup(a, b), P.GREEN, run_time=3.7, lag_ratio=0.5,
                                                           rate_func=P.smooth)))
    elif name == "scaled member, two members":
        a, b, c = _sq_at(R, -2, -1), _sq_at(R, -1, -1), _sq_at(B, 0, 0)
        s.add(a, b, c)
        play = TL.Parallel(P.AnimationGroup(P.FadeToColor(P.VGroup(a, b), P.GREEN, run_time=0.5, lag_ratio=0.5,
                                                          rate_func=P.smooth),
                                            P.Homotopy(shift_x, c, run_time=0.5, rate_func=rate)), TL.Wait(1.0))
    elif name == "scaled member, one member":
        a, b = _sq_at(R, 0, 0), _sq_at(B, 0, 1)
        s.add(a, b)
        play = P.AnimationGroup(P.Homotopy(shift_x, P.VGroup(a, b), run_time=23 / 30, lag_ratio=0.5, rate_func=rate))
    else:
        from palladion.core.nodes import Camera

        a, b = _sq_at(R, 0, 0), _sq_at(B, 0, 1)
        g = P.InWorld(a, b)
        s.add(Mobject(Camera(key="camera")), g)
        lag = 0.4 if name.endswith("lag 0.4") else 0.2
        play = TL.Parallel(P.FadeOut(g, run_time=0.5, lag_ratio=lag, rate_func=P.linear), TL.Wait(1.0))
    s.timeline = TL.Sequential(play, z.animate(run_time=0.1).shift(P.UP))
    return s


def _xs(pld_ir, frames: int, colours: dict) -> list:
    """Per frame, each subject's centre x (drawn in its colour), in `colours`' order."""
    evaluated, _, _, _ = _parity()
    rows = []
    for k in range(frames):
        ds = evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", k)
        vals = []
        for n, col in colours.items():
            got = [d for d in ds if d["colour"] == col and d["box"] is not None]
            assert got, f"frame {k}: {n} not drawn"
            vals.append((got[0]["box"][0] + got[0]["box"][2]) / 2)
        rows.append(vals)
    return rows


def _parse_xs(line: str) -> list:
    parts = line.split()
    return [float(parts[i + 2]) for i in range(0, len(parts), 3)]


def test_a_succession_in_a_group_is_refused_under_the_option_and_builds_the_releases_count_on_the_default(
        pld_ir) -> None:
    """nested_frames.out (the fifth read's finding 1): AnimationGroup(Succession(FadeToColor(VGroup(a, b),
    3.7 s, lag 0.5, smooth))) at 30 fps is a nesting, refused by the admitted shapes under the option; on the
    default clock it builds, the marker starting on 111 and the root ending on 114, as in the release."""
    _refused(_nested_scene("nested Succession"), _nesting("AnimationGroup", "Succession"))
    p = pld_ir.build(_nested_scene("nested Succession", "exact"))
    assert p.returncode == 0, p.stderr
    assert _solved_bounds(pld_ir) == _nested_out()["nested Succession"][0]


@pytest.mark.parametrize("rate", ["linear", "lambda t: t"])
@pytest.mark.parametrize("block, colours", [("scaled member, two members", {"c": "blue"}),
                                            ("scaled member, one member", {"a": "red", "b": "blue"})])
def test_a_scaled_member_spanning_its_groups_window_is_clipped_to_its_end(pld_ir, block, colours, rate) -> None:
    """nested_frames.out (the fifth read's finding 2): a member whose window is its whole group, on the
    group's scaled clock, is clipped to its end as the release's group clips it; a leaf played alone
    keeps its unclipped progress. FadeToColor(VGroup(a, b), 0.5 s, lag 0.5, smooth) beside
    Homotopy(c, 0.5 s) in one AnimationGroup beside Wait(1) at 10 fps (c holds x 1 on frames 5-10), and
    AnimationGroup(Homotopy(VGroup(a, b), 23/30 s, lag 0.5)) at 30 fps (frame 24: a and b at their
    ends), each under P.linear and under `lambda t: t` (the release's linear clips its input, a lambda
    does not: the parts start at -0.5 and end at 1.5 under it), every frame the release's."""
    name = block if rate == "linear" else f"{block}, rate lambda t: t"
    bounds, lines = _nested_out()[name]
    p = pld_ir.build(_nested_scene(block, rate=P.linear if rate == "linear" else (lambda t: t)))
    assert p.returncode == 0, p.stderr
    assert _solved_bounds(pld_ir) == bounds
    got = _xs(pld_ir, bounds[1], colours)
    for k, line in enumerate(lines):
        assert got[k] == pytest.approx(_parse_xs(line), abs=1e-5), f"frame {k}"


@pytest.mark.parametrize("block", ["rigid carrier", "rigid carrier, lag 0.4"])
def test_a_lagged_fade_of_a_rigid_carriers_members_builds_the_releases_frames(pld_ir, block) -> None:
    """nested_frames.out (the fifth read's finding 3): FadeOut(InWorld(a, b), 0.5 s, lag 0.2, linear)
    beside Wait(1) at 10 fps, against the release's VGroup: the carrier paints nothing and is no part,
    so the fade has two parts and ends invisible; every frame's drawn opacities are the release's. At lag
    0.4 (the sixth read's finding 1) the last part's sub-alpha at frame 5 is 1.4 - 0.4 = 0.9999999999999999,
    and the turn-back check is not asked for a proved rate under a positive lag."""
    import struct
    import subprocess

    (bounds, lines) = _nested_out()[block]
    p = pld_ir.build(_nested_scene(block))
    assert p.returncode == 0, p.stderr
    assert _solved_bounds(pld_ir) == bounds
    for k, line in enumerate(lines):
        parts = line.split()
        want = [round(float(parts[i + 2]), 6) for i in range(0, len(parts), 3) if parts[i + 1] == "on"]
        want = [w for w in want if w > 1e-6]
        snap = json.loads(subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / "scene.pldn"), "--frame", str(k)],
                                         capture_output=True, text=True, check=True).stdout)
        got = [struct.unpack(">f", bytes.fromhex(d["opacity"].split(":")[1]))[0]
               for c in snap["tier1"].get("cards", []) for d in c.get("draws", [])]
        assert sorted(got) == pytest.approx(sorted(want), abs=1e-6), f"frame {k}"


def _read_row_scene(name: str, clock: str = "manim"):
    """read_rows.py's scene for block `name` at 10 fps: a red square a at (-2, 0) (on the scene unless
    the reader puts it on), a blue square b at (0, 1), the reader beside a writer of what it reads (b
    shifted right, or moved along (-1, -1)-(1, -1) linearly: "beside a move"), then a 0.1 s marker."""
    s = TL.Scene(fps=10, frame_clock=clock)
    z = _sq_at(G, 0, 3)
    s.add(z)
    base = name[:-len(" beside a move")] if name.endswith(" beside a move") else name
    a, b = _sq_at(R, -2, 0), _sq_at(B, 0, 1)
    if base == "MoveAlongPath":  # a and its path, no b
        path = P.Line(P.LEFT, P.RIGHT)
        s.add(a, path)
        play = [path.animate.shift(P.UP), P.MoveAlongPath(a, path)]
    else:
        s.add(b, *(() if base in ("FadeIn target_position", "GrowFromPoint", "FocusOn", "TransformFromCopy source")
                   else (a,)))
        reader = {"FadeIn target_position": lambda: P.FadeIn(a, target_position=b),
                  "FadeOut target_position": lambda: P.FadeOut(a, target_position=b),
                  "GrowFromPoint": lambda: P.GrowFromPoint(a, b),
                  "builder next_to": lambda: a.animate.next_to(b, P.DOWN),
                  "builder move_to": lambda: a.animate.move_to(b),
                  "builder align_to": lambda: a.animate.align_to(b, P.LEFT),
                  "FocusOn": lambda: P.FocusOn(b, color=P.RED, run_time=1),
                  "TransformFromCopy source": lambda: P.TransformFromCopy(b, a)}[base]()
        writer = (P.MoveAlongPath(b, P.Line([-1.0, -1.0, 0.0], [1.0, -1.0, 0.0]), rate_func=P.linear)
                  if name.endswith(" beside a move") else b.animate.shift(P.RIGHT))
        play = [writer, reader]
    s.timeline = TL.Sequential(TL.Parallel(*play), z.animate(run_time=0.1).shift(P.UP))
    return s


_MATCHING_ROWS = ["FadeIn target_position", "FadeOut target_position", "builder next_to", "builder move_to",
                  "builder align_to", "FocusOn", "MoveAlongPath", "FadeOut target_position beside a move",
                  "builder next_to beside a move", "builder move_to beside a move", "FocusOn beside a move",
                  "GrowFromPoint", "TransformFromCopy source"]


@pytest.mark.parametrize("name", _MATCHING_ROWS)
def test_a_reader_beside_a_writer_of_what_it_reads_builds_the_releases_frames(pld_ir, name) -> None:
    """read_rows.out (the fifth read's finding 4; C3's ruling of 2026-12-12: a read is no write): each
    reader beside a shift or a move of the object it reads builds under the option, every frame the
    release's (every subject compared as one sorted list of centre and opacity; a path, drawn, is not a
    subject), N included. A refusal of any of them fails here."""
    evaluated, _, _, _ = _parity()
    want = _runs_out("read_rows.out")[name]
    p = pld_ir.build(_read_row_scene(name))
    assert p.returncode == 0, p.stderr
    assert _solved_bounds(pld_ir) == (len(want) - 1, len(want)), name
    for k, row in enumerate(want):
        ds = [d for d in evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", k)
              if d["colour"] != "green" and d["box"] is not None and d["opacity"] > 1e-6 and
              (d["box"][2] - d["box"][0] > 1e-6 or d["box"][3] - d["box"][1] > 1e-6) and
              not (name == "MoveAlongPath" and d["box"][3] - d["box"][1] < 0.1)]
        got = sorted(((d["box"][0] + d["box"][2]) / 2, (d["box"][1] + d["box"][3]) / 2, d["opacity"]) for d in ds)
        rel = sorted((v[0][0], v[0][1], v[2]) for v in row.values() if v is not None)
        assert len(got) == len(rel), f"{name}: frame {k}: built {got}, the release {rel}"
        for g, r in zip(got, rel):
            np.testing.assert_allclose(g, r, atol=2e-5, err_msg=f"{name}: frame {k}")


@pytest.mark.parametrize("name", ["GrowFromPoint beside a move", "TransformFromCopy source beside a move"])
def test_a_source_read_at_begin_after_a_writers_begin_builds_as_on_the_default_clock(pld_ir, name) -> None:
    """read_rows_build.out: GrowFromPoint's point and TransformFromCopy's source, read at begin
    (growing.py:93-96, transform.py:199-204) after a MoveAlongPath listed first has moved the object,
    build under the option and draw what the default clock draws on every frame: a difference from the
    release of trunk's (section 10's known differences, owner AD18), none of the option's."""
    evaluated, _, _, _ = _parity()
    n = len(_runs_out("read_rows.out")[name])
    got = {}
    for clock in ("manim", "exact"):
        p = pld_ir.build(_read_row_scene(name, clock))
        assert p.returncode == 0, (clock, p.stderr)
        got[clock] = [sorted(((d["colour"], d["box"], d["opacity"])
                              for d in evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", k)
                              if d["colour"] != "green"), key=repr) for k in range(n - 1)]
    assert got["manim"] == got["exact"]


@pytest.mark.parametrize("what", ["the play", "a member", "unreadable"])
def test_a_length_other_than_manims_count_or_unreadable_is_stopped_by_name(monkeypatch, what) -> None:
    """The option's frame-count property (`Compiler._f1_counts`), per play and per member, failing closed:
    forced on Succession(a 0.2 s, a 0.3 s shift) beside a 1 s shift at 30 fps by taking a frame from what the
    check alone reads (the layout keeps its own), or by giving it a beat of no fixed length."""
    from palladion.core import timing as T
    from palladion.timeline.compile import Compiler

    def scene():
        s = TL.Scene(fps=30, frame_clock="manim")
        a, b, c = _sq_at(R, -2, 0), _sq_at(R, 0, 0), _sq_at(R, 2, 0)
        s.add(a, b, c)
        s.timeline = TL.Sequential(TL.Parallel(
            P.Succession(a.animate(run_time=0.2).shift(P.UP), b.animate(run_time=0.3).shift(P.UP)),
            c.animate(run_time=1).shift(P.UP)))
        return s
    scene().to_wire()
    check, frames, bounds = Compiler._f1_counts, Compiler.frames, Compiler._f1_bounds

    def forced(self):
        if what == "the play":
            self.frames = lambda child: frames(self, child) - 1
        elif what == "a member":
            def short(g, ctx):
                n, b, c, sh = bounds(self, g, ctx)
                return n, [b[0], b[1] - 1, *b[2:]], c, sh
            self._f1_bounds = short
        else:
            iv = next(iv for a, iv in self.leaves if isinstance(a, Animation) and a.run_time == 1)
            iv.max = T.Flicks(iv.min + 1)
        check(self)
    monkeypatch.setattr(Compiler, "_f1_counts", forced)
    text = {"the play": "Parallel at .* comes out 30 frames long, where Manim's count for it is 29",
            "a member": re.escape("AnimationBuilder at ") + r".* comes out (\d+) frames long, where Manim's count from "
                        r"its hand-off to the next \(frames 0 to \d+\) is (?!\1)\d+",
            "unreadable": re.escape("cannot read the length of ") + ".*" + re.escape(
                "(a beat of it is not of a fixed length)")}[what]
    with pytest.raises(RuntimeError, match="internal error: " + text):
        scene().to_wire()


# -- the admitted shapes (C3's ruling of 2026-12-12; page v7): admitted_shapes.out, every block, every frame ------

_ADMITTED_RATES = {"linear": P.linear, "smooth": P.smooth, "rush_from": P.rush_from, "double_smooth": P.double_smooth,
                   "rush_into": P.rush_into, "lambda": lambda t: t}
_SPOTS = [(x, y) for y in (-3.0, -1.5, 0.0, 1.5) for x in (-6.0, -4.5, -3.0, -1.5, 0.0, 1.5, 3.0, 4.5)]


def _admitted_scene(spec: dict, clock: str = "manim"):
    """admitted_shapes.py's scene for a block's spec, as the release made it: its squares in the order made, the
    play, then a 0.1 s play of a marker (green, (0, 3))."""
    s = TL.Scene(fps=spec["fps"], frame_clock=clock)
    z = _sq_at(G, 0, 3)
    s.add(z)
    made: list = []

    def sq():
        x, y = _SPOTS[len(made)]
        q = _sq_at(R, x, y)
        made.append(q)
        s.add(q)
        return q

    def leaf(m):
        rate = _ADMITTED_RATES[m["rate"]]
        if m["k"] == "shift":
            return sq().animate(run_time=m["rt"], rate_func=rate).shift(P.RIGHT)
        if m["k"] == "fade":
            return P.FadeOut(sq(), run_time=m["rt"], rate_func=rate)
        if m["k"] == "lagfade":
            p = sq()
            x, y = _SPOTS[len(made) - 1]
            q = _sq_at(R, x, y + 0.6)
            made.append(q)
            s.add(q)
            return P.FadeOut(P.VGroup(p, q), lag_ratio=0.5, run_time=m["rt"], rate_func=rate)
        if m["k"] == "fadein":
            x, y = _SPOTS[len(made)]
            q = _sq_at(R, x, y)
            made.append(q)
            return P.FadeIn(q, run_time=m["rt"], rate_func=rate)
        return TL.Wait(m["rt"])

    def item(m):
        if "k" in m:
            return leaf(m)
        if "c" in m:
            if m["c"] in ("ShowPassingFlashWithThinningStrokeWidth", "Broadcast"):
                x, y = _SPOTS[len(made)]
                c = P.Circle(radius=0.5, color=B, stroke_width=4, fill_opacity=0).move_to([x, y, 0.0])
                made.append(c)
                s.add(c)
                g = {"ShowPassingFlashWithThinningStrokeWidth": P.ShowPassingFlashWithThinningStrokeWidth,
                     "Broadcast": P.Broadcast}[m["c"]](c)
                s._composites = [*getattr(s, "_composites", ()), g]
                return g
            if m["c"] == "TransformMatchingShapes":
                src = P.VGroup(sq(), sq())
                (x1, y1), (x2, y2) = _SPOTS[len(made)], _SPOTS[len(made) + 1]
                t1 = _sq_at(R, x1, y1)
                t2 = P.Circle(radius=0.25, color=R, fill_opacity=1, stroke_width=0).move_to([x2, y2, 0.0])
                made.extend([t1, t2])
                return P.TransformMatchingShapes(src, P.VGroup(t1, t2))
            g = {"Flash": P.Flash, "Circumscribe": P.Circumscribe, "Blink": P.Blink}[m["c"]](sq())
            if m["c"] in _COMPOSITES:
                s._composites = [*getattr(s, "_composites", ()), g]
            return g
        kw = {} if m["rt"] is None else {"run_time": m["rt"]}
        if m["g"] == "LaggedStartMap":
            mob = P.VGroup(*[sq() for _ in range(m["n"])])
            return P.LaggedStartMap(P.FadeOut, mob, arg_creator=lambda q: (q,), lag_ratio=m["lag"],
                                    rate_func=_ADMITTED_RATES[m["rate"]], **kw)
        cls = {"AnimationGroup": P.AnimationGroup, "LaggedStart": P.LaggedStart, "Succession": P.Succession}[m["g"]]
        return cls(*[leaf(x) for x in m["members"]], lag_ratio=m["lag"], rate_func=_ADMITTED_RATES[m["rate"]], **kw)
    items = [item(m) for m in spec["items"]]
    s.timeline = TL.Sequential(TL.Parallel(*items) if len(items) > 1 else items[0], z.animate(run_time=0.1).shift(P.UP))
    return s


@functools.cache
def _admitted_blocks() -> dict:
    """admitted_shapes.out, read in place: name -> (spec, (marker start, root end), per frame of the play the
    sorted (x, y, opacity) of everything drawn but the marker)."""
    out, cur = {}, None
    for line in (RUNS / "admitted_shapes.out").read_text().splitlines():
        if ": marker start " in line and not line.startswith(" "):
            name, rest = line.split(": marker start ", 1)
            counts, spec = rest.split("; spec ", 1)
            start, end = (int(v) for v in counts.split(", root end "))
            cur = out[name] = (json.loads(spec), (start, end), [])
        elif line.startswith("  frame") and cur is not None:
            head, body = line.strip().split(":", 1)
            span = head.split()[1]
            a, b = (int(v) for v in span.split("-")) if "-" in span else (int(span), int(span))
            row = sorted(tuple(float(v) for v in e.split(",")) for e in body.split())
            cur[2].extend([row] * (b - a + 1))
    return out


_COMPOSITES = ("Flash", "ShowPassingFlashWithThinningStrokeWidth", "Circumscribe", "Broadcast")


def _admitted_stroke(scene) -> float:
    """The centre tolerance for a partially drawn stroke of one of the four composites in a block's scene: half
    the widest stroke its members draw, in scene units (Manim's w is w * 0.01: `measure.ink_box`), plus 2e-5. The
    release measures a centre from its points' box and the build from its ink box, and a partial stroke's caps
    move the ink box's centre by up to half the stroke's width. 0.0 where the scene has none of the four."""
    from palladion.timeline.animation import played

    widths = [h.get_stroke_width() for g in getattr(scene, "_composites", ()) for m in g.animations
              for h in played(m).mobjects if hasattr(h, "get_stroke_width")]
    return max(widths) * 0.01 / 2 + 2e-5 if widths else 0.0


def _admitted_draws(evaluated, exe: str, package, k: int) -> list:
    """evaluated.draws at frame `k`, each with `partial`: a stroke one of whose subpaths ends away from where it
    starts (a composite's partially drawn stroke, or its open line), read from the subpaths evaluated.draws hands
    measure.ink_box. A full circle (the composite's unchanged source, a full Broadcast ring) ends where it starts,
    so it is not partial."""
    seen, real = [], evaluated.measure.ink_box

    def spy(subpaths, **kw):
        seen.append(not kw["filled"] and any(np.abs(q[0] - q[-1]).max() > 1e-6 for q in subpaths))
        return real(subpaths, **kw)
    evaluated.measure.ink_box = spy
    try:
        ds = evaluated.draws(exe, package, k)
    finally:
        evaluated.measure.ink_box = real
    assert len(seen) == len(ds)
    return [dict(d, partial=p) for d, p in zip(ds, seen)]


def _admitted_diff(exe: str, package, rows: list, stroke: float = 0.0) -> tuple[list, float, float]:
    """The built package against a block's rows: the frames where what is drawn but the marker (its green left
    out; each draw's ink-box centre and opacity) differs from the release's. Each thing the release drew is
    matched to an unmatched draw within 2e-5 in centre and opacity; failing that, where `stroke` is given (a
    block with one of the four composites, `_admitted_stroke`), to a partially drawn stroke (`_admitted_draws`)
    within `stroke` in centre and 2e-5 in opacity: the composite's unchanged source and a full Broadcast ring
    keep 2e-5. Also the largest centre and opacity differences met over the matched frames."""
    evaluated, _, _, _ = _parity()
    bad, dc, do = [], 0.0, 0.0
    for k, want in enumerate(rows):
        ds = [d for d in _admitted_draws(evaluated, exe, package, k) if d["colour"] != "green" and
              d["box"] is not None and d["opacity"] > 1e-6 and
              (d["box"][2] - d["box"][0] > 1e-6 or d["box"][3] - d["box"][1] > 1e-6)]
        got = sorted(((d["box"][0] + d["box"][2]) / 2, (d["box"][1] + d["box"][3]) / 2, d["opacity"],
                      d["partial"]) for d in ds)
        left, ok = list(got), len(got) == len(want)

        def dist(g, w):
            return max(abs(g[0] - w[0]), abs(g[1] - w[1])), abs(g[2] - w[2])
        for w in want if ok else ():
            near = [g for g in left if dist(g, w)[0] <= 2e-5 and dist(g, w)[1] <= 2e-5] or \
                [g for g in left if g[3] and stroke and dist(g, w)[0] <= stroke and dist(g, w)[1] <= 2e-5]
            if not near:
                ok = False
                break
            g = min(near, key=lambda g: dist(g, w))
            dc, do = max(dc, dist(g, w)[0]), max(do, dist(g, w)[1])
            left.remove(g)
        if not ok:
            bad.append((k, [g[:3] for g in got], want))
    return bad, dc, do


def _admitted_refusal(spec: dict) -> str | None:
    """What refuses a block of admitted_shapes.out under the option, or None where it builds: Blink (not on the
    list: its default is two writers of one object), a Succession with a remover before its last member (row 5),
    and a composite shorter than its play that leaves something drawn at its end (the guard, G3); beside a
    shorter item or one as long it builds."""
    items = spec["items"]
    if any(m.get("c") == "Blink" for m in items):
        return re.escape("Blink at ") + ".*" + re.escape(f": this build does not yet draw a Blink under {CLOCK}")
    for m in items:
        if m.get("g") == "Succession" and any(x["k"] in ("fade", "lagfade") for x in m["members"][:-1]):
            return (r"\w+ at .*, member \d+ of the Succession at .*, is not its last member and it removes \w+: "
                    + re.escape(f"under {CLOCK} this build does not yet draw a remover inside a Succession the way "
                                "the release does"))
    own = {"Flash": 1.0, "ShowPassingFlashWithThinningStrokeWidth": 1.0, "Circumscribe": 1.0, "Broadcast": 3.0,
           "TransformMatchingShapes": 1.0}  # each class's default run time
    for m in items:
        if "c" in m and any(x.get("rt", 0) > own[m["c"]] for x in items if x is not m):
            return re.escape(f"{m['c']} at ") + ".*" + re.escape(f" under {CLOCK}: ") + r"\w+ would (leave|come on) "
    return None


# The unit suite's fixed sample of admitted_shapes.out (C3: under about 10 s on a 4-core runner): the first block
# of each kind, a Succession refused for an earlier remover, each composite alone at 15 fps, Blink, and two
# Successions side by side at 60 fps; the
# premerge job `c3-frame-clock-shapes` (ci/jobs.d/c3.toml) runs every block (PALLADION_ADMITTED_SHAPES=all).
_ADMITTED_SAMPLE = ("wait 0", "leaf 6", "parallel 30", "group 54", "group in parallel 84", "succession 108",
                    "succession in parallel 138", "group and succession in parallel 162",
                    "succession, no remover 174", "succession, no remover, in parallel 204",
                    "group and succession, no remover, in parallel 228", "succession, last member removes 240",
                    "succession, last member removes, in parallel 241",
                    "AnimationGroup beside a longer and a shorter leaf 260",
                    "LaggedStart beside a longer and a shorter leaf 266",
                    "LaggedStartMap beside a longer and a shorter leaf 272",
                    "Succession beside a longer and a shorter leaf 278", "Flash alone 285",
                    "ShowPassingFlashWithThinningStrokeWidth alone 288", "Circumscribe alone 291",
                    "Broadcast alone 294", "Circumscribe beside a longer and a shorter shift 292", "Blink alone 296",
                    "TransformMatchingShapes alone 300", "Circumscribe beside a shorter shift 306",
                    "Flash beside a shift as long 303", "Succession and Succession in parallel at 60 fps 323")


def _admitted_selection() -> list:
    import os

    names = list(_admitted_blocks())
    if os.environ.get("PALLADION_ADMITTED_SHAPES") == "all":
        return names
    assert set(_ADMITTED_SAMPLE) <= set(names), sorted(set(_ADMITTED_SAMPLE) - set(names))
    return list(_ADMITTED_SAMPLE)


# Blocks the clean-up refusal (`Compiler._check_clean_ups`, C3's structural ruling of 2026-12-17) refuses first:
# a restoring remover the structure does not end with the play. 241 and 323 are frame-matched on main; refused by
# the Succession cut (their Successions lag 0.5 under a lambda rate). Their frame-match records stay in
# admitted_shapes.out. 292 was refused on main too, by the guard (G3).
_CLEAN_UP_CUT = {
    "succession, last member removes, in parallel 241": r"FadeOut at .* removes the Square inside the Succession at ",
    "Succession and Succession in parallel at 60 fps 323": r"FadeOut at .* removes the Square inside the Succession at ",
    "Circumscribe beside a longer and a shorter shift 292":
        r"ShowPassingFlash at .* removes the RoundedRectangle inside the Circumscribe at ",
}


@pytest.mark.parametrize("block", _admitted_selection())
def test_admitted_shapes_build_the_releases_frames_or_are_refused_by_name(pld_ir, block) -> None:
    """admitted_shapes.out (C3's rulings of 2026-12-12; page v7): each block of the admitted shapes builds
    under the option with the release's solved marker start and root end and, on every frame of its play,
    everything drawn but the marker at the release's centre and opacity (`_admitted_diff`); a block outside the
    list, or one the guard refuses, is refused by name (`_admitted_refusal`); a block the clean-up refusal
    refuses first, by its name (`_CLEAN_UP_CUT`)."""
    spec, bounds, rows = _admitted_blocks()[block]
    if block in _CLEAN_UP_CUT:
        _refused(_admitted_scene(spec), _CLEAN_UP_CUT[block] + ".*Between the two, the picture may differ.*")
        return
    refusal = _admitted_refusal(spec)
    if refusal is not None:
        _refused(_admitted_scene(spec), refusal + ".*")
        return
    p = pld_ir.build(_admitted_scene(spec))
    assert p.returncode == 0, p.stderr
    assert _solved_bounds(pld_ir) == bounds
    scene = _admitted_scene(spec)
    bad, _, _ = _admitted_diff(pld_ir.exe, pld_ir.tmp / "scene.pldn", rows, _admitted_stroke(scene))
    assert not bad, f"{block}: {len(bad)} frames differ, first {bad[0]}"


def test_the_shapes_refused_under_the_option_build_on_the_default_clock_as_on_the_base() -> None:
    """C3's condition (2026-12-12): part 1's refusals exist under frame_clock="manim" alone. Each refused
    shape and play of refused_default.py (a group in a group, either way and of either kind, a library
    composite in a group, a Succession with a remover before its last member, Blink, a short reader before a
    writer of what it reads) is refused under the option and builds on the default clock a wire equal, schema
    version aside, to the base's (refused_default.out: the branch's merge base with main, 1a07ae137), drawn by
    the tree's presence (`listpresence.TREE`: the base's default; since C3 AD17's stage C the default is the
    scene-list model's arm, under which each builds too).

    One shape changed on 2026-12-17 (C3's route 2, then its (a)∧(b) cut): "a Succession with a remover before its
    last member" is refused on the default clock too. Its refusal was the option's alone while the default clock
    was to hold the remover's end state to the play's clean-up; with that hold gone (`Compiler._check_clean_ups`),
    this build draws the remover's restore where the release draws its end state on either clock: refused where
    the remover's class restores at clean-up and its end frame, on the clock in use, comes before the play's."""
    import runpy
    import subprocess
    import sys

    root = Path(__file__).resolve().parents[4]
    rel = RUNS.relative_to(root) / "refused_default.py"
    base, here = {}, {}
    for line in (RUNS / "refused_default.out").read_text().splitlines():
        if line.startswith("base-1a07ae137 "):
            name, digest = line[len("base-1a07ae137 "):].rsplit(": ", 1)
            base[name] = digest
    # run as the .out was made: the script from the repository's root (a wire's sites name files from there)
    tree = ("import runpy, sys\n"
            "import palladion.timeline.compile as C, palladion.timeline.listpresence as LP\n"
            "init = C.Compiler.__init__\n"
            "C.Compiler.__init__ = lambda self, scene, arm=None, **kw: init(self, scene, LP.TREE if arm is None "
            "else arm, **kw)\n"
            f"sys.argv = [{str(rel)!r}, 'now']\n"
            f"runpy.run_path({str(rel)!r}, run_name='__main__')\n")
    out = subprocess.run([sys.executable, "-B", "-c", tree], cwd=root, capture_output=True, text=True, check=True)
    for line in out.stdout.splitlines():
        name, digest = line[len("now "):].split(": refused: ", 1) if ": refused: " in line else \
            line[len("now "):].rsplit(": ", 1)
        here[name] = ("refused: " + digest) if ": refused: " in line else digest
    # a restoring remover before its Succession's last member, with a frame between its end and the clean-up, is
    # refused on the default clock too (`Compiler._check_clean_ups`; C3's (a)∧(b) cut, 2026-12-17): the base drew it
    # restored in between, where the release keeps the remover's end state
    # and, under the structural ruling (2026-12-17), a restoring remover that is not the last member of each group
    # up to the play: the Circumscribe's flash beside an as-long shift in an AnimationGroup (the base built it)
    cut = ("a Succession with a remover before its last member", "Circumscribe in an AnimationGroup")
    for refused in cut:
        assert here.pop(refused).startswith("refused: NotImplementedError")
    assert here == {k: v for k, v in base.items() if k not in cut}
    for name, s in runpy.run_path(str(RUNS / "refused_default.py"))["shapes"]():
        if name in cut:
            with pytest.raises(NotImplementedError, match="Between the two, the picture may differ"):
                s.to_wire()
            continue
        s.to_wire()  # builds on the default clock, on the default arm
        s.frame_clock = "manim"
        with pytest.raises(NotImplementedError):
            s.to_wire()


def _short_reader_scene(first: str, until: float = 0.9):
    """The sixth read's finding 4 at 10 fps: MoveAlongPath(a, path, 0.5 s, linear) and
    path.animate(1 s, squish(linear, 0.8, `until`)).shift(UP), listed in the order `first` names, beside each
    other, a on (-2, 0), path Line(LEFT, RIGHT); then a 0.1 s marker."""
    s = TL.Scene(fps=10, frame_clock="manim")
    z, a, path = _sq_at(G, 0, 3), _sq_at(R, -2, 0), P.Line(P.LEFT, P.RIGHT)
    s.add(z, a, path)
    move = P.MoveAlongPath(a, path, run_time=0.5, rate_func=P.linear)
    write = path.animate(run_time=1, rate_func=P.squish_rate_func(P.linear, 0.8, until)).shift(P.UP)
    s.timeline = TL.Sequential(TL.Parallel(*((move, write) if first == "reader" else (write, move))),
                               z.animate(run_time=0.1).shift(P.UP))
    return s


@pytest.mark.parametrize("first", ["reader", "writer"])
@pytest.mark.parametrize("until", [0.9, 1.0])
def test_a_short_reader_beside_a_writer_of_what_it_reads_is_refused_by_name(first, until) -> None:
    """G5 (the sixth read's finding 4): a short item whose handles hold a family another leaf of its play writes
    is refused by name, in either order: the release applies the short MoveAlongPath past its end on each frame
    to the play's end, reading the path as the play's order leaves it, where this build would end it at its own
    end. The remedy as worded, the play's run time, builds: a full-length reader beside a writer builds."""
    _refused(_short_reader_scene(first, until), re.escape("MoveAlongPath at ")
             + ".*" + re.escape(f" under {CLOCK}: MoveAlongPath at ") + ".*" + re.escape(" reads Line, which ")
             + r"AnimationBuilder at .*" + re.escape(" writes in the play (its Line), and would stop reading it at "
                                                     "MoveAlongPath's end. MoveAlongPath lasts 0.5 s and its play 1.0 s "
                                                     "(10 frames); Manim applies MoveAlongPath past its end on each "
                                                     "frame to the play's end, reading Line as the play's order leaves "
                                                     "it on that frame. Taking the remedy changes MoveAlongPath's "
                                                     "length, so its frames move. Give `MoveAlongPath` its play's run "
                                                     "time, `run_time=1.0`."))
    s = TL.Scene(fps=10, frame_clock="manim")
    a, path = _sq_at(R, -2, 0), P.Line(P.LEFT, P.RIGHT)
    s.add(a, path)
    s.timeline = TL.Sequential(TL.Parallel(P.MoveAlongPath(a, path, run_time=1, rate_func=P.linear),
                                           path.animate(run_time=1, rate_func=P.squish_rate_func(P.linear, 0.8, until))
                                           .shift(P.UP)))
    s.to_wire()


def _seventh_counts(name: str) -> tuple:
    """seventh_read_items.out's marker start and root end for the scene `name`."""
    line = next(x for x in (RUNS / "seventh_read_items.out").read_text().splitlines()
                if x.startswith(f"{name}: marker start "))
    return tuple(int(v) for v in re.findall(r"\d+", line.split(": marker start ", 1)[1]))


def test_a_sibling_reader_in_a_short_group_is_refused_by_name() -> None:
    """G5 counts every leaf of the play but the reader itself as a writer, its siblings in the short item included
    (the seventh read's finding 2): AnimationGroup(MoveAlongPath(a, path, 0.5 s, linear), path.animate(0.5 s,
    linear).shift(UP)) beside Wait(1) at 30 fps, path Line(LEFT, RIGHT). The release applies the group past its
    end, so a reads the moved path: y 0.933333 on frame 15 and 1 from frame 16 (seventh_read_items.out, "sibling
    reader"). Refused under the option; the default clock's frames are a known difference (section 10)."""
    s = TL.Scene(fps=30, frame_clock="manim")
    z, a, path = _sq_at(G, 0, 3), _sq_at(R, -1, 0), P.Line(P.LEFT, P.RIGHT)
    s.add(z, a, path)
    s.timeline = TL.Sequential(TL.Parallel(P.AnimationGroup(
        P.MoveAlongPath(a, path, run_time=0.5, rate_func=P.linear),
        path.animate(run_time=0.5, rate_func=P.linear).shift(P.UP)), TL.Wait(1.0)), z.animate(run_time=0.1).shift(P.UP))
    _refused(s, re.escape("AnimationGroup at ") + ".*" + re.escape(f" under {CLOCK}: MoveAlongPath at ") + ".*"
             + re.escape(" reads Line, which AnimationBuilder at ") + ".*"
             + re.escape(" writes in the play (its Line), and would stop reading it at AnimationGroup's end.") + ".*")


@pytest.mark.parametrize("item", ["Wait(23/30)", "a leaf"])
def test_a_parallel_of_one_item_is_refused_under_the_option_and_builds_on_the_default_clock(pld_ir, item) -> None:
    """The seventh read's finding 1: no library path makes a Parallel of one item for an author who wrote one
    animation (compat's `play` raises: compat/table.py's `play` row), so under the option a Parallel of one item
    is refused by name, pointing to the bare item. Parallel(Wait(23/30)) would come out 24 frames where the
    release's play of the Wait is 23 (seventh_read_items.out, "Wait(23/30) alone"); the default clock builds it
    with the release's counts."""
    def scene(clock):
        s = TL.Scene(fps=30, frame_clock=clock)
        z, a = _sq_at(G, 0, 3), _sq_at(R, 0, 0)
        s.add(z, a)
        x = TL.Wait(23 / 30) if item == "Wait(23/30)" else a.animate(run_time=0.5, rate_func=P.linear).shift(P.UP)
        s.timeline = TL.Sequential(TL.Parallel(x), z.animate(run_time=0.1).shift(P.UP))
        return s
    X = "Wait" if item == "Wait(23/30)" else "AnimationBuilder"
    _refused(scene("manim"), re.escape("Parallel at ") + ".*" + re.escape(f" holds one item, the {X} at ") + ".*"
             + re.escape(f": a Parallel of one item is not among the plays this build draws under {CLOCK} (Manim "
                         "plays a lone animation as itself, and a lone Wait in a Parallel would come out a frame "
                         f"longer). Write the {X} itself in place of the Parallel."))
    if item == "Wait(23/30)":
        p = pld_ir.build(scene("exact"))
        assert p.returncode == 0, p.stderr
        assert _solved_bounds(pld_ir) == _seventh_counts("Wait(23/30) alone") == (23, 26)


def test_a_parallel_of_no_item_is_refused_under_the_option_and_builds_on_the_default_clock(pld_ir) -> None:
    """A Parallel holds two items or more under the option (page v8, row 3), so `Parallel()` is refused by name
    there. The release refuses a play of no animations: `self.play()` raises "ValueError: Called Scene.play with
    no animations" (seventh_read_items.out, "empty play"). The refusal sits behind the option's gate; the default
    clock builds the scene as before, the empty play of no length (seventh_read_items_build.out)."""
    def scene(clock):
        s = TL.Scene(fps=30, frame_clock=clock)
        z = _sq_at(G, 0, 3)
        s.add(z)
        s.timeline = TL.Sequential(TL.Parallel(), z.animate(run_time=0.1).shift(P.UP))
        return s
    _refused(scene("manim"), re.escape("Parallel at ") + ".*" + re.escape(
        f" holds no item: a Parallel of no item is not among the plays this build draws under {CLOCK} (Manim "
        "refuses a play of no animations). Give it its items, or leave it out."))
    p = pld_ir.build(scene("exact"))
    assert p.returncode == 0, p.stderr
    assert _solved_bounds(pld_ir) == (0, 3)


@pytest.mark.parametrize("kind", ["AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession"])
def test_an_empty_group_is_refused_by_name_under_the_option(kind) -> None:
    """The seventh read's finding 3: an empty group is refused under the option before its members are read (the
    release refuses to play one: seventh_read_items.out, "empty <group>"); the default clock still builds it."""
    def scene(clock):
        s = TL.Scene(fps=30, frame_clock=clock)
        z = _sq_at(G, 0, 3)
        s.add(z)
        g = (P.LaggedStartMap(P.FadeOut, P.VGroup(), run_time=1) if kind == "LaggedStartMap" else
             getattr(P, kind)(run_time=1))
        s.timeline = TL.Sequential(TL.Parallel(g, TL.Wait(1.0)) if kind == "LaggedStart" else g,
                                   z.animate(run_time=0.1).shift(P.UP))
        return s
    _refused(scene("manim"), re.escape(f"{kind} at ") + ".*" + re.escape(
        f" holds no animation: this build does not draw an empty group under {CLOCK}, where the release refuses to "
        "play one. Give it its animations, or leave it out."))
    scene("exact").to_wire()


def test_three_groups_in_one_parallel_are_refused_by_name() -> None:
    """Every pair of the four group kinds in one Parallel is pinned against the release (admitted_shapes.out, the
    pair blocks); three groups in one are not, and are refused by name under the option."""
    s = TL.Scene(fps=30, frame_clock="manim")
    z, a, b, c = _sq_at(G, 0, 3), _sq_at(R, -2, 0), _sq_at(R, 0, 0), _sq_at(R, 2, 0)
    s.add(z, a, b, c)
    s.timeline = TL.Sequential(TL.Parallel(*[P.AnimationGroup(q.animate(run_time=0.5).shift(P.UP)) for q in (a, b)],
                                           P.Succession(c.animate(run_time=0.5).shift(P.UP))),
                               z.animate(run_time=0.1).shift(P.UP))
    _refused(s, re.escape("Parallel at ") + ".*" + re.escape(" holds 3 animation groups (the AnimationGroup at ")
             + ".*" + re.escape(f"): this build draws at most two groups in one play under {CLOCK}. Use the default "
                                "clock to build the scene today: drop frame_clock=\"manim\"."))


def test_a_succession_in_a_group_under_a_rate_short_of_one_is_a_nesting_and_differs_on_the_default_clock(
        pld_ir) -> None:
    """nested_frames.out, "Succession in a group under 0.5 t" (the sixth read's trunk item): AnimationGroup(
    Succession(a.animate(0.5 s, linear).shift(UP), rate_func=0.5 t)) beside Wait(1) at 10 fps holds a at y 0.5
    on frames 5-9 in the release. Under the option it is a nesting, refused; the default clock builds it and
    draws a at y 1 there (nested_frames_build.out; section 10's known differences)."""
    def scene(clock):
        s = TL.Scene(fps=10, frame_clock=clock)
        z, a = _sq_at(G, 0, 3), _sq_at(R, 0, 0)
        s.add(z, a)
        s.timeline = TL.Sequential(TL.Parallel(P.AnimationGroup(P.Succession(
            a.animate(run_time=0.5, rate_func=P.linear).shift(P.UP), rate_func=lambda t: 0.5 * t)), TL.Wait(1.0)),
            z.animate(run_time=0.1).shift(P.UP))
        return s
    _refused(scene("manim"), _nesting("AnimationGroup", "Succession"))
    evaluated, _, _, _ = _parity()
    p = pld_ir.build(scene("exact"))
    assert p.returncode == 0, p.stderr
    ys = [next((d["box"][1] + d["box"][3]) / 2 for d in evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", k)
               if d["colour"] == "red") for k in range(5, 10)]
    assert ys == pytest.approx([1.0] * 5, abs=1e-6)
