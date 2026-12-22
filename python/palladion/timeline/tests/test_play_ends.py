"""The play form's proved list (C3 V3, `timeline/script_state.py`): a plain read after a play
of one animation answers Manim's end state where that animation is on the list, and is
refused by name (`PLAY_READ_UNKNOWN`) where it is not; a read after a play of several
animations answers each one's end where they stand apart (each on the list of ends known
beside others, no shared object, none reading another), and is otherwise refused for every
object they touch, but where each writes paint alone (its geometry answers). Each case against the pinned release's own end state
(`play_ends_manim.json`, written by `play_ends_manim.py` under CE 0.20.1).

A case that answers: every object's reads after the plays are the release's, as a change
from where it stood before them (the base the two libraries draw may differ in the last
digits of a curve's box, never in a change a play makes). A case refused because its end is
not known: each read of a named object is refused or answers the release's value, and at
least one refused read is one whose release value differs from the base (a read of the base
would be wrong there). A play of several animations: each read of an object they touch is
refused, naming the separate-plays remedy, or answers the release's value."""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.timeline import Scene, script_state

RECORD = json.loads((Path(__file__).with_name("play_ends_manim.json")).read_text())
TOL = plain_reads.TOLERANCE  # 1 px at 1080p
OPEN = ("line", "path")
NAMES = ("a", "b", "c", "line", "dot", "path", "f", "arr")


@pytest.fixture(autouse=True)
def _script_state_let_go():
    yield
    plain_reads.HOOK[0] = None


class _Objects:
    def __init__(self):
        self.a = P.Square().shift(0.3 * P.RIGHT)
        self.b = P.Circle(radius=0.5).shift(P.LEFT)
        self.c = P.Triangle().shift(2 * P.DOWN)
        self.line = P.Line(P.LEFT, P.RIGHT)
        self.dot = P.Dot()
        self.path = P.Line(2 * P.LEFT, 2 * P.RIGHT + P.UP)
        self.f = P.Square(side_length=1).set_fill(P.BLUE, 0.5).shift(2 * P.UP)
        self.arr = P.Arrow(P.LEFT, P.RIGHT).shift(3 * P.DOWN)


_FIELDS = {
    "center": lambda m: [float(x) for x in m.get_center()],
    "width": lambda m: float(m.width),
    "height": lambda m: float(m.height),
    "fill_opacity": lambda m: float(m.get_fill_opacity()),
    "stroke_opacity": lambda m: float(m.get_stroke_opacity()),
    "stroke_color": lambda m: m.get_stroke_color().to_hex().lower(),
    "start": lambda m: [float(x) for x in m.get_start()],
    "end": lambda m: [float(x) for x in m.get_end()],
}
REFUSED_READ = object()


def _fields(name: str) -> list:
    return [f for f in _FIELDS if name in OPEN or f not in ("start", "end")]


def _reads(m, name: str) -> dict:
    return {f: _FIELDS[f](m) for f in _fields(name)}


def _each_read(m, name: str) -> dict:
    """Each read on its own: its value, or (`REFUSED_READ`, the refusal's text)."""
    out = {}
    for f in _fields(name):
        try:
            out[f] = _FIELDS[f](m)
        except DiagnosticError as e:
            assert e.code == "PLAY_READ_UNKNOWN", str(e)
            out[f] = (REFUSED_READ, str(e))
    return out


there_and_back = P.there_and_back
T = P
CASES = {
    "wait": lambda s, o: ["wait"],
    "add": lambda s, o: [[T.Add(o.arr, run_time=0.5)]],
    "flash": lambda s, o: [[T.Flash(o.a)]],
    "circumscribe": lambda s, o: [[T.Circumscribe(o.a)]],
    "broadcast": lambda s, o: [[T.Broadcast(o.b)]],
    "passing_flash_thinning": lambda s, o: [[T.ShowPassingFlashWithThinningStrokeWidth(o.line)]],
    "focus_on": lambda s, o: [[T.FocusOn(o.a)]],
    "passing_flash": lambda s, o: [[T.ShowPassingFlash(o.line, time_width=0.3)]],
    "passing_flash_there_and_back": lambda s, o: [[T.ShowPassingFlash(o.line, time_width=0.3,
                                                                      rate_func=there_and_back)]],
    "fade_transform": lambda s, o: [[T.FadeTransform(o.a, o.b)]],
    "fade_transform_there_and_back": lambda s, o: [[T.FadeTransform(o.a, o.b, rate_func=there_and_back)]],
    "fade_transform_pieces": lambda s, o: [[T.FadeTransformPieces(o.a, o.b)]],
    "animate": lambda s, o: [[o.a.animate.shift(T.RIGHT).scale(0.5).set_color(T.RED)]],
    "animate_operand": lambda s, o: [[o.b.animate.next_to(o.a, T.UP)]],
    "animate_there_and_back": lambda s, o: [[o.a.animate(rate_func=there_and_back).shift(T.RIGHT)]],
    "animate_lagged": lambda s, o: [[T.VGroup(o.a, o.b).animate(lag_ratio=0.5).shift(T.UP)]],
    "rotate": lambda s, o: [[T.Rotate(o.line, T.PI / 3)]],
    "rotate_reversed": lambda s, o: [[T.Rotate(o.line, T.PI / 3, reverse_rate_function=True)]],
    "rotate_about_point": lambda s, o: [[T.Rotate(o.line, T.PI / 2, about_point=T.RIGHT)]],
    "rotating": lambda s, o: [[T.Rotating(o.line, angle=T.PI / 2, run_time=1)]],
    "rotating_there_and_back": lambda s, o: [[T.Rotating(o.line, angle=T.PI / 2, run_time=1,
                                                         rate_func=there_and_back)]],
    "rotating_reversed": lambda s, o: [[T.Rotating(o.line, angle=T.PI / 2, run_time=1, reverse_rate_function=True)]],
    "fade_to_color": lambda s, o: [[T.FadeToColor(o.a, T.RED)]],
    "fade_to_color_there_and_back": lambda s, o: [[T.FadeToColor(o.a, T.RED, rate_func=there_and_back)]],
    "scale_in_place": lambda s, o: [[T.ScaleInPlace(o.a, 2)]],
    "indicate": lambda s, o: [[T.Indicate(o.a)]],
    "grow_from_point": lambda s, o: [[T.GrowFromPoint(o.a, 2 * T.UP)]],
    "grow_from_center": lambda s, o: [[T.GrowFromCenter(o.a)]],
    "grow_from_edge": lambda s, o: [[T.GrowFromEdge(o.a, T.DOWN)]],
    "grow_arrow": lambda s, o: [[T.GrowArrow(o.arr)]],
    "spin_in": lambda s, o: [[T.SpinInFromNothing(o.a)]],
    "fade_in_shift": lambda s, o: [[T.FadeIn(o.a, shift=T.UP)]],
    "fade_in_there_and_back": lambda s, o: [[T.FadeIn(o.a, shift=T.UP, rate_func=there_and_back)]],
    "fade_in_reversed": lambda s, o: [[T.FadeIn(o.a, shift=T.UP, reverse_rate_function=True)]],
    "fade_out_shift": lambda s, o: [[T.FadeOut(o.a, shift=T.UP)]],
    "fade_out_there_and_back": lambda s, o: [[T.FadeOut(o.a, shift=T.UP, rate_func=there_and_back)]],
    "fade_out_reversed": lambda s, o: [[T.FadeOut(o.a, shift=T.UP, reverse_rate_function=True)]],
    "create": lambda s, o: [[T.Create(o.line)]],
    "write": lambda s, o: [[T.Write(T.VGroup(o.a, o.b))]],
    "draw_border_then_fill": lambda s, o: [[T.DrawBorderThenFill(o.f)]],
    "create_reversed": lambda s, o: [[T.Create(o.line, reverse_rate_function=True)]],
    "create_there_and_back": lambda s, o: [[T.Create(o.line, rate_func=there_and_back)]],
    "show_increasing_subsets": lambda s, o: [[T.ShowIncreasingSubsets(T.VGroup(o.a, o.b))]],
    "wiggle": lambda s, o: [[T.Wiggle(o.a)]],
    "wiggle_there_and_back": lambda s, o: [[T.Wiggle(o.a, rate_func=there_and_back)]],
    "apply_wave": lambda s, o: [[T.ApplyWave(o.line)]],
    "apply_wave_there_and_back": lambda s, o: [[T.ApplyWave(o.line, rate_func=there_and_back)]],
    "transform_from_copy": lambda s, o: [[T.TransformFromCopy(o.a, o.b)]],
    "transform_from_copy_there_and_back": lambda s, o: [[T.TransformFromCopy(o.a, o.b, rate_func=there_and_back)]],
    "transform_from_copy_reversed": lambda s, o: [[T.TransformFromCopy(o.a, o.b, reverse_rate_function=True)]],
    "replacement_transform": lambda s, o: [[T.ReplacementTransform(o.a, o.c)]],
    "replacement_transform_there_and_back": lambda s, o: [[T.ReplacementTransform(o.a, o.c,
                                                                                   rate_func=there_and_back)]],
    "move_along_path": lambda s, o: [[T.MoveAlongPath(o.dot, o.path)]],
    "move_along_path_reversed": lambda s, o: [[T.MoveAlongPath(o.dot, o.path, reverse_rate_function=True)]],
    "move_along_path_there_and_back": lambda s, o: [[T.MoveAlongPath(o.dot, o.path, rate_func=there_and_back)]],
    "move_along_moving_path": lambda s, o: [[o.path.animate.shift(T.UP), T.MoveAlongPath(o.dot, o.path)]],
    "group_there_and_back": lambda s, o: [[T.AnimationGroup(o.a.animate.shift(T.RIGHT), rate_func=there_and_back)]],
    "speed_animate": lambda s, o: [[T.ChangeSpeed(o.a.animate.shift(T.RIGHT), speedinfo={0.5: 2})]],
    "speed_there_and_back": lambda s, o: [[T.ChangeSpeed(o.a.animate.shift(T.RIGHT), speedinfo={0.5: 2},
                                                         rate_func=there_and_back)]],
    "speed_group": lambda s, o: [[T.ChangeSpeed(T.AnimationGroup(o.a.animate.shift(T.RIGHT)), speedinfo={0.5: 2})]],
    "speed_linear": lambda s, o: [[T.ChangeSpeed(o.a.animate(rate_func=T.linear).shift(T.RIGHT), speedinfo={0.5: 2})]],
    "speed_linear_short": lambda s, o: [[T.ChangeSpeed(o.a.animate(run_time=0.35, rate_func=T.linear).shift(T.RIGHT),
                                                       speedinfo={0.5: 2})]],
    "stale_operand": lambda s, o: [lambda: s.play(o.a.animate.shift(T.RIGHT)),
                                   lambda: s.play(o.a.animate(rate_func=lambda t: 0.5 * t).shift(T.RIGHT)),
                                   lambda: s.play(o.b.animate.move_to(o.a))],
    "parallel_operand": lambda s, o: [[T.AnimationGroup(o.a.animate.shift(T.RIGHT), o.b.animate.shift(T.UP)),
                                       o.c.animate.move_to(o.a)]],
    "parallel_operand_after": lambda s, o: [[o.c.animate.move_to(o.a),
                                             T.AnimationGroup(o.a.animate.shift(T.RIGHT), o.b.animate.shift(T.UP))]],
    "two_writers": lambda s, o: [[o.a.animate.shift(T.RIGHT), o.a.animate.shift(T.UP)]],
    "succession_replacement": lambda s, o: [[T.Succession(o.c.animate.shift(T.UP), T.ReplacementTransform(o.a, o.c))]],
    "race_fade_then_edit": lambda s, o: [[T.FadeIn(o.a), o.a.animate.shift(T.RIGHT)]],
    "race_edit_then_fade": lambda s, o: [[o.a.animate.shift(T.RIGHT), T.FadeIn(o.a)]],
    "siblings_in_one_owner": lambda s, o: [lambda: s.add(T.VGroup(o.a, o.b)),
                                           [o.a.animate.shift(T.UP), o.b.animate.shift(T.DOWN)]],
    "two_writers_last_finishes_first": lambda s, o: [[o.a.animate(run_time=2).shift(T.RIGHT),
                                                      o.a.animate(run_time=1).shift(T.UP).set_color(T.RED)]],
    "two_paint_writers": lambda s, o: [[o.a.animate.set_color(T.RED), o.a.animate.set_color(T.BLUE)]],
    "two_paint_writers_keys_differ": lambda s, o: [[o.f.animate.set_stroke(opacity=0.35),
                                                    o.f.animate.set_fill(opacity=0.35)]],
    "succession_fade_after_move": lambda s, o: [[T.Succession(T.FadeIn(o.dot), T.MoveAlongPath(o.dot, o.path),
                                                              T.FadeOut(o.dot))]],
    "lagged_group_fade_after_move": lambda s, o: [[T.AnimationGroup(T.FadeIn(o.dot), T.MoveAlongPath(o.dot, o.path),
                                                                    T.FadeOut(o.dot), lag_ratio=1)]],
    "apart_moves": lambda s, o: [[o.a.animate.shift(T.RIGHT).scale(0.5), o.b.animate.shift(T.UP).set_color(T.RED)]],
    "apart_fade_ins": lambda s, o: [[T.FadeIn(o.a, shift=T.UP), T.FadeIn(o.b, shift=T.DOWN)]],
    "apart_reveals": lambda s, o: [[T.Create(o.line), T.DrawBorderThenFill(o.f), T.Write(o.c)]],
    "apart_indications": lambda s, o: [[T.Indicate(o.a), T.Wiggle(o.b), T.ApplyWave(o.line)]],
    "apart_turns_and_paint": lambda s, o: [[T.Rotate(o.line, T.PI / 3), T.FadeToColor(o.a, T.RED),
                                            T.ScaleInPlace(o.b, 2)]],
    "apart_fade_out_grow": lambda s, o: [[T.FadeOut(o.a, shift=T.UP), T.GrowFromCenter(o.b),
                                          T.SpinInFromNothing(o.c)]],
    "apart_succession": lambda s, o: [[T.Succession(T.FadeIn(o.a), o.b.animate.shift(T.UP), T.Create(o.line))]],
    "apart_flash_fade_out": lambda s, o: [[T.ShowPassingFlash(o.line, time_width=0.3), T.FadeOut(o.a),
                                           o.b.animate.shift(T.UP)]],
    "apart_owner_edit_after": lambda s, o: [[T.FadeIn(o.a), T.FadeIn(o.b)],
                                            lambda: setattr(o, "g", T.VGroup(o.a, o.b)),
                                            lambda: s.play(o.g.animate.scale(0.72).move_to([0, 2.35, 0]))],
    "apart_constant_point": lambda s, o: [[o.a.animate.move_to(o.c.get_center()), o.b.animate.shift(T.UP)]],
    "apart_move_along_path": lambda s, o: [[T.MoveAlongPath(o.dot, o.path), T.Create(o.c)]],
    "together_operand": lambda s, o: [[o.a.animate.shift(T.RIGHT), o.b.animate.next_to(o.a, T.UP)]],
    "together_mobject_operand": lambda s, o: [[o.a.animate.move_to(o.c), o.c.animate.shift(T.UP)]],
    "together_nested": lambda s, o: [[o.a.animate.shift(T.RIGHT), T.FadeIn(T.VGroup(o.a, o.b), shift=T.UP)]],
    "together_off_list": lambda s, o: [[o.a.animate.shift(T.RIGHT), T.ReplacementTransform(o.b, o.c)]],
    "together_unknown_end": lambda s, o: [[T.FadeIn(o.a, shift=T.UP, rate_func=there_and_back),
                                           o.b.animate.shift(T.UP)]],
    # a TransformFromCopy beside others where no other one touches its source or target; refused where one does
    "tfc_beside_fade_in": lambda s, o: [[T.TransformFromCopy(o.a, o.b), T.FadeIn(o.c, shift=T.UP)]],
    "tfc_beside_write": lambda s, o: [[T.TransformFromCopy(o.a, o.b), T.Write(o.c)]],
    "tfc_source_faded_in": lambda s, o: [[T.TransformFromCopy(o.a, o.b), T.FadeIn(o.a, shift=T.UP)]],
    "tfc_source_written": lambda s, o: [[T.TransformFromCopy(o.a, o.b), T.Write(o.a)]],
    # a box read of a TransformFromCopy's target through next_to, on an object off the timeline
    "tfc_then_next_to": lambda s, o: [[T.TransformFromCopy(o.a, o.b)], lambda: o.arr.next_to(o.b, T.UP)],
}

# One-animation plays refused because their end is not known here, by case: the objects whose
# reads may be refused. Every other one-animation case answers.
REFUSED = {
    "show_increasing_subsets": ("a", "b"),  # its members' opacity; their geometry answers
    "fade_in_there_and_back": ("a",),  # left at its faded start: shifted down, opacity 0
    "fade_in_reversed": ("a",),
    "fade_out_reversed": ("a",),  # its clean-up's progress 0 is the faded end, reversed
    "create_reversed": ("line",),  # an empty range: none of its path drawn
    "create_there_and_back": ("line",),
    "stale_operand": ("a", "b"),  # a ends partway; b reads a's state at its line, not known here
    "transform_from_copy_reversed": ("b",),  # the target left at the source; the source as it was
}
# Plays of several animations that do not stand apart (`ScriptState._apart`), by case: the
# objects they touch. Each read of one is refused, or (where every animation touching it writes
# paint alone) its geometry answers the release's. A play whose animations stand apart answers
# ("apart_*", "siblings_in_one_owner").
SEVERAL = {
    "move_along_moving_path": ("dot", "path"),
    "parallel_operand": ("a", "b", "c"),
    "parallel_operand_after": ("a", "b", "c"),
    "two_writers": ("a",),
    "succession_replacement": ("a", "c"),
    "race_fade_then_edit": ("a",),
    "race_edit_then_fade": ("a",),
    "two_writers_last_finishes_first": ("a",),
    "two_paint_writers": ("a",),
    "two_paint_writers_keys_differ": ("f",),
    "succession_fade_after_move": ("dot",),
    "lagged_group_fade_after_move": ("dot",),
    "together_operand": ("a", "b"),  # b's target reads a at its line, which the play moves
    "together_mobject_operand": ("a", "c"),  # a mobject argument is an operand, a point read at the line is not
    "together_nested": ("a", "b"),  # the fade's family holds a: Manim's fade, listed later, undoes the shift
    "together_off_list": ("a", "b"),  # a replacement is off the list of ends known beside others
    "together_unknown_end": ("a", "b"),  # the fade's end is not proved
    "tfc_source_faded_in": ("a", "b"),  # another animation touches the source the copy is taken from
    "tfc_source_written": ("a", "b"),
}
PAINT_ONLY = {"two_paint_writers", "two_paint_writers_keys_differ"}
PAINT_FIELDS = {"fill_opacity", "stroke_opacity", "stroke_color"}
# Refused where the base is right but a replay of the edit is not: the release's remap of a
# ChangeSpeed under smooth (whose value at 1 is the int 1) leaves `a` where it began; under
# linear (a float) it ends at 1 ("speed_linear", "speed_linear_short": answered).
UNDONE = {"speed_animate": ("a",)}
ANSWERED = sorted(set(CASES) - set(REFUSED) - set(SEVERAL) - set(UNDONE))


def _play(case: str):
    # The release drops the first of two disjoint paint writes. Keep
    # that record on its historical clock; test_settled_cut checks both
    # writes against the native package.
    s = Scene(fps=10, frame_clock="manim" if case == "two_paint_writers_keys_differ" else "exact")
    o = _Objects()
    s.add(o.a, o.b, o.c, o.line, o.dot, o.path, o.f)
    before = {n: _reads(getattr(o, n), n) for n in NAMES}
    for step in CASES[case](s, o):
        if step == "wait":
            s.wait(0.5)
        elif callable(step):
            step()
        else:
            s.play(*step)
    return s, o, before


def _close(got, want) -> bool:
    return bool(np.allclose(np.asarray(got, float), np.asarray(want, float), atol=TOL, rtol=0))


def _matches(case: str, name: str, key: str, before, value) -> bool:
    """Whether `value`, the read `key` of `name` after the case's plays, is the release's, as
    a change from `before` (this build's read before the plays)."""
    ce = RECORD[case]
    ce_before, ce_after = ce["before"][name][key], ce["after"][name][key]
    if key == "stroke_color":
        return value == (before if ce_after == ce_before else ce_after)
    return _close(value, np.asarray(before, float) + np.asarray(ce_after, float) - np.asarray(ce_before, float))


def _answers_as_the_release(case: str, name: str, before: dict, after: dict) -> None:
    for key, value in after.items():
        assert not _refused(value), (case, name, key, value)
        assert _matches(case, name, key, before[key], value), (case, name, key, value)


def _refused(value) -> bool:
    return isinstance(value, tuple) and len(value) == 2 and value[0] is REFUSED_READ


def _read_is_wrong(case: str, name: str, key: str) -> bool:
    """Whether the release's value of this read differs from its value before the plays: a
    read of the base would be wrong."""
    b, a = RECORD[case]["before"][name][key], RECORD[case]["after"][name][key]
    return b != a if key == "stroke_color" else not _close(a, b)


def test_the_cases_are_the_records():
    assert sorted(CASES) == sorted(RECORD)


@pytest.mark.parametrize("case", ANSWERED)
def test_a_read_after_a_proved_play_answers_the_releases_end_state(case):
    """Each entry of the proved list against the release: the objects its play touches
    stand where Manim's play leaves them; the rest stand where they stood."""
    s, o, before = _play(case)
    for n in NAMES:
        _answers_as_the_release(case, n, before[n], _each_read(getattr(o, n), n))
    s.to_wire()


@pytest.mark.parametrize("case", sorted(REFUSED))
def test_a_read_after_a_play_off_the_list_is_refused_where_the_read_is_wrong(case):
    """A play of one animation off the list (a class, shape or rate end not proved, an
    operand not known): each read of a named object is refused or answers the release's value,
    and a refused read whose release value differs from the base shows the refusal is due (a
    read of the base would be wrong); the other objects answer."""
    s, o, before = _play(case)
    for n in NAMES:
        got = _each_read(getattr(o, n), n)
        if n not in REFUSED[case]:
            _answers_as_the_release(case, n, before[n], got)
            continue
        wrong = [_read_is_wrong(case, n, k) for k, v in got.items() if _refused(v)]
        for k, v in got.items():
            if not _refused(v):
                assert _matches(case, n, k, before[n][k], v), (case, n, k, v)
        assert any(wrong), (case, n, got)


@pytest.mark.parametrize("case", sorted(SEVERAL))
def test_a_read_after_a_play_of_several_animations_is_refused_naming_separate_plays(case):
    """A play of several animations: each read of an object they touch is refused by name with
    the separate-plays remedy, or answers the release's value; where every animation touching
    it writes paint alone, its geometry answers and only its paint is refused."""
    s, o, before = _play(case)
    for n in NAMES:
        got = _each_read(getattr(o, n), n)
        if n not in SEVERAL[case]:
            _answers_as_the_release(case, n, before[n], got)
            continue
        refused = {k for k, v in got.items() if _refused(v)}
        assert refused, (case, n)
        for k in refused:
            assert "separate s.play calls" in got[k][1] and "changes the timing" in got[k][1], got[k][1]
        for k, v in got.items():
            if k not in refused:
                assert _matches(case, n, k, before[n][k], v), (case, n, k, v)
        if case in PAINT_ONLY:
            assert refused == PAINT_FIELDS & set(got), (case, n, refused)


@pytest.mark.parametrize("case", sorted(UNDONE))
def test_an_edit_the_release_undoes_is_refused_where_its_replay_would_answer_the_edit(case):
    """`ChangeSpeed(a.animate.shift(RIGHT), ...)`: the release's remap can end at 0, leaving
    `a` where it began, not shifted: the read is refused (the edit's replay would answer
    shifted)."""
    s, o, before = _play(case)
    for n in UNDONE[case]:
        with pytest.raises(DiagnosticError) as e:
            getattr(o, n).get_center()
        assert e.value.code == "PLAY_READ_UNKNOWN"
        ce = RECORD[case]
        assert _close(ce["after"][n]["center"], ce["before"][n]["center"])
        assert not _close(ce["after"][n]["center"], np.asarray(ce["before"][n]["center"]) + (1.0, 0.0, 0.0))


@pytest.mark.parametrize("lag", [1, 0], ids=["int_lag_1", "int_lag_0"])
def test_a_change_speed_of_a_linear_chain_with_an_int_lag_is_refused(lag):
    """An int lag_ratio makes the rate's argument an int in the release's chain, and a linear
    rate's value then an int, which its remap truncates back to the start: only the float lag
    ("speed_linear") is proved, and this read is refused."""
    s = Scene(fps=10)
    o = _Objects()
    s.add(o.a)
    s.play(T.ChangeSpeed(o.a.animate(rate_func=T.linear, lag_ratio=lag).shift(T.RIGHT), speedinfo={0.5: 2}))
    with pytest.raises(DiagnosticError) as e:
        o.a.get_center()
    assert e.value.code == "PLAY_READ_UNKNOWN" and f"lag_ratio={lag!r}" in str(e.value), str(e.value)


def test_the_stale_operand_records_each_play_made_at_its_own_line():
    """The release's row is made in script order: `a` ends at its full shift then half the next
    (0.3 + 1 + 0.5), and `b`, moved to `a` at its own line, ends there too."""
    after = RECORD["stale_operand"]["after"]
    assert _close(after["a"]["center"], (1.8, 0.0, 0.0)) and _close(after["b"]["center"], (1.8, 0.0, 0.0))


@pytest.mark.parametrize("case,name", [("transform_from_copy", "b"), ("transform_from_copy_there_and_back", "b"),
                                       ("replacement_transform", "a"),
                                       ("replacement_transform_there_and_back", "a")])
def test_a_morphs_aligned_points_are_refused_and_its_box_answers(case, name):
    """Manim aligns a morph's points to the other shape's (a square's four curves to a
    triangle's, or back): the box answers the release's (above), a read of the points is
    refused by name."""
    s, o, before = _play(case)
    m = getattr(o, name)
    _answers_as_the_release(case, name, before[name], _each_read(m, name))
    for read in (lambda: m.get_all_points(), lambda: m.points, lambda: m.get_last_point(),
                 lambda: m.get_nth_curve_points(0), lambda: m.get_num_curves()):
        with pytest.raises(DiagnosticError) as e:
            read()
        assert e.value.code == "PLAY_READ_UNKNOWN" and "aligned" in str(e.value), str(e.value)


@pytest.mark.parametrize("make", [
    lambda o: T.SpinInFromNothing(o.a, rate_func=there_and_back),
    lambda o: T.GrowFromPoint(o.arr, 2 * T.UP, rate_func=there_and_back),
    lambda o: T.Indicate(o.arr, rate_func=T.linear),
    lambda o: T.ScaleInPlace(o.a, 2, rate_func=there_and_back),
], ids=["spin_in_there_and_back", "grow_arrow_from_point_there_and_back", "indicate_arrow_linear",
        "scale_in_place_there_and_back"])
def test_a_recorded_transform_at_an_end_no_record_covers_is_refused(make):
    """A shape of the recorded transforms is proved only at the ends its records cover: an
    introducer's start (its shape 1: a spin's turn, an arrow's tip, which its recorded edits do
    not draw whole), an indication left at its scaled end, a scale returned to where it began."""
    s = Scene(fps=10)
    o = _Objects()
    s.add(o.a, o.b)
    anim = make(o)
    s.play(anim)
    subject = anim.mobjects[0]
    for read in (lambda: subject.get_center(), lambda: subject.width):
        with pytest.raises(DiagnosticError) as e:
            read()
        assert e.value.code == "PLAY_READ_UNKNOWN" and "is proved here only where it gives" in str(e.value)
    assert np.allclose(o.b.get_center(), (-1.0, 0.0, 0.0))  # untouched: answers


def test_an_edit_of_a_group_holding_an_object_not_known_leaves_the_group_unknown():
    """Two squares in a group, the first moved partway (not known here), then the group scaled:
    Manim scales about the group's centre, which the first square's unknown place moves, so
    neither square's place, nor the group's, is known; each read is refused."""
    s = Scene(fps=10)
    left, right = P.Square().shift(0 * P.RIGHT), P.Square().shift(4 * P.RIGHT)
    g = P.VGroup(left, right)
    s.add(g)
    s.play(left.animate(rate_func=lambda t: 0.5 * t).shift(2 * P.RIGHT))
    s.play(g.animate.scale(2))
    for m in (right, g, left):
        with pytest.raises(DiagnosticError) as e:
            m.get_center()
        assert e.value.code == "PLAY_READ_UNKNOWN", str(e.value)


def test_a_transform_from_copy_reversed_marks_its_target_not_its_source():
    """Reversed, Manim leaves the target at the source's copy and never writes the source:
    the target's read is refused, the source's answers where it stood."""
    s, o, before = _play("transform_from_copy_reversed")
    with pytest.raises(DiagnosticError):
        o.b.get_center()
    assert _close(o.a.get_center(), before["a"]["center"])
    ce = RECORD["transform_from_copy_reversed"]
    assert _close(ce["after"]["a"]["center"], ce["before"]["a"]["center"])
    assert _close(ce["after"]["b"]["center"], ce["before"]["a"]["center"])


def test_a_read_after_a_play_of_several_animations_names_separate_plays_which_answer(pld_ir):
    """`s.play(a.animate.shift(...), b.animate.next_to(a, ...))` then a read of `a`: refused (b
    reads a, which the play moves), naming separate plays and that the timing changes; the
    remedy as worded (one play each) answers both reads and builds."""
    s = Scene(fps=10)
    a, b = P.Square(), P.Circle()
    s.add(a, b)
    s.play(a.animate.shift(P.RIGHT), b.animate.next_to(a, P.UP))
    with pytest.raises(DiagnosticError) as e:
        a.get_center()
    said = str(e.value)
    assert e.value.code == "PLAY_READ_UNKNOWN" and "separate s.play calls" in said and "timing" in said, said
    assert "reads" in said, said
    s2 = Scene(fps=10)
    a2, b2 = P.Square(), P.Circle()
    s2.add(a2, b2)
    s2.play(a2.animate.shift(P.RIGHT))
    s2.play(b2.animate.next_to(a2, P.UP))
    assert _close(a2.get_center(), (1.0, 0.0, 0.0)) and _close(b2.get_center(), (1.0, 2.25, 0.0))
    r = pld_ir.build(s2)
    assert r.returncode == 0, r.stderr


def test_a_read_of_an_owner_spanning_animations_that_stand_apart_answers_both_ends():
    """Two siblings each moved by its own animation in one play stand apart; a read of the
    owner they share spans both ends, each proved, and answers the release's box
    (play_ends_manim.json["siblings_in_one_owner"])."""
    s = Scene(fps=10)
    o = _Objects()
    g = P.VGroup(o.a, o.b)
    s.add(g)
    s.play(o.a.animate.shift(P.UP), o.b.animate.shift(P.DOWN))
    after = RECORD["siblings_in_one_owner"]["after"]
    lo = np.min([np.asarray(after[n]["center"]) - [after[n]["width"] / 2, after[n]["height"] / 2, 0]
                 for n in ("a", "b")], axis=0)
    hi = np.max([np.asarray(after[n]["center"]) + [after[n]["width"] / 2, after[n]["height"] / 2, 0]
                 for n in ("a", "b")], axis=0)
    assert _close(g.get_center(), (lo + hi) / 2), (g.get_center(), (lo + hi) / 2)
    assert _close(g.width, hi[0] - lo[0]) and _close(g.height, hi[1] - lo[1])


def test_apchem_s12s_owner_edit_after_two_apart_fades_answers_the_releases_ends():
    """Two fades in one play stand apart; an owner made after them, scaled and moved, leaves
    each member where the release does (play_ends_manim.json["apart_owner_edit_after"], the
    shape of ap chem's S12_Payoff, where the earlier rule's member shadows were stale)."""
    s, o, before = _play("apart_owner_edit_after")
    after = RECORD["apart_owner_edit_after"]["after"]
    for n in ("a", "b"):
        assert _close(getattr(o, n).get_center(), after[n]["center"]), (n, getattr(o, n).get_center())
        assert _close(getattr(o, n).width, after[n]["width"]), n


def test_objects_whose_state_is_not_known_still_play_and_the_scene_builds(pld_ir):
    """What makes a read refused never refuses a scene that does not read: animations of the
    objects a play of several left unknown are made, played and built."""
    s = Scene(fps=10)
    a, b, c = P.Square(), P.Circle(), P.Triangle()
    s.add(a, b)
    s.play(a.animate.shift(P.RIGHT), b.animate.next_to(a, P.UP))
    s.play(P.Create(a))
    s.play(P.Indicate(a))
    s.play(b.animate.shift(P.LEFT))
    s.play(P.ReplacementTransform(a, c))
    s.play(P.FadeOut(b), P.Rotate(c, P.PI / 4))
    r = pld_ir.build(s)
    assert r.returncode == 0, r.stderr


def test_a_varying_rate_is_never_forced_and_the_scene_builds_when_nothing_reads_it(pld_ir):
    """A rate function that reads a tracker gives an expression at its end, not a number:
    the play's end is unknown, the scene builds, and only a read after it is refused."""
    s = Scene(fps=10)
    k = P.ValueTracker(1.0)
    sq = P.Square()
    s.add(sq)
    s.play(sq.animate(rate_func=lambda t: t * k.get_value()).shift(P.RIGHT))
    r = pld_ir.build(s)
    assert r.returncode == 0, r.stderr
    s2 = Scene(fps=10)
    k2 = P.ValueTracker(1.0)
    sq2 = P.Square()
    s2.add(sq2)
    s2.play(sq2.animate(rate_func=lambda t: t * k2.get_value()).shift(P.RIGHT))
    with pytest.raises(DiagnosticError) as e:
        sq2.get_center()
    assert e.value.code == "PLAY_READ_UNKNOWN" and "never forced" in str(e.value)


def test_a_constant_expression_rate_ends_as_its_number():
    """A rate function that gives an expression of no free variable (a constant) at its end is
    that number: the identity rate written through an expression ends at 1, and the read answers."""
    from palladion import expr as X

    s = Scene(fps=10)
    sq = P.Square()
    s.add(sq)
    s.play(sq.animate(rate_func=lambda t: X.lift(t)).shift(P.RIGHT))
    assert _close(sq.get_center(), (1.0, 0.0, 0.0))


def test_a_refused_read_offers_live_only_where_live_serves_it():
    """A box or position read refused offers `.live`; a read of points does not (`.live`
    serves points only on a path no clip warps, trims or morphs), nor one that reads points
    along the path (`get_boundary_point`, `get_midpoint`), and states why."""
    s, o, _ = _play("create_reversed")
    with pytest.raises(DiagnosticError) as box:
        o.line.get_center()
    assert ".live.get_center(...)` reads where it is at each instant" in str(box.value)
    for read in (lambda: o.line.get_start(), lambda: o.line.get_boundary_point(P.UP), lambda: o.line.get_midpoint(),
                 lambda: o.line.get_start_and_end()):
        with pytest.raises(DiagnosticError) as points:
            read()
        said = str(points.value)
        assert ".live." not in said and "has no live form here" in said, said


_LIVE_ARGS = {"get_critical_point": (P.UP,), "get_edge_center": (P.UP,), "get_corner": (P.UR,), "get_coord": (0,),
              "length_over_dim": (0,)}
_LIVE_POINTS = {"get_center", "get_critical_point", "get_edge_center", "get_corner", "get_top", "get_bottom",
                "get_right", "get_left", "get_zenith", "get_nadir"}


@pytest.mark.parametrize("name", script_state.LIVE_READS)
def test_each_live_form_a_refusal_offers_builds(pld_ir, name):
    """Every `.live` read a refusal offers serves where the object is as the timeline plays:
    another object placed by it (`dot.move_to(sq.live.get_center())`) follows it, and builds."""
    s = Scene(fps=10, frame_clock="exact")
    sq, other = P.Square(), P.Dot()
    args = _LIVE_ARGS.get(name, ())
    v = getattr(sq.live, name)
    v = v(*args) if callable(v) else v
    other.move_to(v) if name in _LIVE_POINTS else other.set_x(v)
    s.add(sq, other)
    s.play(sq.animate(rate_func=lambda t: 0.5 * t).shift(P.RIGHT))
    with pytest.raises(DiagnosticError) as e:
        getattr(sq, name)(*args) if name not in plain_reads.PROPERTIES else getattr(sq, name)
    assert f".live.{script_state._read(name)}`" in str(e.value), str(e.value)
    r = pld_ir.build(s)
    assert r.returncode == 0, r.stderr


# -- the refusals of the classes a play of several animations leaves to the boundary-execution
# design (C3's ruling of 2026-12-17: classes 2, 3, 5 and 6 stay refused, each by its own name and
# fix line), and each fix as worded building and answering.

def _refusal(read) -> str:
    with pytest.raises(DiagnosticError) as e:
        read()
    assert e.value.code == "PLAY_READ_UNKNOWN", e.value.code
    return str(e.value)


def _end_frame(pld_ir, scene, name: str) -> int:
    r = pld_ir.build(scene, name)
    assert r.returncode == 0, r.stderr
    return max(end for _label, _start, end in pld_ir.spans(name))


def test_class_2_a_replacement_beside_others_is_refused_and_separate_plays_answer_later(pld_ir):
    """`s.play(ReplacementTransform(b, c), FadeIn(a))`, then a read of `a`: refused as a
    replacement beside others, naming separate plays and that the timing changes. The fix as
    worded answers, and the second animation then begins where the first ends: the scene is
    one play longer."""
    s = Scene(fps=10)
    a, b, c = P.Square().shift(P.LEFT), P.Circle(radius=0.5), P.Triangle().shift(2 * P.DOWN)
    s.add(a, b)
    s.play(P.ReplacementTransform(b, c), P.FadeIn(a))
    said = _refusal(a.get_center)
    assert "the ReplacementTransform is a replacement beside other animations" in said, said
    assert "separate s.play calls" in said and "changes the timing" in said, said
    together = _end_frame(pld_ir, s, "together")
    s2 = Scene(fps=10)
    a2, b2, c2 = P.Square().shift(P.LEFT), P.Circle(radius=0.5), P.Triangle().shift(2 * P.DOWN)
    s2.add(a2, b2)
    s2.play(P.ReplacementTransform(b2, c2))
    s2.play(P.FadeIn(a2))
    assert _close(a2.get_center(), (-1.0, 0.0, 0.0))
    assert _end_frame(pld_ir, s2, "apart") >= together + 9  # one more one-second play at 10 fps


def test_class_3_an_object_operand_is_refused_and_the_point_it_reads_answers(pld_ir):
    """`s.play(a.animate.next_to(b, UP), FadeIn(c))`, then a read of `a`: refused as an
    animation with an object operand, naming the point form. The point form as worded
    (`.next_to(b.get_top(), UP)`) stands apart, answers and builds."""
    s = Scene(fps=10)
    a, b, c = P.Square(), P.Circle(radius=0.5).shift(2 * P.RIGHT), P.Triangle().shift(2 * P.DOWN)
    s.add(a, b, c)
    s.play(a.animate.next_to(b, P.UP), P.FadeIn(c))
    said = _refusal(a.get_center)
    assert "is given an object, <Circle>" in said and "an animation with an object operand" in said, said
    assert "Or pass the point it reads, taken at this line" in said, said
    s2 = Scene(fps=10)
    a2, b2, c2 = P.Square(), P.Circle(radius=0.5).shift(2 * P.RIGHT), P.Triangle().shift(2 * P.DOWN)
    s2.add(a2, b2, c2)
    s2.play(a2.animate.next_to(b2.get_top(), P.UP), P.FadeIn(c2))
    assert _close(a2.get_center(), (2.0, 1.75, 0.0))
    r = pld_ir.build(s2)
    assert r.returncode == 0, r.stderr


def test_class_5_a_read_of_state_an_earlier_play_left_unknown_answers_once_that_end_is_known(pld_ir):
    """A move under a varying rate leaves `a` unknown; a group holding it then moved leaves
    `b` unknown too: refused, naming the earlier play. With the earlier play's end made known
    (its default rate), the same read answers and the scene builds."""
    s = Scene(fps=10)
    a, b = P.Square(), P.Circle(radius=0.5).shift(2 * P.RIGHT)
    s.add(a, b)
    s.play(a.animate(rate_func=lambda t: 0.5 * t).shift(P.RIGHT))
    s.play(P.VGroup(a, b).animate.shift(P.UP))
    said = _refusal(b.get_center)
    assert "holds an object an earlier play left unknown" in said and "and its end is not known here either" in said
    assert "make that play's end known" in said and "boundary-execution design" in said, said
    s2 = Scene(fps=10)
    a2, b2 = P.Square(), P.Circle(radius=0.5).shift(2 * P.RIGHT)
    s2.add(a2, b2)
    s2.play(a2.animate.shift(P.RIGHT))
    s2.play(P.VGroup(a2, b2).animate.shift(P.UP))
    assert _close(b2.get_center(), (2.0, 1.0, 0.0)) and _close(a2.get_center(), (1.0, 1.0, 0.0))
    r = pld_ir.build(s2)
    assert r.returncode == 0, r.stderr


def test_class_6_a_transform_from_copys_points_are_refused_and_its_box_answers(pld_ir):
    """After `TransformFromCopy(a, b)`, `b.points` and `b.copy()` are refused, naming the box
    reads; the box reads it names (get_center, width) answer where Manim leaves `b`, and the
    scene builds."""
    s = Scene(fps=10)
    a, b = P.Square(), P.Triangle().shift(2 * P.RIGHT)
    s.add(a, b)
    before, width = [float(x) for x in b.get_center()], float(b.width)
    s.play(P.TransformFromCopy(a, b))
    for read in (lambda: b.points, b.copy):
        said = _refusal(read)
        assert "This is a read of a TransformFromCopy's points" in said and "read those instead" in said, said
    assert _close(b.get_center(), before) and _close(float(b.width), width)
    r = pld_ir.build(s)
    assert r.returncode == 0, r.stderr
