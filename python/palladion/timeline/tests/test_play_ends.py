"""The play form's proved list (C3 V3, `timeline/script_state.py`): a plain read after a play
answers Manim's end state where the play's leaves are on the list, and is refused by name
(`PLAY_READ_UNKNOWN`) where they are not, each case against the pinned release's own end
state (`play_ends_manim.json`, written by `play_ends_manim.py` under CE 0.20.1).

A case that answers: every object's reads after the plays are the release's, as a change
from where it stood before them (the base the two libraries draw may differ in the last
digits of a curve's box, never in a change a play makes). A case that refuses: each named
object's read is refused, the release's own value there differs from the base (a read of
the base would be wrong), and every other object answers as above."""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.timeline import Scene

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


def _reads(m, name: str) -> dict:
    d = {"center": [float(x) for x in m.get_center()], "width": float(m.width), "height": float(m.height),
         "fill_opacity": float(m.get_fill_opacity()), "stroke_opacity": float(m.get_stroke_opacity()),
         "stroke_color": m.get_stroke_color().to_hex().lower()}
    if name in OPEN:
        d["start"], d["end"] = [float(x) for x in m.get_start()], [float(x) for x in m.get_end()]
    return d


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
    "stale_operand": lambda s, o: [[o.a.animate.shift(T.RIGHT)],
                                   [o.a.animate(rate_func=lambda t: 0.5 * t).shift(T.RIGHT)],
                                   [o.b.animate.move_to(o.a)]],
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
}

# Where the list refuses, by case: the objects whose read is refused (the release's value
# there is not the base's). Every other case answers.
REFUSED = {
    "show_increasing_subsets": ("a", "b"),  # its members' opacity is set to 1, the unfilled ones' fill too
    "fade_in_there_and_back": ("a",),  # left at its faded start: shifted down, opacity 0
    "fade_in_reversed": ("a",),
    "fade_out_reversed": ("a",),  # its clean-up's progress 0 is the faded end, reversed
    "create_reversed": ("line",),  # an empty range: none of its path drawn
    "create_there_and_back": ("line",),
    "stale_operand": ("a", "b"),  # a ends partway; b reads a's state at the line, not known here
    "move_along_moving_path": ("dot",),  # the path is read as the play ends, moved
    "succession_replacement": ("a",),  # a member of a Succession reads c after c moved
    # a lagged group begins every member at its start: the fade's copy is the faded dot at the
    # path's start, where the release leaves it (a Succession's fade begins after the move)
    "lagged_group_fade_after_move": ("dot",),
}
# `.animate` chains on one subject in one play: the read answers Manim's end (the play's last
# chain decides, whichever finishes first), and the compile refuses it where the build draws
# both changes instead (PLAY_COWRITE_COMPOSED: the last does not cover the earlier, or its
# window does not hold the earlier's). "two_writers" and "two_paint_writers" are covered (the
# last writes every key the first does, over its whole window): answered above.
COMPOSED = {"two_writers_last_finishes_first": "a", "two_paint_writers_keys_differ": "f"}
# Refused where the base is right but a replay of the edit is not: the release leaves `a`
# where it began, the edit undone by a fade of it finishing after it, or by a ChangeSpeed's
# remap ending at 0.
UNDONE = {"race_edit_then_fade": ("a",), "speed_animate": ("a",)}


def _play(case: str):
    s = Scene(fps=10)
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


def _answers_as_the_release(case: str, name: str, before: dict, after: dict) -> None:
    ce = RECORD[case]
    ce_before, ce_after = ce["before"][name], ce["after"][name]
    for key, value in after.items():
        if key == "stroke_color":
            want = before[key] if ce_after[key] == ce_before[key] else ce_after[key]
            assert value == want, (case, name, key, value, want)
        else:
            want = np.asarray(before[key], float) + np.asarray(ce_after[key], float) - np.asarray(ce_before[key], float)
            assert _close(value, want), (case, name, key, value, list(np.asarray(want)))


def _base_is_wrong(case: str, name: str) -> bool:
    ce = RECORD[case]
    b, a = ce["before"][name], ce["after"][name]
    return any(b[k] != a[k] if k == "stroke_color" else not _close(a[k], b[k]) for k in b)


def test_the_cases_are_the_records():
    assert sorted(CASES) == sorted(RECORD)


@pytest.mark.parametrize("case", sorted(set(CASES) - set(REFUSED) - set(UNDONE) - set(COMPOSED)))
def test_a_read_after_a_proved_play_answers_the_releases_end_state(case):
    """Each entry of the proved list against the release: the objects its play touches
    stand where Manim's play leaves them; the rest stand where they stood."""
    s, o, before = _play(case)
    for n in NAMES:
        _answers_as_the_release(case, n, before[n], _reads(getattr(o, n), n))
    s.to_wire()


@pytest.mark.parametrize("case", sorted(REFUSED))
def test_a_read_after_a_play_off_the_list_is_refused_where_the_base_is_wrong(case):
    """Off the list (a class or shape not proved, an unknown operand, an operand moved in the
    same play after it began, two writers): the read is refused by name, and the release's
    own end state shows a read of the base would be wrong; the other objects answer."""
    s, o, before = _play(case)
    for n in NAMES:
        if n in REFUSED[case]:
            with pytest.raises(DiagnosticError) as e:
                getattr(o, n).get_center()
            assert e.value.code == "PLAY_READ_UNKNOWN", str(e.value)
            assert _base_is_wrong(case, n), (case, n)
        else:
            _answers_as_the_release(case, n, before[n], _reads(getattr(o, n), n))


@pytest.mark.parametrize("case", sorted(COMPOSED))
def test_a_chain_overwritten_in_its_play_reads_as_the_release_and_is_refused_where_the_build_composes(case):
    """Two `.animate` chains on one subject in one play: Manim interpolates both every frame
    in the play's order, a finished one held at its end, so the last listed decides even where
    it finishes first; the read answers that. Where the build draws both changes (they write
    different keys, or the last's window does not hold the earlier's), the compile refuses the
    read by name: it matches neither the frames nor what later plays move."""
    s, o, before = _play(case)
    n = COMPOSED[case]
    _answers_as_the_release(case, n, before[n], _reads(getattr(o, n), n))
    assert _base_is_wrong(case, n)
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert e.value.code == "PLAY_READ_UNKNOWN" and "PLAY_COWRITE_COMPOSED" in said and "get_center" in said, said


def test_the_last_chain_decides_where_it_finishes_first():
    """The release's list order, not its finish order: the chain listed last, half as long,
    leaves the subject at its own target (up, red), not the longer chain's (right)."""
    ce = RECORD["two_writers_last_finishes_first"]
    moved = np.asarray(ce["after"]["a"]["center"]) - np.asarray(ce["before"]["a"]["center"])
    assert _close(moved, (0.0, 1.0, 0.0)) and ce["after"]["a"]["stroke_color"] != ce["before"]["a"]["stroke_color"]


def test_an_operand_reads_as_the_play_began_in_either_order_of_a_parallel_group():
    """`c.animate.move_to(a)` beside a group that moves `a`: Manim builds c's target at the
    script's line, so c ends where a stood, whichever comes first in the play."""
    for case in ("parallel_operand", "parallel_operand_after"):
        s, o, before = _play(case)
        assert _close(o.c.get_center(), before["a"]["center"]), case
        assert _close(RECORD[case]["after"]["c"]["center"], RECORD[case]["before"]["a"]["center"]), case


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


def test_a_refused_read_offers_live_only_where_live_serves_it():
    """A box or position read refused offers `.live`; a read of points does not (`.live`
    serves points only on a path no clip warps, trims or morphs), and states why."""
    s, o, _ = _play("create_reversed")
    with pytest.raises(DiagnosticError) as box:
        o.line.get_center()
    assert ".live.get_center(...)` reads where it is at each instant" in str(box.value)
    with pytest.raises(DiagnosticError) as points:
        o.line.get_start()
    said = str(points.value)
    assert ".live" not in said.split("has no live form here")[0] and "has no live form here" in said, said


@pytest.mark.parametrize("case", sorted(UNDONE))
def test_an_edit_the_release_undoes_is_refused_where_its_replay_would_answer_the_edit(case):
    """`play(a.animate.shift(RIGHT), FadeIn(a))`: Manim finishes the fade last, at its own
    start copy; `ChangeSpeed(a.animate.shift(RIGHT), ...)`: the release's remap can end at 0.
    Either way `a` ends where it began, not shifted: the read is refused (the edit's replay
    would answer shifted). The fade finishing first leaves the shift (answered above)."""
    s, o, before = _play(case)
    for n in UNDONE[case]:
        with pytest.raises(DiagnosticError) as e:
            getattr(o, n).get_center()
        assert e.value.code == "PLAY_READ_UNKNOWN"
        ce = RECORD[case]
        assert _close(ce["after"][n]["center"], ce["before"][n]["center"])
        assert not _close(ce["after"][n]["center"], np.asarray(ce["before"][n]["center"]) + (1.0, 0.0, 0.0))
