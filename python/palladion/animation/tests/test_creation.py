"""Manim's creation animations against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import re

import numpy as np
import pytest

from palladion import rate as R
from palladion.animation import (Create, DrawBorderThenFill, ShowIncreasingSubsets, ShowSubmobjectsOneByOne, SpiralIn,
                                 Uncreate, Write)
from palladion.geometry import Arrow, Line, Square
from palladion.mobject import VGroup
from palladion.mobject.typeset import using_measure_provider
from palladion.timeline import AnimationGroup, Scene, Sequential, Wait

from . import golden

CASES = golden.load("v5_creation")
# The reveals that end with every member drawn: their rate function is not reversed.
DRAWN = ("Create", "DrawBorderThenFill", "Write")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    *_, cls, _subject, kwargs = case["steps"][-1]
    ev, keys = golden.compare(case, pld_ir, tmp_path, steps=golden.filled(case) if cls.startswith("Show") else None)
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


def test_an_arrow_shown_one_by_one_keeps_its_tip_which_it_draws_too(pld_ir, tmp_path) -> None:
    """Manim goes over an arrow as the arrow, with its tip, and then the tip alone."""
    arrow = Arrow(key="arrow")
    arrow.tip.node.key = "tip"
    s = Scene(fps=10)
    s.add(arrow)
    s.play(ShowSubmobjectsOneByOne(arrow))
    e = golden.Evaluated(pld_ir, s, tmp_path)
    shown = [(e.prop("arrow", "stroke_opacity", f)[0], e.prop("tip", "fill_opacity", f)[0]) for f in range(1, 11)]
    assert shown == [(1., 1.)] * 5 + [(0., 1.)] * 5


def test_of_two_reveals_that_start_together_the_one_written_later_shows(pld_ir, tmp_path) -> None:
    def shown(*reveals):
        sq = Square(key="sq")
        s = Scene(fps=30)
        s.timeline = Sequential(AnimationGroup(*(make(sq) for make in reveals)))
        e = golden.Evaluated(pld_ir, s, tmp_path)
        return [e.prop("sq", "trim_end", f) for f in range(len(e.frames))]

    def write(x):
        return Write(x, run_time=1)

    assert shown(Create, write) == shown(write) and shown(write, Create) == shown(Create) != shown(write)


@pytest.mark.parametrize("first", [Create, Write, DrawBorderThenFill])
@pytest.mark.parametrize("second", ["Uncreate", "Create"])
def test_a_reveal_after_one_that_ends_whole_builds(first, second) -> None:
    """The control of the refusal above: a reveal that ends whole leaves trim_end 1 as a
    number the compile folds (Write's and DrawBorderThenFill's included), so a reveal
    after it builds."""
    import palladion

    _second_reveal(first, getattr(palladion, second)).to_wire()


def test_what_a_path_shows_goes_by_the_order_of_time_and_not_of_writing() -> None:
    """The play names what leaves before what comes: the path is away after it, whatever stands last in the line."""
    sq = Square()
    s = Scene(fps=10)
    whole = Create(sq, run_time=.5)
    s.play(Uncreate(sq, run_time=.5).at(whole.end), whole)
    s.play(Create(sq))
    with pytest.raises(NotImplementedError, match="its trim_end when it starts is 0, left by an animation before it"):
        s.to_wire()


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


@pytest.mark.parametrize("lag", [0.2, None], ids=["lag 0.2", "the default lag"])
def test_a_lagged_reveal_that_ends_a_roundoff_short_of_whole_covers_the_path(lag) -> None:
    """Under `lag_ratio=0.2` the last of three members' progress at the end is Manim's
    `p · full - index · lag`, 0.9999999999999999 in floating point: its trim_end covers
    the path to within roundoff, so the `Uncreate` after it builds. The default lag (1)
    is the control."""
    from palladion.animation import Uncreate

    g = VGroup(Square(), Square(), Square())
    kw = {} if lag is None else {"lag_ratio": lag}
    s = Scene(fps=30)
    s.timeline = Sequential(Create(g, rate_func=R.linear, **kw), Uncreate(g))
    s.to_wire()


def _manims_sub_alpha(rate, p, index, count, lag, reverse=False) -> float:
    """Manim's `Animation.get_sub_alpha`, operation for operation."""
    full = (count - 1) * lag + 1
    value = p * full
    lower = index * lag
    return rate(1 - (value - lower)) if reverse else rate(value - lower)


@pytest.mark.parametrize(("rate", "count", "lag"), [
    (R.smooth, 3, -1.0),  # a negative lag: Manim's first member is at 0 halfway, not whole
    (R.smooth, 2, -1.0),  # full length 0: no division
    (np.floor, 3, 0.2),  # the last member's 0.9999999999999999 floors to 0, as Manim's
    (lambda t: t, 3, 0.2),
    (R.linear, 4, 0.5),
], ids=["negative lag", "full length zero", "floor at the roundoff", "unclipped", "linear"])
@pytest.mark.parametrize("reverse", [False, True], ids=["forward", "reversed"])
def test_each_members_progress_is_manims_sub_alpha(rate, count, lag, reverse) -> None:
    anim = Create(VGroup(*[Square() for _ in range(count)]), lag_ratio=lag, rate_func=rate,
                  reverse_rate_function=reverse)
    for p in np.linspace(0.0, 1.0, 11):
        for i in range(count):
            assert anim.alpha(float(p), i, count) == _manims_sub_alpha(rate, float(p), i, count, lag, reverse)
    if rate is np.floor and not reverse:
        assert anim.alpha(1.0, count - 1, count) == 0.0  # Manim leaves the last square undrawn


def test_a_reveal_with_a_negative_lag_builds() -> None:
    """`Create(VGroup(Square(), Square()), lag_ratio=-1)`: Manim's full length is 0, which
    divides nothing."""
    s = Scene(fps=30)
    s.timeline = Sequential(Create(VGroup(Square(), Square()), lag_ratio=-1))
    s.to_wire()


def test_reveals_of_different_paths_side_by_side_build() -> None:
    """The control of the refusal beside: two reveals in parallel, each of its own path."""
    s = Scene(fps=30)
    s.timeline = Sequential(AnimationGroup(Create(Square()), Write(Square())))
    s.to_wire()


def test_a_dashed_shape_fades_in_and_a_plain_line_is_created() -> None:
    """The controls the refusals of a dashed shape's other reveals name (`test_creation_dashed.py`):
    a fade of the dashed shape, a reveal of an undashed line."""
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


# -- a traced plot's reveal and a warp (C3 V7): its trim is a position on its parameter range,
# which the engine does not yet keep through a warp (PLOT_TRIM_UNDER_WARP).

def _plot_wire(*steps, samples=None):
    """The wire of a plot of x^2 put through `steps` in sequence (each made from the plot)."""
    from palladion.plot import Axes

    ax = Axes()
    g = ax.plot(lambda x: x * x, x_range=(-2, 2), samples=samples)
    s = Scene(fps=30)
    s.add(g)
    s.timeline = Sequential(*(step(g) for step in steps))
    return s.to_wire()


SHEAR = [[1.0, 0.5], [0.0, 1.0]]


def test_a_reveal_of_a_traced_plot_after_or_beside_a_warp_is_refused_with_the_remedy() -> None:
    from palladion.animation import ApplyMatrix, ShowPassingFlash, Uncreate
    from palladion.animation.creation import _PLOT_WARP_REMEDY

    remedy = (r"a plot is revealed by its parameter range, which this build does not yet keep through a warp; warp "
              r"and reveal a path made of the plot's points instead, whose curves are Manim's: "
              + re.escape(_PLOT_WARP_REMEDY) + "$")
    for reveal in (lambda g: Uncreate(g, rate_func=R.linear), lambda g: ShowPassingFlash(g, time_width=0.4),
                   lambda g: Create(g)):
        with pytest.raises(NotImplementedError, match=r"after ApplyMatrix: " + remedy):
            _plot_wire(lambda g: ApplyMatrix(SHEAR, g), reveal)
    with pytest.raises(NotImplementedError, match=r"beside ApplyMatrix: " + remedy):
        from palladion.plot import Axes

        ax = Axes()
        g = ax.plot(lambda x: x * x, x_range=(-2, 2))
        s = Scene(fps=30)
        s.add(g)
        s.timeline = AnimationGroup(ApplyMatrix(SHEAR, g), Create(g))
        s.to_wire()


def test_a_warp_after_a_reveal_is_refused_only_where_it_starts_on_a_part() -> None:
    """Create then ApplyMatrix builds: the plot is whole when the warp starts. A Create held at
    half by its rate, or an Uncreate, leaves a part: refused."""
    from palladion.animation import ApplyMatrix, Uncreate

    _plot_wire(lambda g: Create(g), lambda g: ApplyMatrix(SHEAR, g))
    for reveal in (lambda g: Create(g, rate_func=lambda t: 0.5 * t), lambda g: Uncreate(g)):
        with pytest.raises(NotImplementedError, match=r"ApplyMatrix after it, which starts while the plot is partly "
                                                      r"revealed"):
            _plot_wire(reveal, lambda g: ApplyMatrix(SHEAR, g))


def test_a_sampled_plot_under_a_warp_is_not_this_checks() -> None:
    """A sampled plot's trim counts its segments, which a warp keeps one for one."""
    from palladion.animation import ApplyMatrix, Uncreate

    _plot_wire(lambda g: ApplyMatrix(SHEAR, g), lambda g: Uncreate(g), samples=40)


def _warp_cases():
    """The three cases the warp check refuses, each a timeline made from its subject: a reveal
    after a warp, one beside it, and a warp that starts on a part the reveal left."""
    from palladion.animation import ApplyMatrix, Uncreate

    return {"after": lambda g: Sequential(ApplyMatrix(SHEAR, g, run_time=1), Uncreate(g, rate_func=R.linear,
                                                                                    run_time=1)),
            "beside": lambda g: AnimationGroup(ApplyMatrix(SHEAR, g, run_time=1), Create(g, run_time=1)),
            "beside, reveal listed first": lambda g: AnimationGroup(Create(g, run_time=1),
                                                                    ApplyMatrix(SHEAR, g, run_time=1)),
            "on a part": lambda g: Sequential(Create(g, rate_func=lambda t: 0.5 * t, run_time=1),
                                              ApplyMatrix(SHEAR, g, run_time=1))}


def _without_curves_of_no_length(points: np.ndarray) -> np.ndarray:
    """`points` less the curves of no length at their end: where a part ends on a curve's boundary,
    Manim's `pointwise_become_partial` writes one there or the last curve nearly whole, as the
    proportion's rounding falls, and the engine's cut likewise."""
    while len(points) > 4 and np.ptp(points[-4:], axis=0).max() < 1e-12:
        points = points[:-4]
    return points


def _remedy_evaluated(case: str, pld_ir, tmp_path):
    """The refused scene of the plot, refused with the remedy; then the path the remedy makes (the
    call evaluated from the message's own text, `plot` the plot) on the same timeline, evaluated."""
    from palladion.animation.creation import _PLOT_WARP_REMEDY
    from palladion.mobject import VMobject
    from palladion.plot import Axes

    make = _warp_cases()[case]
    plot = Axes().plot(lambda x: x * x, x_range=(-2, 2))
    s = Scene(fps=30)
    s.add(plot)
    s.timeline = make(plot)
    with pytest.raises(NotImplementedError, match=re.escape(_PLOT_WARP_REMEDY)):
        s.to_wire()
    path = eval(_PLOT_WARP_REMEDY, {"VMobject": VMobject, "plot": plot})  # noqa: S307 (the message's own text)
    path.node.key = "path"
    s = Scene(fps=30)
    s.add(path)
    s.timeline = make(path)
    return plot, golden.Evaluated(pld_ir, s, tmp_path)


@pytest.mark.parametrize("case", ["after", "on a part"])
def test_the_remedy_as_the_refusal_types_it_draws_the_releases_run_at_every_frame(case, pld_ir, tmp_path) -> None:
    """Golden `v7_remedy`: the pinned release's run of the refused scene as written, on the plot
    itself, at every frame (a warp, then `Uncreate`; `Create` held at half, then a warp). The path
    the remedy makes draws the same points at every frame, to float64 arithmetic: a bound of 2^10
    ulps of the rows' largest coordinate. At `Uncreate`'s end the release takes the plot off, and
    the engine draws nothing."""
    rows = [golden.decode(v) for v in next(c for c in golden.load("v7_remedy") if c["name"] == case)["frames"]]
    _, ev = _remedy_evaluated(case, pld_ir, tmp_path)
    assert len(ev.frames) == len(rows)
    bound = 2.0 ** 10 * np.finfo(float).eps * max(float(np.abs(r).max()) for r in rows)
    for frame, want in enumerate(rows):
        if not ev.visible("path", frame):
            assert (case, frame) == ("after", len(rows) - 1), frame  # Uncreate's end, its remover
            continue
        got, want = _without_curves_of_no_length(ev.points("path", frame)[:, :2]), _without_curves_of_no_length(want)
        assert got.shape == want.shape, (case, frame)
        np.testing.assert_allclose(got, want, rtol=0, atol=bound, err_msg=f"{case}, frame {frame}")


@pytest.mark.parametrize("case", ["beside", "beside, reveal listed first"])
def test_the_remedy_beside_a_warp_builds_quietly_and_composes_in_either_order(case, pld_ir, tmp_path) -> None:
    """The case beside: the path the remedy makes builds without a warning, and the warp and the
    reveal of one play compose, each its own channel, whichever is listed first: halfway, the
    first half of the curves under half the shear; at the end, the whole curve sheared."""
    import warnings

    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        plot, ev = _remedy_evaluated(case, pld_ir, tmp_path)
    assert not got, [str(w.message) for w in got]
    n = len(plot.points) // 4
    for frame, k, shear in ((15, n // 2, 0.25), (len(ev.frames) - 1, n, 0.5)):
        want = plot.points[:4 * k, :2] @ np.array([[1.0, shear], [0.0, 1.0]]).T
        got = _without_curves_of_no_length(ev.points("path", frame)[:, :2])
        np.testing.assert_allclose(got, want, atol=1e-9, err_msg=f"{case}, frame {frame}")


@pytest.mark.parametrize("order", ["before", "beside", "after a part"])
def test_a_morph_around_a_traced_plots_partial_reveal_is_not_refused(order, pld_ir, tmp_path) -> None:
    """A morph is a node of its own that reads the plot and writes none of its points: the check
    names only warps, as the engine refuses only a warp clip holding a curve's points. Each
    order builds, and every frame's snapshot is drawn."""
    import subprocess

    from palladion.animation import ReplacementTransform, Uncreate
    from palladion.plot import Axes

    ax = Axes()
    g = ax.plot(lambda x: x * x, x_range=(-2, 2))
    other = ax.plot(lambda x: x * x * x / 4, x_range=(-2, 2))
    s = Scene(fps=30)
    s.add(g)
    s.timeline = {"before": Sequential(ReplacementTransform(other, g), Uncreate(g, rate_func=R.linear)),
                  "beside": AnimationGroup(Create(g, rate_func=R.linear), ReplacementTransform(other, g)),
                  "after a part": Sequential(Create(g, rate_func=lambda t: 0.5 * t), ReplacementTransform(g, other))
                  }[order]
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    for frame in range(len(ev.frames)):
        snap = subprocess.run([pld_ir, "snapshot", str(ev.package), "--frame", str(frame), "-o",
                               str(tmp_path / "frame.snap")], capture_output=True, text=True)
        assert snap.returncode == 0, (order, frame, snap.stderr)


def test_the_sdks_remedy_and_the_engines_fix_name_the_same_call() -> None:
    """PLOT_TRIM_UNDER_WARP (c3.toml) meets packages the SDK did not refuse; its fix names the call
    the SDK's refusal types, so the two cannot drift apart."""
    from palladion.animation.creation import _PLOT_WARP_REMEDY
    from palladion.ir import diagnostics

    assert _PLOT_WARP_REMEDY in diagnostics.load()["PLOT_TRIM_UNDER_WARP"].fix
