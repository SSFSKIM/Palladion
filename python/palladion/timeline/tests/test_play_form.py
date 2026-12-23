"""The play form (C3 V3; root I1 as narrowed for build-time `play`, AD15's play-form rule):
`s.play` and `s.wait` append to the timeline in script order, a scene class's `construct`
runs at the hand-over, a plain read after a play answers where the plays leave the object,
and what would take effect from the first frame where Manim's takes effect at its line is
refused, naming the play that does it there, which builds as worded."""

from __future__ import annotations

import copy
import sys
import warnings

import numpy as np
import pytest

from palladion import (RIGHT, UP, Add, AnimationGroup, Circle, Dot, FadeIn, FadeOut, Parallel, Sequential, Square, VGroup,
                       Wait)
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.rate import linear
from palladion.timeline import Scene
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
    assert s.frame_clock == "exact"
    _built(pld_ir, s)


@pytest.mark.parametrize("form", ["play", "tree"])
@pytest.mark.parametrize("tail", ["none", "narration", "elastic"])
def test_fixed_motion_does_not_depend_on_authoring_form_or_tail(pld_ir, tmp_path, form, tail):
    """23/30 s and 4.1 s at 30 fps: the historical frame loop took 24 and 122
    frames respectively. Check each cut; the total alone could hide both errors."""
    from .test_timeline import _opacity, by_label, narrated, square

    if tail == "narration":
        s, n, _ = narrated(tmp_path)
    else:
        s = Scene(fps=30)
    fade = FadeIn(square("a"), key="fade", run_time=23 / 30, rate_func=linear)
    if form == "play":
        s.play(fade)
        s.wait(4.1)
        if tail == "narration":
            s.play(n)
        elif tail == "elastic":
            s.wait((1, None))
    else:
        rest = [n] if tail == "narration" else [Wait((1, None))] if tail == "elastic" else []
        s.timeline = Sequential(fade, Wait(4.1), *rest)

    _built(pld_ir, s)
    spans = by_label(pld_ir.spans())
    assert spans["fade"] == (0, 23)
    assert spans["Wait"] == (23, 146)
    assert _opacity(pld_ir, 22) == pytest.approx(22 / 23)
    assert _opacity(pld_ir, 23) == 1


@pytest.mark.parametrize("form", ["play", "tree"])
@pytest.mark.parametrize("reverse", [False, True])
@pytest.mark.parametrize(("word", "start"), [("curve", 15), ("graph", 37)])
def test_only_the_action_using_a_cue_moves(pld_ir, tmp_path, form, reverse, word, start):
    from .test_timeline import by_label, narrated, square

    s, n, _ = narrated(tmp_path)
    fixed = FadeIn(square("a"), run_time=23 / 30, key="fixed")
    cued = FadeIn(square("b").shift(2 * RIGHT), run_time=1, key="cued").at(n.cue(word))
    args = (cued, fixed, n) if reverse else (n, fixed, cued)
    if form == "play":
        s.play(*args)
    else:
        s.timeline = Sequential(Parallel(*args))
    _built(pld_ir, s)
    spans = by_label(pld_ir.spans())
    assert spans["fixed"] == (0, 23)
    assert spans["cued"] == (start, start + 30)
    assert len(pld_ir.entities(start - 1)) == 1
    assert len(pld_ir.entities(start + 1)) == 2


def test_an_instant_edit_settles_before_the_next_play_at_the_solved_cut(pld_ir, tmp_path):
    """A plain read of a known pose must agree with the next clip's actual start.
    The historical frame loop applied the instant shift a frame later."""
    from palladion.animation.tests.golden import Evaluated

    s = Scene(fps=30)
    x = Square(key="x")
    s.add(x)
    s.play(x.animate.shift(RIGHT), run_time=23 / 30, rate_func=linear)
    s.play(x.animate.shift(UP), run_time=0)
    pose = x.get_center()
    s.play(x.animate.shift(RIGHT), run_time=1, rate_func=linear)
    ev = Evaluated(pld_ir.exe, s, tmp_path)

    def center(frame):
        points = ev.points("x", frame)
        return (points.max(axis=0) + points.min(axis=0)) / 2

    np.testing.assert_allclose(pose, [1, 1, 0])
    np.testing.assert_allclose(center(22), [22 / 23, 0, 0])
    np.testing.assert_allclose(center(23), pose)
    np.testing.assert_allclose(center(24), [1 + 1 / 30, 1, 0])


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
    s = Scene(fps=10)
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


def test_the_default_builds_an_updater_without_trying_the_historical_clock(pld_ir):
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        _built(pld_ir, _held())
    assert _held().to_wire() == _held(frame_clock="exact").to_wire()
    with pytest.raises(UpdaterRefused, match="frame_clock='manim'"):
        _held(frame_clock="manim").to_wire()


@pytest.mark.parametrize("frozen", [False, True])
def test_a_frozen_wait_is_not_an_implicit_clock_switch(pld_ir, frozen):
    with pytest.raises(ValueError, match="drop frozen_frame"):
        _held(frozen=frozen).to_wire()
    _built(pld_ir, _held())


def _nested(**clock):
    s = Scene(fps=10, **clock)
    a, b, c = Square(), Circle(), Dot()
    s.play(AnimationGroup(AnimationGroup(FadeIn(a), FadeIn(b)), FadeIn(c)))
    s.wait(0.5)
    return s


def test_nested_groups_build_without_retry_and_an_explicit_clock_is_not_changed(pld_ir):
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        _built(pld_ir, _nested())
    with pytest.raises(NotImplementedError, match='drop frame_clock="manim"'):
        _nested(frame_clock="manim").to_wire()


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
    first.add(sq)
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
    first.add(sq)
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
    first.add(sq)
    first.play(sq.animate.shift(RIGHT))
    first.to_wire()
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        Scene(fps=10)
    assert not [w for w in got if issubclass(w.category, ScriptDroppedWarning)]


@pytest.mark.parametrize("form", ["play", "tree"])
@pytest.mark.parametrize("reverse", [False, True], ids=["listed", "reversed"])
def test_two_writers_of_one_object_in_a_play_compose_without_a_warning(pld_ir, tmp_path, form, reverse):
    """`s.play(Write(z), FadeIn(z))` and the same play as a tree, either listed first: no warning,
    and the dot is outlined and then filled (a linear Write over 1 s at 10 fps) with every channel
    multiplied by the FadeIn's opacity."""
    from palladion import Write
    from palladion.animation.tests.golden import Evaluated
    from palladion.rate import smooth

    s = Scene(fps=10)
    z = Dot([2, 2, 0], key="z")
    s.add(z)
    items = (Write(z, run_time=1), FadeIn(z, run_time=1))
    items = items[::-1] if reverse else items
    if form == "play":
        s.play(*items)
        s.wait(1)
    else:
        s.timeline = Sequential(Parallel(*items), Wait(1))
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter("always")
        ev = Evaluated(pld_ir.exe, s, tmp_path)
    assert not caught, [str(w.message) for w in caught]
    assert len(ev.frames) == 21
    for f in range(21):
        t = min(f / 10, 1)
        want = [max(0.0, 2 * t - 1) * smooth(t), smooth(t), 2 * min(1.0, 2 * (1 - t))]
        np.testing.assert_allclose(ev.style("z", f)[[3, 7, 8]], want, atol=1e-9, err_msg=f)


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
def test_a_scene_list_refusal_is_the_native_refusal_without_a_second_attempt(route, request):
    from palladion.timeline.owners import OwnerRefused
    from palladion.timeline.scenelist import OrderRefused

    if route == "windows":
        request.getfixturevalue("windows_route")
    with pytest.raises((OrderRefused, OwnerRefused)) as want:
        _owners_pair(frame_clock="exact").to_wire()
    with pytest.raises(type(want.value)) as got:
        _owners_pair().to_wire()
    assert getattr(got.value, "__notes__", ()) == getattr(want.value, "__notes__", ())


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
            self.add(sq)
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


def test_a_frozen_wait_with_an_elastic_one_names_the_same_remedy(pld_ir):
    def scene(**kw):
        s = Scene(fps=10)
        s.play(FadeIn(Square()))
        s.wait((1, None))
        s.wait(0.5, **kw)
        return s

    with pytest.raises(ValueError, match="drop frozen_frame"):
        scene(frozen_frame=True).to_wire()
    _built(pld_ir, scene())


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


def test_serializing_a_play_score_ends_authoring_before_a_stale_pose_can_enter_it():
    s = Scene(fps=10)
    a = Square()
    s.add(a)
    s.play(a.animate.shift(2 * RIGHT))
    wire = s.to_wire()
    # Hand-over has released this scene's read context. A copy now sees
    # the base rather than the cut. Never put it back into the same score.
    fade = FadeIn(a.copy())
    duration = fade.length
    _refused(lambda: s.play(fade, run_time=3), "PLAY_SCRIPT_ENDED", "play", "to_wire")
    assert fade.length == duration
    _refused(lambda: s.wait(), "PLAY_SCRIPT_ENDED", "wait")
    assert s.to_wire() == wire


def test_resuming_a_dropped_score_does_not_take_the_other_scripts_reads():
    first = Scene(fps=10)
    a = Square()
    first.add(a)
    first.play(a.animate.shift(RIGHT))
    with pytest.warns(ScriptDroppedWarning):
        second = Scene(fps=10)
    b = Circle()
    second.add(b)
    second.play(b.animate.shift(UP))
    _refused(lambda: first.play(FadeIn(a.copy())), "PLAY_SCRIPT_ENDED", "another scene")
    np.testing.assert_allclose(b.get_center(), UP, atol=1e-8)
    second.wait()
    second.to_wire()
    first.to_wire()


@pytest.mark.parametrize("end", ["handed-over", "dropped"])
@pytest.mark.parametrize("target", ["add", "alias", "root", "rebind", "animation-group"])
def test_a_played_tree_cannot_be_extended_or_replaced_behind_the_scripts_back(pld_ir, end, target):
    s, a = Scene(fps=10), Square()
    inner = AnimationGroup(a.animate.shift(RIGHT))
    g = Sequential(FadeIn(a), inner)
    alias = g.items
    s.play(g)
    root = s.timeline
    if end == "handed-over":
        wire = s.to_wire()
    else:
        with pytest.warns(ScriptDroppedWarning):
            Scene()
    stale = FadeIn(a.copy())
    with pytest.raises(DiagnosticError, match="PLAY_SCRIPT"):
        if target == "add":
            g.add(stale)
        elif target == "alias":
            alias[:] = [stale]
        elif target == "root":
            root.items[0] = stale
        elif target == "rebind":
            g.items = [stale]
        else:
            inner.animations[0] = stale
    _built(pld_ir, s)
    if end == "handed-over":
        assert s.to_wire() == wire

    # The same syntax is an editable value in an explicit tree, including a
    # copy of a group already played in another scene.
    other = Scene(fps=10)
    other.timeline = g.copy()
    other.timeline.add(Wait(.2))
    _built(pld_ir, other)


def test_a_played_chain_cannot_record_a_new_operand_after_hand_over():
    s, a = Scene(), Square()
    s.add(a)
    anim = a.animate.shift(RIGHT)
    record = anim.move_to
    s.play(anim)
    wire = s.to_wire()
    with pytest.raises(DiagnosticError, match="PLAY_SCRIPT"):
        record(a.copy())
    assert s.to_wire() == wire


@pytest.mark.parametrize("edit", ["held", "rate", "anchor"])
def test_played_wrapper_cannot_replace_or_retime_the_recorded_cut(edit):
    from palladion import ChangeSpeed

    s, a = Scene(), Square()
    s.add(a)
    wrapped = ChangeSpeed(a.animate.shift(RIGHT), {0: 1})
    s.play(wrapped)
    wire = s.to_wire()
    with pytest.raises(DiagnosticError, match="PLAY_SCRIPT_EDIT"):
        if edit == "held":
            wrapped.anim = FadeIn(a.copy())
        elif edit == "rate":
            wrapped.set_rate_func(lambda p: 0)
        else:
            wrapped.at(1)
    assert s.to_wire() == wire


@pytest.mark.parametrize("edit", ["replace", "delete"])
def test_a_played_turn_keeps_the_pose_used_for_copies(pld_ir, tmp_path, edit):
    from palladion import ORIGIN, Rotate
    from palladion.animation.tests.golden import Evaluated

    s, a = Scene(fps=10), Square(key="a").shift(RIGHT)
    s.add(a)
    turn = Rotate(a, angle=np.pi / 2, about_point=ORIGIN)
    s.play(turn)
    with pytest.raises(DiagnosticError, match="PLAY_SCRIPT_EDIT"):
        if edit == "replace":
            turn.angle = np.pi
        else:
            del turn.angle
    pose = copy.deepcopy(a).get_center()
    np.testing.assert_allclose(pose, UP, atol=1e-9)
    s.wait(.1)
    points = Evaluated(pld_ir.exe, s, tmp_path).points("a", 10)
    np.testing.assert_allclose((points.max(axis=0) + points.min(axis=0)) / 2, pose, atol=1e-9)


@pytest.mark.parametrize("method", ["move_to", "scale"])
def test_a_played_camera_chain_cannot_record_again_after_hand_over(method):
    s, a = Scene(), Square()
    s.add(a)
    pan = s.camera.frame.animate.shift(RIGHT)
    record = getattr(pan, method)
    s.play(a.animate.shift(UP))
    s.play(pan)

    def export():  # keep the camera's source location the same across exports
        return s.to_wire()

    wire = export()
    with pytest.raises(DiagnosticError, match="PLAY_SCRIPT_EDIT"):
        record(a if method == "move_to" else 2)
    assert export() == wire


@pytest.mark.parametrize("clone", [copy.copy, copy.deepcopy])
def test_copying_a_played_score_list_detaches_the_list_not_its_aliases(clone):
    s = Scene()
    s.wait(.5)
    items = s.timeline.items
    detached = clone(items)
    assert detached[0].run_time == .5
    detached.clear()
    with pytest.raises(DiagnosticError, match="PLAY_SCRIPT_EDIT"):
        items.clear()
    assert len(s.timeline.items) == 1
    s.to_wire()


def test_play_preflights_every_argument_before_overriding_any():
    from palladion.rate import smooth

    s = Scene()
    played = Wait().at(0.5)  # held to one moment of the scene, so it can't be played again
    s.play(played)
    fresh = AnimationGroup(Wait())
    with pytest.raises(ValueError, match="has been played"):
        s.play(fresh, played, run_time=3, rate_func=smooth)
    # Under the Manim clock the group must still inherit its members' duration.
    assert (fresh.run_time, fresh.rate_func, fresh._run_time_given) == (1, linear, False)
    s.play(fresh)
    s.to_wire()


@pytest.mark.parametrize("change", ["move", "paint", "owner"])
def test_play_can_animate_a_readout_without_taking_an_independent_copy(fake, change):
    from palladion import BLUE, DecimalNumber, VGroup
    from palladion.expr import time

    def wire(play):
        scene = Scene(fps=30)
        readout = DecimalNumber(time(), value_range=(0, 4))
        subject = VGroup(readout, Square()) if change == "owner" else readout
        scene.add(subject)
        at = readout.get_center()
        move = subject.animate.set_color(BLUE) if change == "paint" else subject.animate.shift(RIGHT)
        if play:
            scene.play(move)
            # Where it is now, at the time of this line (here every digit is as wide).
            assert np.allclose(readout.get_center(), at + (RIGHT if change != "paint" else 0))
        else:
            scene.timeline = Sequential(move)
        return scene.to_wire()

    from .wiremodel import Model

    # The private snapshot cannot change the declarations or lose an
    # edit. The scripts' provenance may differ.
    play, tree = Model(wire(True)), Model(wire(False))
    assert tree.tracks and play.tracks == tree.tracks
    assert play.base == tree.base and play.parents == tree.parents


def test_a_readout_and_what_plays_beside_it_are_read_where_they_end(fake):
    from palladion import DecimalNumber
    from palladion.expr import time

    s = Scene(fps=30)
    value = DecimalNumber(time(), value_range=(0, 4))
    box = Square()
    s.add(box, value)
    at = value.get_center()
    s.play(value.animate.shift(UP), box.animate.shift(RIGHT))
    assert np.allclose(box.get_center(), RIGHT)
    assert np.allclose(value.get_center(), at + UP) and np.allclose(VGroup(value).get_center(), at + UP)
    s.to_wire()
    with pytest.raises(NotImplementedError, match="same value tracker"):
        value.copy()
