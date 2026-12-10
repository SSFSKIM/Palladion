"""Manim's creation animations against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import pytest

from palladion import rate as R
from palladion.animation import (Create, DrawBorderThenFill, ShowIncreasingSubsets, ShowSubmobjectsOneByOne, SpiralIn,
                                 Write)
from palladion.geometry import Line, Square
from palladion.mobject import VGroup
from palladion.mobject.typeset import using_measure_provider
from palladion.timeline import AnimationGroup, Scene, Sequential, Wait

from . import golden

CASES = golden.load("v5_creation")
# The reveals that end with every member drawn: their rate function is not reversed.
DRAWN = ("Create", "DrawBorderThenFill", "Write")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    ev, keys = golden.compare(case, pld_ir, tmp_path)
    *_, cls, _subject, kwargs = case["steps"][-1]
    if cls not in DRAWN or kwargs.get("reverse_rate_function"):
        return
    # A finished reveal leaves the whole path: its range is exactly [0, 1] from the play's
    # end on, where the engine draws a node by its resource again (no cost left behind).
    for key in keys:
        if case["present"]["after"][keys.index(key)]:
            for frame in (1 + case["frames"], 2 + case["frames"]):
                assert ev.prop(key, "trim_start", frame) == [0.0] and ev.prop(key, "trim_end", frame) == [1.0]


def test_each_reveals_default_rate_function_ends_at_exactly_one() -> None:
    """What lets a finished reveal leave the range [0, 1] with no clean-up clip."""
    for f in (R.smooth, R.double_smooth, R.linear):
        assert f(1.0) == 1.0, f.__name__
    assert (Create(Square()).rate_func, DrawBorderThenFill(Square()).rate_func, Write(Square()).rate_func) == (
        R.smooth, R.double_smooth, R.linear)


def _strokes(n: int, first: int = 0) -> list:
    out = [Line([0.1 * i, 0, 0], [0.1 * i, 1, 0]) for i in range(first, first + n)]
    for i, m in enumerate(out, first):
        m.node.key = f"l{i}"
    return out


def _trim_end(p: float, i: int, n: int, lag: float) -> float:
    """A linear Write's trim end of member `i` of `n` at progress `p`: the outline drawn
    in the first half of the member's progress, whole in the second."""
    a = p * ((n - 1) * lag + 1) - i * lag
    return 1.0 if a >= 0.5 else 0.0 if a <= 0 else 2 * a


def _played(pld_ir, tmp_path, item, *, key: str) -> golden.Evaluated:
    item.key = key
    s = Scene(fps=30)
    s.timeline = Sequential(Wait(1 / 30), item, Wait(1 / 30))
    return golden.Evaluated(pld_ir, s, tmp_path)


def test_write_in_a_group_keeps_the_count_the_group_was_built_with(pld_ir, tmp_path) -> None:
    """The group fixes its windows from Write's run time when it is built; the lag the
    reveal draws with is the one counted then, held, though the family grows after."""
    g = VGroup(*_strokes(3))
    w = Write(g)
    group = AnimationGroup(w, Create(Square(side_length=0.5)))
    g.add(*_strokes(18, first=3))
    ev = _played(pld_ir, tmp_path, group, key="grp")
    assert ev.spans["grp"] == (1, 31)  # the window of 3 members: 1 s
    assert (w.run_time, w.lag_ratio) == (1, 0.2)
    for i, k in ((0, 1), (0, 2), (20, 25), (20, 26), (10, 13)):  # all 21 drawn, at the lag of 3: 0.2
        assert abs(ev.prop(f"l{i}", "trim_end", 1 + k)[0] - _trim_end(k / 30, i, 21, 0.2)) < 1e-12, (i, k)


def test_write_counts_members_added_after_its_line_where_the_compile_reads_it(pld_ir, tmp_path) -> None:
    g = VGroup(*_strokes(3))
    w = Write(g)
    g.add(*_strokes(18, first=3))
    ev = _played(pld_ir, tmp_path, w, key="w")
    assert ev.spans["w"] == (1, 61)  # 21 members: 2 s
    assert (w.run_time, w.lag_ratio) == (2, 4.0 / 21)
    for i, k in ((0, 2), (20, 52), (20, 55), (10, 30)):
        assert abs(ev.prop(f"l{i}", "trim_end", 1 + k)[0] - _trim_end(k / 60, i, 21, 4.0 / 21)) < 1e-12, (i, k)


def test_writes_defaults_are_counted_once_and_held_by_copies() -> None:
    g = VGroup(*_strokes(3))
    w = Write(g)
    assert (w.run_time, w.lag_ratio) == (1, 0.2)
    g.add(*_strokes(18, first=3))
    assert (w.run_time, w.lag_ratio) == (1, 0.2)
    assert (w.copy().run_time, w.copy().lag_ratio) == (1, 0.2)
    given = Write(g, run_time=0.5, lag_ratio=0.5)
    assert (given.run_time, given.lag_ratio) == (0.5, 0.5)


def test_show_submobjects_one_by_one_takes_a_list_as_manim_does() -> None:
    a, b = Square(), Square()
    anim = ShowSubmobjectsOneByOne([a, b])
    assert list(anim.mobject) == [a, b]


def test_spiral_in_refuses_a_shape_whose_points_python_does_not_hold() -> None:
    """Its turn is about each shape's centre of mass, the mean of its control points."""
    from palladion.core import Path
    from palladion.mobject import Group, Mobject

    wrapped = Mobject(Path([0, 1], [(0.0, 0.0), (1.0, 0.0)]))
    s = Scene(fps=30)
    s.timeline = Sequential(SpiralIn(Group(Square(), wrapped)))
    with pytest.raises(NotImplementedError, match="centre of mass"):
        s.to_wire()


@pytest.mark.parametrize("cls", [ShowIncreasingSubsets, ShowSubmobjectsOneByOne, SpiralIn])
@pytest.mark.parametrize("typeset", ["Text", "MathTex"])
def test_a_reveal_of_members_refuses_a_typeset_subject_before_reading_a_member(cls, typeset) -> None:
    """In Manim the members are its letters or glyphs, which are not members here yet; an
    equation is not made to declare them (it would, while the clips are written)."""
    import palladion
    from palladion.mobject.typeset import RecordedBoxes
    from palladion.tex.tests.conftest import FakeStructures

    provider = FakeStructures() if typeset == "MathTex" else RecordedBoxes(default=(0.0, -0.2, 1.0, 0.7))
    with using_measure_provider(provider):
        subject = getattr(palladion, typeset)("ab")
        s = Scene(fps=30)
        s.add(subject)
        s.timeline = Sequential(cls(subject))
        with pytest.raises(NotImplementedError, match="letters or glyphs"):
            s.to_wire()
        assert not getattr(subject, "glyphs_declared", False)


@pytest.mark.parametrize("cls", ["Create", "Uncreate", "DrawBorderThenFill", "Write", "ShowPassingFlash"])
@pytest.mark.parametrize("dashed", ["DashedLine", "DashedVMobject"])
def test_a_reveal_of_a_dashed_path_is_refused_naming_separate_dash_paths(cls, dashed) -> None:
    """Manim reveals a dashed shape dash after dash; here its dashes are one path's
    pattern, which the trim cuts along the whole path, gaps included (an open decision
    of the execution file)."""
    import palladion
    from palladion.geometry import Circle, DashedLine, DashedVMobject

    shape = DashedLine([-1.0, 0.0, 0.0], [1.0, 0.0, 0.0]) if dashed == "DashedLine" else DashedVMobject(Circle())
    s = Scene(fps=30)
    s.add(shape)
    s.timeline = Sequential(getattr(palladion, cls)(shape))
    with pytest.raises(NotImplementedError, match="a dashed path: Manim draws it dash after dash.*separate paths"):
        s.to_wire()


def _second_reveal(first, second_cls):
    sq = Square()
    s = Scene(fps=30)
    s.add(sq)
    s.timeline = Sequential(first(sq), second_cls(sq))
    return s


@pytest.mark.parametrize("second", [Create, Write, DrawBorderThenFill])
@pytest.mark.parametrize("first", ["Uncreate", "Create there and back"])
def test_a_reveal_of_a_path_left_partial_is_refused_naming_the_rewrite(first, second) -> None:
    """Manim reveals the part of the path as it stands when the reveal starts (a copy of
    it); here the reveal is of the whole path, so a range an earlier reveal left short of
    [0, 1] is refused."""
    from palladion.animation import Uncreate

    make = Uncreate if first == "Uncreate" else (lambda m: Create(m, rate_func=R.there_and_back))
    with pytest.raises(NotImplementedError, match="whose visible range is not all of it.*left by an animation before "
                                                  "it.*Reveal a fresh path, or a copy"):
        _second_reveal(make, second).to_wire()


def test_a_reveal_beside_another_of_the_same_path_is_refused() -> None:
    sq = Square()
    s = Scene(fps=30)
    s.timeline = Sequential(AnimationGroup(Create(sq), Write(sq, run_time=1)))
    with pytest.raises(NotImplementedError, match="changes its trim_end beside it"):
        s.to_wire()


@pytest.mark.parametrize("first", [Create, Write, DrawBorderThenFill])
@pytest.mark.parametrize("second", ["Uncreate", "Create"])
def test_a_reveal_after_one_that_ends_whole_builds(first, second) -> None:
    """The control of the refusal above: a reveal that ends whole leaves trim_end 1 as a
    number the compile folds (Write's and DrawBorderThenFill's included), so a reveal
    after it builds."""
    import palladion

    _second_reveal(first, getattr(palladion, second)).to_wire()


def test_a_reveal_keeps_a_start_the_author_set() -> None:
    """A forward reveal moves the end of the range and leaves an authored start where it
    is: nothing before the reveal wrote it, so it is not refused."""
    sq = Square()
    sq.node.trim_start = 0.25
    s = Scene(fps=30)
    s.timeline = Sequential(Create(sq), Write(sq))
    s.to_wire()


def test_a_range_that_reaches_past_the_path_covers_it() -> None:
    """A lagged Create whose rate function overshoots leaves the first member's trim_end
    at 2, which draws the whole path (Manim's `pointwise_become_partial` and the trim
    alike): a later reveal of it builds."""
    from palladion.animation import Uncreate

    a, b = Square(), Square().shift([2.0, 0.0, 0.0])
    g = VGroup(a, b)
    s = Scene(fps=30)
    s.timeline = Sequential(Create(g, rate_func=lambda t: t), Uncreate(a))
    s.to_wire()


def test_reveals_of_different_paths_side_by_side_build() -> None:
    """The control of the refusal beside: two reveals in parallel, each of its own path."""
    s = Scene(fps=30)
    s.timeline = Sequential(AnimationGroup(Create(Square()), Write(Square())))
    s.to_wire()


def test_a_dashed_shape_fades_in_and_a_plain_line_is_created() -> None:
    """The controls of the dashed refusal: a fade of the dashed shape, a reveal of an
    undashed line."""
    from palladion.animation import FadeIn
    from palladion.geometry import DashedLine

    s = Scene(fps=30)
    s.timeline = Sequential(FadeIn(DashedLine([-1.0, 0.0, 0.0], [1.0, 0.0, 0.0])),
                            Create(Line([-1.0, 1.0, 0.0], [1.0, 1.0, 0.0])))
    s.to_wire()


# -- Manim's base keywords (`_base.py`) ------------------------------------------------------------
def test_suspend_mobject_updating_decides_whether_a_followed_property_is_frozen() -> None:
    from palladion.ir import schema_fb as fb
    from palladion.timeline.tests.test_suspension import pair, releases

    for suspend, frozen in ((True, [True]), (False, [])):
        a, b = pair()  # `a` follows `b`
        s = Scene(fps=30)
        s.add(a, b)
        s.timeline = Sequential(Create(a, introducer=False, suspend_mobject_updating=suspend))
        assert releases(s, a, fb.PropertyId.Translation) == frozen


def test_remover_takes_the_subject_off_screen_at_its_end(pld_ir, tmp_path) -> None:
    sq = Square(side_length=0.5)
    sq.node.key = "sq"
    ev = _played(pld_ir, tmp_path, SpiralIn(VGroup(sq), run_time=0.5, remover=True), key="s")
    assert ev.visible("sq", 15) and not ev.visible("sq", 16)


def test_name_is_kept_and_draws_nothing() -> None:
    assert Write(Square(), name="hello").name == "hello" and Create(Square()).name is None


def _thick_squares(n: int) -> list:
    out = [Square(stroke_width=40).shift([2.0 * i, 0.0, 0.0]) for i in range(n)]
    for i, m in enumerate(out):
        m.node.key = f"s{i}"
    return out


def _trim_end_at(scene, key: str, p: float) -> float:
    from palladion.ir import schema_fb as fb
    from palladion.timeline.tests.wiremodel import Model

    m = Model(scene.to_wire())
    [clip] = m.clips(m.node(key), fb.PropertyId.TrimEnd)
    return m.clip_value(clip, p, (0.0,))[0]


def _created(subject, **kwargs) -> Scene:
    s = Scene(fps=30)
    s.timeline = Sequential(Create(subject, **kwargs), Wait(0.5))
    return s


def test_a_lagged_reveals_last_square_ends_short_as_manims_and_is_written_whole() -> None:
    """`Create` of three squares, `lag_ratio=0.2`, linear: the last square's progress at
    the play's end is Manim's 1.4 - 0.4, a roundoff short of 1. Manim's camera closes a
    subpath whose ends are within `consider_points_equals_2d` of each other, so it draws
    the square's seam joined; the trim, written as is, would leave it open (two caps).
    Where Manim would close the partial path at the end a member holds, that end is
    written whole."""
    assert 1.0 * 1.4 - 2 * 0.2 != 1.0  # the roundoff, Manim's too
    s = _created(VGroup(*_thick_squares(3)), lag_ratio=0.2, rate_func=R.linear)
    assert [_trim_end_at(s, f"s{i}", 1.0) for i in range(3)] == [1.0, 1.0, 1.0]


def test_a_floored_lagged_reveal_keeps_manims_0_for_the_last_member() -> None:
    """Under `np.floor` the last member's progress at the play's end is Manim's
    floor(0.9999999999999999) = 0: nothing of it is drawn, as in Manim."""
    import numpy as np

    s = _created(VGroup(*_thick_squares(3)), lag_ratio=0.2, rate_func=np.floor)
    assert [_trim_end_at(s, f"s{i}", 1.0) for i in range(3)] == [1.0, 1.0, 0.0]


def test_a_trim_near_0_inside_the_play_stays_as_computed() -> None:
    """Only a closed path Manim would close is written whole: `Create` of an open line
    1e13 long under `p ** 43` has trim_end 2**-43 halfway (about 1.14 units drawn, Manim's
    `pointwise_become_partial`), which stays 2**-43."""
    line = Line([0.0, 0.0, 0.0], [1e13, 0.0, 0.0])
    line.node.key = "l"
    s = _created(line, rate_func=lambda p: p ** 43)
    assert _trim_end_at(s, "l", 0.5) == 2.0 ** -43 and _trim_end_at(s, "l", 1.0) == 1.0


@pytest.mark.parametrize("short,whole", [(1e-7, True), (1e-4, False)])
def test_a_closed_path_is_written_whole_only_within_manims_tolerance(short, whole) -> None:
    """A square of side 2 created to `1 - short` of its outline: its end lies 8·short from
    its start. Within Manim's tolerance (1e-6 plus 1e-5 of the coordinate) Manim closes
    it and the end it holds is written whole; farther, it stays open, as computed. Inside
    the play the end is as computed either way."""
    sq = Square(side_length=2.0)
    sq.node.key = "q"
    s = _created(sq, rate_func=lambda p: p * (1 - short))
    assert _trim_end_at(s, "q", 1.0) == (1.0 if whole else 1 - short)
    assert _trim_end_at(s, "q", 0.5) == 0.5 * (1 - short)


def _looping_cubic():
    from palladion.mobject import VMobject

    path = VMobject().start_new_path([0.0, 0.0, 0.0])
    path.add_cubic_bezier_curve_to([2 / 3, 0.0, 0.0], [4 / 3, 0.0, 0.0], [2.0, 0.0, 0.0])
    path.add_cubic_bezier_curve_to([0.0, 0.0, 0.0], [-2 / 3, 0.0, 0.0], [0.0, 0.0, 0.0])
    path.node.key = "p"
    return path


def test_only_the_held_end_is_written_whole_never_a_frame_inside_the_play() -> None:
    """A line from (0, 0) to (2, 0), then a cubic back to the start through x controls 0
    and -2/3 (on y = 0): Manim closes the partial path at b = 0.75 (its end at x = 0),
    opens it again at 0.8 (the end at x = -0.16, the excursion to -0.25 not yet drawn),
    and closes it only at 1. Every frame inside the play is written as computed."""
    s = _created(_looping_cubic(), rate_func=R.linear)
    assert [_trim_end_at(s, "p", k / 30) for k in (22.5, 24, 30)] == [0.75, 0.8, 1.0]


@pytest.mark.parametrize("scaled", [False, True])
def test_a_path_scaled_before_the_reveal_keeps_the_end_as_computed(scaled) -> None:
    """A square of side 1e-5 created to 0.98: unscaled, its end lies 8e-7 from its start
    and Manim closes it, so the held end is written whole; scaled 100000 times by an
    animation before the reveal, Manim's path has a 0.08 gap and stays open, and the end
    is written as computed (nothing scaled, reshaped or moved before or during the play
    is written whole)."""
    sq = Square(side_length=1e-5)
    sq.node.key = "q"
    s = Scene(fps=30)
    create = Create(sq, rate_func=lambda p: 0.98 * p)
    s.timeline = Sequential(*([sq.animate.scale(1e5)] if scaled else []), create, Wait(0.5))
    assert _trim_end_at(s, "q", 1.0) == (0.98 if scaled else 1.0)
    assert _trim_end_at(s, "q", 0.5) == 0.49


@pytest.mark.parametrize("how", ["Create", "reversed Create", "Uncreate kept"])
def test_a_path_held_empty_stays_empty(how) -> None:
    """Under `there_and_back` a reveal of a line ends at 0: Manim's partial path is one
    point, which its camera "closes" and which draws nothing. The range [0, 1] would draw
    the whole line, so the end stays as computed, 0 (the rest of the path, [0, 1], is
    not within Manim's tolerance of its start)."""
    from palladion.animation import Uncreate

    line = Line([0.0, 0.0, 0.0], [2.0, 0.0, 0.0])
    line.node.key = "l"
    s = Scene(fps=30)
    play = {"Create": lambda: Create(line, rate_func=R.there_and_back),
            "reversed Create": lambda: Create(line, rate_func=R.there_and_back, reverse_rate_function=True),
            "Uncreate kept": lambda: Uncreate(line, rate_func=R.there_and_back, remover=False)}[how]()
    s.add(line)
    s.timeline = Sequential(play, Wait(0.5))
    held = _trim_end_at(s, "l", 1.0)
    assert held != 1.0 and abs(held) < 1e-12


def test_a_looping_cubic_held_where_manim_closes_it_keeps_its_end() -> None:
    """The looping cubic above revealed to 0.75 of it: Manim closes the partial path
    there (its end is the start), but the excursion to x = -0.25 is not drawn; [0, 1]
    would draw it, so the held end stays 0.75."""
    s = _created(_looping_cubic(), rate_func=lambda p: 0.75 * p)
    assert _trim_end_at(s, "p", 1.0) == 0.75


@pytest.mark.parametrize("before", ["FadeToColor", "FadeIn"])
def test_a_change_of_paint_before_a_lagged_reveal_leaves_the_held_end_whole(before) -> None:
    """A colour or a fade before the reveal changes no point of the paths: the last
    square still ends whole, as Manim's camera draws it."""
    from palladion import RED, FadeIn, FadeToColor

    g = VGroup(*_thick_squares(3))
    s = Scene(fps=30)
    s.add(g)
    first = FadeToColor(g, RED) if before == "FadeToColor" else FadeIn(g)
    s.timeline = Sequential(first, Create(g, lag_ratio=0.2, rate_func=R.linear), Wait(0.5))
    assert [_trim_end_at(s, f"s{i}", 1.0) for i in range(3)] == [1.0, 1.0, 1.0]


def test_a_lagged_reveal_holds_whole_and_draws_manims_frames(pld_ir, tmp_path) -> None:
    """The evaluated package of the first reveal above: each square's trim end is Manim's
    `clip(p (1 + 2 lag) - i lag, 0, 1)` at every frame of the play (the last square's
    final frame written whole, which Manim's camera closes), and exactly 1 in the hold."""
    ev = _played(pld_ir, tmp_path, Create(VGroup(*_thick_squares(3)), lag_ratio=0.2, rate_func=R.linear), key="c")
    assert ev.spans["c"] == (1, 31)
    for i in range(3):
        for k in range(31):
            want = min(max(k / 30 * 1.4 - i * 0.2, 0.0), 1.0)
            assert abs(ev.prop(f"s{i}", "trim_end", 1 + k)[0] - want) < 1e-12, (i, k)
        assert ev.prop(f"s{i}", "trim_end", 32) == [1.0], i
