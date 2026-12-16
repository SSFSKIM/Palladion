"""The play form (C3 V3; root I1 as narrowed for build-time `play`, AD15's play-form rule):
`s.play` and `s.wait` append to the timeline in script order, a scene class's `construct`
runs at the hand-over, a plain read after a play answers where the plays leave the object,
and what would take effect from the first frame where Manim's takes effect at its line is
refused, naming the play that does it there, which builds as worded."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

from palladion import RIGHT, UP, Add, Circle, Dot, FadeIn, FadeOut, Sequential, Square, Wait
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.timeline import Scene
from palladion.timeline.clock_fallback import CODE as FALLBACK
from palladion.timeline.clock_fallback import FrameClockWarning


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


def _updated(**clock):
    s = Scene(fps=10, **clock)
    sq, d = Square(), Dot()
    d.add_updater(lambda m, dt: m.shift(RIGHT * dt))
    s.add(sq, d)
    s.play(sq.animate.shift(UP))
    s.wait(0.5)
    return s


def test_a_scene_that_plays_with_an_updater_and_no_clock_builds_on_the_exact_clock_named(pld_ir):
    s = _updated()
    with pytest.warns(FrameClockWarning) as caught:
        _built(pld_ir, s)
    w = caught[0]
    assert s.frame_clock == "exact" and str(w.message).startswith(f"{FALLBACK}: ")
    assert "Scene(frame_clock=\"exact\")" in str(w.message) and w.filename == __file__
    given = _updated(frame_clock="exact")  # the warning's remedy: the same frames, no warning
    with warnings.catch_warnings():
        warnings.simplefilter("error", FrameClockWarning)
        _built(pld_ir, given)
    with pytest.raises(UpdaterRefused, match="frame_clock='manim'"):
        _updated(frame_clock="manim").to_wire()  # a clock the author chose is never changed


def test_a_frozen_wait_keeps_the_manim_clock_refusal_whose_remedy_builds(pld_ir):
    def build(frozen: bool):
        s = Scene(fps=10)
        sq, d = Square(), Dot()
        d.add_updater(lambda m, dt: m.shift(RIGHT * dt))
        s.add(sq, d)
        s.play(sq.animate.shift(UP))
        s.wait(0.5, frozen_frame=False) if frozen else s.wait(0.5)
        return s

    with pytest.raises(UpdaterRefused, match="drop frozen_frame"):
        build(True).to_wire()
    with pytest.warns(FrameClockWarning):
        _built(pld_ir, build(False))


def test_a_scene_that_plays_with_no_updater_stays_on_manims_clock():
    s = Scene(fps=10)
    s.play(FadeIn(Square()))
    with warnings.catch_warnings():
        warnings.simplefilter("error", FrameClockWarning)
        s.to_wire()
    assert s.frame_clock == "manim"
