"""The play form (C3 V3; root I1 as narrowed for build-time `play`, AD15's play-form rule):
`s.play` and `s.wait` append to the timeline in script order, a scene class's `construct`
runs at the hand-over, a plain read after a play answers where the plays leave the object,
and what would take effect from the first frame where Manim's takes effect at its line is
refused, naming the play that does it there, which builds as worded."""

from __future__ import annotations

import sys
import warnings

import numpy as np
import pytest

from palladion import RIGHT, UP, Add, AnimationGroup, Circle, Dot, FadeIn, FadeOut, Sequential, Square, Wait
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.timeline import Scene
from palladion.timeline.clock_fallback import CODE as FALLBACK
from palladion.timeline.clock_fallback import FrameClockWarning
from palladion.timeline.scene import SCRIPT_DROPPED, ScriptDroppedWarning
from palladion.tex.tests.conftest import fake  # noqa: F401 (fixture)


@pytest.fixture(autouse=True)
def _script_state_let_go():
    """A scene that played and was not handed over leaves its script state answering reads."""
    yield
    plain_reads.HOOK[0] = None


def _built(pld_ir, s) -> None:
    r = pld_ir.build(s)
    assert r.returncode == 0, r.stderr


def _refused(op, code: str, *needles) -> DiagnosticError:
    with pytest.raises(DiagnosticError) as info:
        op()
    e = info.value
    assert e.code == code and (e.file, e.line) == (__file__, op.__code__.co_firstlineno), str(e)
    for n in needles:
        assert n in str(e), str(e)
    return e


def test_plays_and_waits_are_the_roots_children_in_script_order(pld_ir):
    s = Scene(fps=10)
    sq = Square()
    first = FadeIn(sq)
    s.play(first)
    s.wait(0.5)
    s.play(sq.animate.shift(RIGHT), run_time=2)
    root = s.timeline
    assert isinstance(root, Sequential) and len(root.items) == 3 and root.items[0] is first
    assert isinstance(root.items[1], Wait)
    assert s.frame_clock == "manim"  # a scene that plays, with no clock given
    _built(pld_ir, s)


def test_a_plain_read_after_a_play_answers_where_the_plays_leave_it():
    s = Scene(fps=10)
    sq = Square()
    s.add(sq)
    s.play(sq.animate.shift(2 * RIGHT))
    assert np.allclose(sq.get_center(), (2.0, 0.0, 0.0))
    s.play(sq.animate.shift(UP))
    assert np.allclose(sq.get_center(), (2.0, 1.0, 0.0))
    s.to_wire()


def test_a_scene_plays_or_sets_its_timeline_never_both():
    s = Scene(fps=10)
    s.play(FadeIn(Square()))
    with pytest.raises(DiagnosticError) as e:
        s.timeline = Sequential(Wait(1))
    assert e.value.code == "PLAY_AND_TIMELINE"
    t = Scene(fps=10)
    t.timeline = Sequential(Wait(1))
    _refused(lambda: t.play(FadeIn(Square())), "PLAY_AND_TIMELINE", "one form")


def test_construct_plays_once_at_the_hand_over_and_is_refused_beside_a_timeline(pld_ir):
    class Plays(Scene):
        def construct(self):
            self.play(FadeIn(Square()))
            self.wait()

    s = Plays(fps=10)
    _built(pld_ir, s)
    s.to_wire()  # run once
    assert len(s.timeline.items) == 2

    class Both(Scene):
        def construct(self):
            self.play(FadeIn(Square()))

    b = Both(fps=10)
    b.timeline = Sequential(Wait(1))
    with pytest.raises(DiagnosticError) as e:
        b.to_wire()
    assert e.value.code == "CONSTRUCT_NOT_RUN"


def test_a_list_edit_after_a_play_names_the_play_that_makes_it_which_builds(pld_ir):
    s = Scene(fps=10)
    a, b = Square(), Circle()
    s.play(FadeIn(a))
    _refused(lambda: s.add(b), "SCENE_EDIT_AFTER_PLAY", f"s.play(Add({b!r}))")
    _refused(lambda: s.remove(a), "SCENE_EDIT_AFTER_PLAY", f"s.play(FadeOut({a!r}, run_time=0))")
    s.play(Add(b))
    s.play(FadeOut(a, run_time=0))
    s.wait(0.5)
    _built(pld_ir, s)


def test_a_base_edit_after_a_play_names_its_zero_length_play_which_builds(pld_ir):
    s = Scene(fps=10)
    sq = Square()
    s.play(FadeIn(sq))
    _refused(lambda: sq.shift(RIGHT), "BASE_EDIT_AFTER_TIMELINE", "s.play(mob.animate(run_time=0).shift(")
    s.play(sq.animate(run_time=0).shift(RIGHT))
    assert np.allclose(sq.get_center(), (1.0, 0.0, 0.0))
    s.wait(0.5)
    _built(pld_ir, s)


def test_a_read_of_what_an_updater_moves_is_named_and_its_remedy_builds(pld_ir):
    s = Scene(fps=10, frame_clock="exact")
    sq, d, other = Square(), Dot(), Circle()
    d.add_updater(lambda m, dt: m.shift(RIGHT * dt))
    s.add(sq, d)
    s.play(sq.animate.shift(UP))
    _refused(lambda: d.get_center(), "PLAY_READ_UNKNOWN", f"s.play(other.animate(run_time=0).next_to({d!r}, UP))",
             f"{d!r}.live.")
    s.play(Add(other))
    s.play(other.animate(run_time=0).next_to(d, UP))
    _built(pld_ir, s)


def _held(*, frozen=None, **clock):
    """A square holding two dots, its updater moving the first, whose own updater reads where it
    is: Manim calls the holder before its members at frame 0, which Manim's clock here refuses
    (before and after its updaters are lifted onto that clock); the exact clock draws it."""
    s = Scene(fps=10, **clock)
    a, b, g = Dot(), Dot(), Square(2.0)
    g.add(a, b)

    def halve_a(m, dt):
        m.submobjects[0].set_x(m.submobjects[0].get_x() * 0.5 + 1.0 + dt)

    def fade(m, dt):
        m.set_opacity(m.get_x() / 4)

    g.add_updater(halve_a)
    a.add_updater(fade)
    s.add(g)
    s.wait(0.5) if frozen is None else s.wait(0.5, frozen_frame=frozen)
    return s


def _exact_wire(s) -> bytes:
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", FrameClockWarning)
        return s.to_wire()


def test_a_scene_manims_clock_refuses_with_no_clock_given_builds_on_the_exact_clock_named(pld_ir):
    s = _held()
    with pytest.warns(FrameClockWarning) as caught:
        _built(pld_ir, s)
    w = caught[0]
    assert s.frame_clock == "exact" and str(w.message).startswith(f"{FALLBACK}: ")
    assert "Scene(frame_clock=\"exact\")" in str(w.message) and w.filename == __file__
    given = _held(frame_clock="exact")  # the warning's remedy: the same frames, no warning
    with warnings.catch_warnings():
        warnings.simplefilter("error", FrameClockWarning)
        _built(pld_ir, given)
    assert _exact_wire(_held()) == _exact_wire(_held(frame_clock="exact"))  # bit-equal frames
    with pytest.raises(UpdaterRefused, match="frame_clock='manim'"):
        _held(frame_clock="manim").to_wire()  # a clock the author chose is never changed


def test_a_frozen_wait_keeps_the_manim_clock_refusal_whose_remedy_builds(pld_ir):
    with pytest.raises(UpdaterRefused, match="drop frozen_frame"):
        _held(frozen=False).to_wire()
    with pytest.warns(FrameClockWarning):
        _built(pld_ir, _held())
    assert _exact_wire(_held()) == _exact_wire(_held(frame_clock="exact"))  # the remedy's frames: the exact clock's


def test_a_scene_that_plays_with_no_updater_stays_on_manims_clock():
    s = Scene(fps=10)
    s.play(FadeIn(Square()))
    with warnings.catch_warnings():
        warnings.simplefilter("error", FrameClockWarning)
        s.to_wire()
    assert s.frame_clock == "manim"


@pytest.mark.parametrize("what", ["narration", "elastic"])
def test_a_scene_that_plays_what_the_solve_places_builds_on_the_exact_clock_unwarned(pld_ir, tmp_path, what):
    """A narration, an elastic length, `.at` and `.until` are the solve's, with no count of
    Manim's frames to match: with no clock given, the scene that plays one builds on the
    exact clock, and nothing is said."""
    from .test_timeline import narrated

    if what == "narration":
        s, n, _ = narrated(tmp_path)
        s.play(FadeIn(Square()))
        s.play(n)
    else:
        s = Scene(fps=10)
        s.play(FadeIn(Square()))
        s.wait((1, None))
    with warnings.catch_warnings():
        warnings.simplefilter("error", FrameClockWarning)
        _built(pld_ir, s)
    assert s.frame_clock == "exact"


def _nested(**clock):
    s = Scene(fps=10, **clock)
    a, b, c = Square(), Circle(), Dot()
    s.play(AnimationGroup(AnimationGroup(FadeIn(a), FadeIn(b)), FadeIn(c)))
    s.wait(0.5)
    return s


def test_a_play_manims_clock_cannot_place_builds_on_the_exact_clock_where_none_was_given(pld_ir):
    """A group nested in a group is a valid Manim play this build does not yet place on
    Manim's clock, whose one remedy is the exact clock: with no clock given, the scene builds
    there, and the warning names the nesting; with Manim's clock given, it is refused, and
    its remedy (dropping the clock) builds."""
    s = _nested()
    with pytest.warns(FrameClockWarning) as caught:
        _built(pld_ir, s)
    assert s.frame_clock == "exact" and "holds the AnimationGroup at" in str(caught[0].message)
    assert "those frames add up across plays, so a later play can start several frames from where Manim's starts" \
        in str(caught[0].message)
    with pytest.raises(NotImplementedError, match='drop frame_clock="manim"') as e:
        _nested(frame_clock="manim").to_wire()
    assert e.value.clock_only
    with pytest.warns(FrameClockWarning):
        _built(pld_ir, _nested())


def test_a_frozen_wait_beside_a_play_manims_clock_cannot_place_is_named_and_dropping_it_builds(pld_ir):
    s = _nested()
    s.wait(0.5, frozen_frame=True)
    with pytest.raises(NotImplementedError) as e:
        s.to_wire()
    said = str(e.value)
    assert "the exact clock, which does not take the Wait at test_play_form.py:" in said, said
    assert "frozen_frame=... is read by Manim's clock alone." in said and "and the scene builds" not in said
    assert s.frame_clock == "manim"
    with pytest.warns(FrameClockWarning):
        _built(pld_ir, _nested())


# -- the script state answers its own scene's reads, and the package's reads for the author's call
def test_a_number_set_after_a_play_builds(fake):
    """After a play, a number not yet played settles its new parts on `set_value`, reading its
    own style while its old parts give way: that read is the number itself, and the scene
    builds (it raised the parts' taken-when-it-showed refusal through the script state)."""
    from palladion.tex import DecimalNumber

    s = Scene(fps=10)
    s.play(FadeIn(Square()))
    n = DecimalNumber(0, num_decimal_places=0)
    n.set_value(3)
    n.increment_value(1)
    s.play(FadeIn(n))
    s.to_wire()


def test_a_scene_that_played_and_was_dropped_answers_no_later_scenes_reads(fake):
    """A scene that played and was never handed over leaves no script state behind: the next
    scene's reads, the package's own included, are its own."""
    from palladion.tex import DecimalNumber

    first = Scene(fps=10)
    sq = Square()
    first.play(sq.animate.shift(RIGHT))
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        second = Scene(fps=10)
    assert plain_reads.HOOK[0] is None
    [w] = [w for w in got if issubclass(w.category, ScriptDroppedWarning)]
    assert (w.filename, w.lineno) == (__file__, second._made_site[1])
    assert np.allclose(sq.get_center(), (0.0, 0.0, 0.0))  # the first scene's state answers nothing now
    n = DecimalNumber(0, num_decimal_places=0)
    n.set_value(3)
    second.add(n)
    second.timeline = Sequential(FadeIn(n))
    second.to_wire()


def test_a_read_the_package_makes_for_the_authors_call_answers_where_the_plays_leave_it():
    """`SurroundingRectangle(a)` reads `a` inside the package, for the author's call: after a
    play that moves `a`, it surrounds `a` where the play leaves it, as Manim's does."""
    from palladion import SurroundingRectangle

    s = Scene(fps=10)
    a = Square()
    s.play(a.animate.shift(2 * RIGHT))
    r = SurroundingRectangle(a)
    assert np.allclose(r.base.get_center(), (2.0, 0.0, 0.0))


def test_a_scene_made_while_another_that_played_is_not_handed_over_is_named_once_and_its_remedy_is_clean():
    """The first scene's class, the line that made it and its first play are named once, at the
    new scene's line; handing the first over before making the next (the remedy) names nothing."""
    first = Scene(fps=10)
    sq = Square()
    first.play(sq.animate.shift(RIGHT))
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        second = Scene(fps=10)
        third = Scene(fps=10)
    named = [w for w in got if issubclass(w.category, ScriptDroppedWarning)]
    assert len(named) == 1 and (named[0].filename, named[0].lineno) == (__file__, second._made_site[1])
    text = str(named[0].message)
    assert text.startswith(SCRIPT_DROPPED) and f"Scene made at test_play_form.py:{first._made_site[1]}" in text
    assert "plays from test_play_form.py:" in text and "hand the first over (first.to_wire()" in text
    assert third is not None

    first = Scene(fps=10)  # the remedy as worded: hand the first over before making the next
    sq = Square()
    first.play(sq.animate.shift(RIGHT))
    first.to_wire()
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        Scene(fps=10)
    assert not [w for w in got if issubclass(w.category, ScriptDroppedWarning)]


# -- the fallback is generic: a play-form scene never builds less than on the exact clock ----
def _played(**clock):
    s = Scene(fps=10, **clock)
    a, b = Square(), Circle()
    s.play(FadeIn(a), FadeIn(b))
    s.wait(0.5)
    return s


def _refusing(monkeypatch, make):
    """Every compile on Manim's clock raises `make()`: a stand-in for any site of Manim's clock."""
    from palladion.timeline.compile import Compiler

    compile_ = Compiler.compile

    def on_manims(self, *args, **kwargs):
        if self.s.frame_clock == "manim":
            raise make()
        return compile_(self, *args, **kwargs)

    monkeypatch.setattr(Compiler, "compile", on_manims)


def test_any_refusal_on_manims_clock_falls_back_to_what_the_exact_clock_builds_byte_for_byte(monkeypatch):
    """An unmarked NotImplementedError (a lowering's refusal) and a diagnostic: with no clock
    given, the play form builds what `frame_clock="exact"` builds, the same bytes, named."""
    want = _played(frame_clock="exact").to_wire()
    for make in (lambda: NotImplementedError("a lowering Manim's clock lacks"),
                 lambda: DiagnosticError("MANIM_IDIOM", "a shape Manim's clock refuses")):
        with monkeypatch.context() as m:
            _refusing(m, make)
            s = _played()
            with pytest.warns(FrameClockWarning) as caught:
                got = s.to_wire()
        assert got == want and s.frame_clock == "exact"
        assert "Manim's clock lacks" in str(caught[0].message) or "Manim's clock refuses" in str(caught[0].message)


def test_a_fault_on_manims_clock_surfaces_and_is_not_rebuilt(monkeypatch):
    """A bare TypeError may be a fault of the path on Manim's clock: it is raised, never
    rebuilt on the exact clock under a warning that blames the clock."""
    _refusing(monkeypatch, lambda: TypeError("a fault"))
    s = _played()
    with warnings.catch_warnings():
        warnings.simplefilter("error", FrameClockWarning)
        with pytest.raises(TypeError, match="a fault"):
            s.to_wire()
    assert s.frame_clock == "manim"


def test_a_warning_then_a_fault_on_manims_clock_surfaces_the_fault_and_its_warning_once(monkeypatch):
    """A warning the try on Manim's clock gives before a bare fault is given again once, and
    the fault surfaces (giving it again inside the recording walked a list it grew)."""
    from palladion.timeline.compile import Compiler

    compile_ = Compiler.compile

    def on_manims(self, *args, **kwargs):
        if self.s.frame_clock == "manim":
            warnings.warn("said before the fault", UserWarning)
            raise TypeError("a fault")
        return compile_(self, *args, **kwargs)

    monkeypatch.setattr(Compiler, "compile", on_manims)
    s = _played()
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        with pytest.raises(TypeError, match="a fault"):
            s.to_wire()
    assert [str(w.message) for w in got if issubclass(w.category, UserWarning)
            and not issubclass(w.category, FrameClockWarning)].count("said before the fault") == 1
    assert s.frame_clock == "manim"


@pytest.mark.parametrize("builtin", [TypeError, ValueError])
def test_a_named_refusal_with_a_builtin_second_base_falls_back_where_the_bare_builtin_surfaces(monkeypatch, builtin):
    """A diagnostic class that keeps TypeError or ValueError as its second base, for older
    `except`s (B3's SuccessionClockRefused, NeverOnScreen), is the SDK's refusal: it falls
    back; the bare builtin, a possible fault, still surfaces."""
    Named = type("Named", (DiagnosticError, builtin), {})
    want = _played(frame_clock="exact").to_wire()
    with monkeypatch.context() as m:
        _refusing(m, lambda: Named("MANIM_IDIOM", "a shape Manim's clock refuses"))
        s = _played()
        with pytest.warns(FrameClockWarning):
            got = s.to_wire()
    assert got == want and s.frame_clock == "exact"
    with monkeypatch.context() as m:
        _refusing(m, lambda: builtin("a fault"))
        s = _played()
        with pytest.raises(builtin, match="a fault"):
            s.to_wire()
    assert s.frame_clock == "manim"


def test_two_writers_of_one_object_in_a_play_fall_back_and_the_exact_clock_names_the_composition():
    """AD18 (the owner's choice A): where the play form chose Manim's clock, its PLAY_COWRITE
    refusal falls back like any other; the exact build composes the two per property, the
    same bytes as `frame_clock="exact"`, and names that difference itself
    (PLAY_COWRITE_COMPOSED) beside FRAME_CLOCK_FALLBACK, which names Manim's refusal."""
    from palladion import Write

    def scene(**clock):
        s = Scene(fps=10, **clock)
        z = Dot([2, 2, 0], key="z")
        s.add(z)
        s.play(Write(z, run_time=1), FadeIn(z, run_time=1))
        s.wait(1)
        return s

    with warnings.catch_warnings(record=True):
        warnings.simplefilter("always")
        want = scene(frame_clock="exact").to_wire()
    s = scene()
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter("always")
        got = s.to_wire()
    assert got == want and s.frame_clock == "exact"
    codes = [getattr(w.message, "code", None) for w in caught]
    assert "PLAY_COWRITE_COMPOSED" in codes and FALLBACK in codes, codes
    fell = next(str(w.message) for w in caught if getattr(w.message, "code", None) == FALLBACK)
    assert "PLAY_COWRITE" in fell and "To show both animations" not in fell and " Fix: " not in fell, fell


def _with_facts(e, facts: str):
    e.facts = facts
    return e


_REMEDY_FORMS = {
    "a diagnostic's fix": lambda: DiagnosticError("MANIM_IDIOM", "the facts of it."),
    "separate plays": lambda: NotImplementedError("the facts of it. To show both animations, put them in separate "
                                                  "plays, one after the other in a root Sequential."),
    "a kept fade": lambda: NotImplementedError("the facts of it. Manim shows the fade without the scale. Keep FadeOut "
                                               "alone at the play's run time."),
    "a length taken": lambda: NotImplementedError("the facts of it. Taking the remedy changes X's length, so its "
                                                  "frames move. Give `X` its play's run time, `run_time=1.0`."),
    "the guard's own": lambda: _with_facts(NotImplementedError("the facts of it. Append `Wait(0.5)` to the "
                                                               "Succession, so that it ends with its play."),
                                           "the facts of it."),
}


@pytest.mark.parametrize("form", sorted(_REMEDY_FORMS))
def test_the_fallback_states_a_refusals_facts_and_none_of_its_remedies_for_manims_clock(monkeypatch, form):
    """A refusal on Manim's clock carries a remedy for that clock, which the scene no longer
    builds on: the warning (where the exact clock builds) and the note (where it refuses too)
    state the refusal's facts alone."""
    from palladion.timeline.compile import Compiler

    gone = ("Fix:", "To show both", "Keep FadeOut", "Taking the remedy", "Give `", "Append `Wait")
    with monkeypatch.context() as m:
        _refusing(m, _REMEDY_FORMS[form])
        s = _played()
        with pytest.warns(FrameClockWarning) as caught:
            s.to_wire()
    said = str(next(w.message for w in caught if issubclass(w.category, FrameClockWarning)))
    assert "the facts of it" in said and not any(g in said for g in gone), said

    make = _REMEDY_FORMS[form]

    def everywhere(self, *args, **kwargs):
        raise make() if self.s.frame_clock == "manim" else NotImplementedError("refused on exact")

    monkeypatch.setattr(Compiler, "compile", everywhere)
    with pytest.raises(NotImplementedError, match="refused on exact") as e:
        _played().to_wire()
    [note] = [n for n in e.value.__notes__ if "on Manim's frame clock it was refused first" in n]
    assert "the facts of it" in note and not any(g in note for g in gone), note


def test_the_scene_lists_named_refusals_fall_back_to_what_the_exact_clock_builds(monkeypatch):
    """`OrderRefused` and `OwnerRefused` are the SDK's refusals (ValueErrors the owners' table
    raises before the clock is checked): on Manim's clock they fall back, the same bytes as
    `frame_clock="exact"`, named."""
    from palladion.timeline.owners import OwnerRefused
    from palladion.timeline.scenelist import OrderRefused

    want = _played(frame_clock="exact").to_wire()
    for make in (lambda: OrderRefused("an order Manim's clock refuses"),
                 lambda: OwnerRefused("an owner's later use Manim's clock refuses", item=None, site=None, owner=None,
                                      members=())):
        with monkeypatch.context() as m:
            _refusing(m, make)
            s = _played()
            with pytest.warns(FrameClockWarning) as caught:
                got = s.to_wire()
        assert got == want and s.frame_clock == "exact"
        assert "Manim's clock refuses" in str(caught[0].message)


def _owners_pair(**clock):
    """test_owners' a2 shape in the play form: a replacement beside a Sequential whose removing
    indication names the group holding the source."""
    from palladion import Circle, Indicate, ReplacementTransform, Triangle, VGroup

    s = Scene(fps=10, **clock)
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    s.add(g)
    s.play(ReplacementTransform(p, t), Sequential(Wait(.02), Wait(.02), Indicate(g, scale_factor=1, remover=True,
                                                                                  run_time=.98)))
    return s


@pytest.mark.parametrize("route", ["solved", "windows"])
def test_a_scene_list_refusal_on_manims_clock_is_tried_on_the_exact_clock(route, request):
    """The owners' table refuses this pair on Manim's clock (OrderRefused, before the clock is
    checked); with no clock given it is tried on the exact clock, which refuses it too (its
    solved route by the owner's later use, its windows route by the order): the exact clock's
    refusal is raised, as `frame_clock="exact"` raises it, noting Manim's."""
    from palladion.timeline.owners import OwnerRefused
    from palladion.timeline.scenelist import OrderRefused

    if route == "windows":
        request.getfixturevalue("windows_route")
    with pytest.raises((OrderRefused, OwnerRefused)) as want:
        _owners_pair(frame_clock="exact").to_wire()
    with pytest.raises(type(want.value)) as got:
        _owners_pair().to_wire()
    notes = getattr(got.value, "__notes__", ())
    assert any("on Manim's frame clock it was refused first (The model cannot establish the order" in n
               for n in notes), notes


def test_a_refusal_on_both_clocks_is_the_exact_ones_noting_manims(monkeypatch):
    from palladion.timeline.compile import Compiler

    def refusing(self, *args, **kwargs):
        raise NotImplementedError(f"refused on {self.s.frame_clock}")

    monkeypatch.setattr(Compiler, "compile", refusing)
    s = _played()
    with pytest.raises(NotImplementedError, match="refused on exact") as e:
        s.to_wire()
    assert any("on Manim's frame clock it was refused first (refused on manim)" in n for n in e.value.__notes__)
    assert s.frame_clock == "manim"


_POINT_READS = {
    "points": lambda m: m.points[0],
    "get_last_point": lambda m: m.get_last_point(),
    "get_nth_curve_function": lambda m: m.get_nth_curve_function(0)(1.0),
    "get_nth_curve_points": lambda m: m.get_nth_curve_points(0)[0],
    "get_subpaths": lambda m: m.get_subpaths()[0][0],
    "get_anchors_and_handles": lambda m: m.get_anchors_and_handles()[0][0],
    "get_points_defining_boundary": lambda m: m.get_points_defining_boundary()[0],
}


@pytest.mark.parametrize("read", sorted(_POINT_READS))
def test_a_read_of_the_points_after_a_play_answers_where_the_plays_leave_them_or_is_refused(read):
    """The control points read directly (the property and the curve readers) are the script
    state's as the geometry reads are: shifted after a shift, refused after a play whose end
    is not known here (a Create reversed leaves none of the path drawn)."""
    from palladion import Create, Line

    s = Scene(fps=10)
    line = Line((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    s.add(line)
    first = np.asarray(_POINT_READS[read](line), float)
    s.play(line.animate.shift(UP))
    assert np.allclose(_POINT_READS[read](line), first + (0.0, 1.0, 0.0))
    s.play(Create(line, reverse_rate_function=True))
    with pytest.raises(DiagnosticError) as e:
        _POINT_READS[read](line)
    assert e.value.code == "PLAY_READ_UNKNOWN"


def test_a_construct_that_raises_lets_its_script_go_and_is_refused_for_export_where_a_new_one_builds(pld_ir):
    """A body that plays and then raises holds only what it did before the raise: its script
    state answers no read after it, the same instance is refused for export (running the body
    again would repeat its plays), and a new instance of the fixed class builds (the remedy)."""
    class Broken(Scene):
        fail = True

        def construct(self):
            sq = Square()
            self.play(sq.animate.shift(RIGHT))
            if type(self).fail:
                raise RuntimeError("a fault in the body")

    s = Broken(fps=10)
    with pytest.raises(RuntimeError, match="a fault in the body"):
        s.construct()
    assert plain_reads.HOOK[0] is None
    e = _refused(lambda: s.to_wire(), "CONSTRUCT_INCOMPLETE", "Broken.construct() raised at test_play_form.py:",
                 "(RuntimeError: a fault in the body)")
    assert len(s._plays) == 1, e  # not run again
    Broken.fail = False
    _built(pld_ir, Broken(fps=10))


def test_a_play_of_another_made_scene_names_the_dropped_script_at_that_play():
    """Two scenes made before either plays: a play of the second while the first's script
    answers reads drops the first's, named at that play's line (not at the scene's making)."""
    first, second = Scene(fps=10), Scene(fps=10)
    a = Square()
    first.play(a.animate.shift(RIGHT))
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        here = sys._getframe().f_lineno + 1
        second.wait()
    [w] = [w for w in got if issubclass(w.category, ScriptDroppedWarning)]
    assert (w.filename, w.lineno) == (__file__, here)
    assert "a play of the Scene made at test_play_form.py:" in str(w.message), str(w.message)
    assert plain_reads.HOOK[0] is second._script
    assert np.allclose(a.get_center(), (0.0, 0.0, 0.0))  # the first scene's state answers nothing now


def test_a_frozen_wait_in_a_scene_the_play_form_puts_on_the_exact_clock_names_the_rule_not_a_clock():
    """A scene that plays an elastic wait is on the exact clock (no clock given), which does
    not take a frozen wait; Manim's clock, which would, refuses the elastic one: the refusal
    states the rule and offers no clock."""
    s = Scene(fps=10)
    s.play(FadeIn(Square()))
    s.wait((1, None))
    s.wait(0.5, frozen_frame=True)
    with pytest.raises(ValueError) as e:
        s.to_wire()
    said = str(e.value)
    assert "plays on the exact clock because it holds what only that clock places" in said, said
    assert "A scene holds a frozen wait or those, not both." in said and "Set `Scene(" not in said


def test_a_clear_after_a_play_states_the_rule_over_what_is_on_screen_there_and_following_it_builds(pld_ir):
    """After `add(a)` and a play that puts `b` on, `clear()` would take both off: the refusal
    states the rule (every object on screen at that line), never the scene's first list (a
    alone), and the play it describes, naming both, builds."""
    s = Scene(fps=10)
    a, b = Square(), Circle()
    s.add(a)
    s.play(FadeIn(b))
    e = _refused(lambda: s.clear(), "SCENE_EDIT_AFTER_PLAY",
                 "takes off everything on screen at this line, what the plays before it put on included",
                 "s.play(FadeOut(<each object on screen here>, run_time=0))")
    assert f"FadeOut({a!r}" not in str(e)
    s.play(FadeOut(a, b, run_time=0))
    s.wait(0.5)
    _built(pld_ir, s)
