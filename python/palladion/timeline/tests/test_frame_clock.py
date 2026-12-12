"""`Scene(frame_clock="manim")` (C3's frame-clock plan, part 1; owner V3): the option, Manim's
counts for the root children, the declaration pass and its reads, F2's refusals, F1's alpha
and the guard. Each refusal's remedy is applied as worded and built."""

from __future__ import annotations

import re

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.mobject.handle import Mobject


def _compiler(monkeypatch, scene):
    """The compiler of `scene`'s build, as the emitter's planning hook sees it."""
    got: list = []
    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(lambda compiler, _reached: got.append(compiler)))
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
        with pytest.raises(RuntimeError, match="static is asked before the frame clock's declarations are closed"):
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
    c = _compiler(monkeypatch, s)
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
        c = _compiler(monkeypatch, s)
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


def test_f2_a_sequential_reached_only_through_sequentials_is_flattened_not_refused(monkeypatch) -> None:
    d, e = P.Dot(), P.Square()
    a, b = P.FadeIn(d, run_time=0.52), P.FadeIn(e, run_time=0.52)
    c = _compiler(monkeypatch, _manim(TL.Sequential(a, TL.Sequential(b))))
    assert [c.frames(x) for x in (a, b)] == [16, 16] and c.first_frame(b) == 16
