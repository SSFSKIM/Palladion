"""`Create` of a dashed shape, dash after dash (`dashed_reveal.py`), against Manim's frames
(`v5_creation_dashed`) and the forms it refuses, each beside the nearest that builds."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion import rate as R
from palladion.animation import Create, DrawBorderThenFill, FadeOut, ShowPassingFlash, Uncreate, Write
from palladion.animation.dashed_reveal import DashRevealRefused, _ByDash
from palladion.geometry import Arc, Arrow, Circle, DashedLine, DashedVMobject, Line, Rectangle, Square
from palladion.mobject import VGroup
from palladion.theme.colors import Color
from palladion.timeline import AnimationGroup, Scene, Sequential
from palladion.timeline.animation import Animation, Change

from . import golden

CASES = golden.load("v5_creation_dashed")


def _named(case) -> bool:
    return "of equal length" in case["name"]


def _exact_arc_length(pts: np.ndarray, samples: int = 200_001):
    """The path's points and parameters (a proportion of its curves) at `samples` per
    curve, and the fraction of its arc length at each, by chords that fine."""
    t = np.linspace(0.0, 1.0, samples)[:, None]
    pos, par = [], []
    for k in range(len(pts) // 4):
        c = pts[4 * k:4 * k + 4]
        b = (1 - t) ** 3 * c[0] + 3 * (1 - t) ** 2 * t * c[1] + 3 * (1 - t) * t ** 2 * c[2] + t ** 3 * c[3]
        pos.append(b if k == 0 else b[1:])
        par.append((k + t[:, 0]) if k == 0 else (k + t[1:, 0]))
    P, T = np.concatenate(pos), np.concatenate(par) / (len(pts) // 4)
    L = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))])
    return P, T, L / L[-1]


def _static_difference(d) -> float:
    """How far Manim's dash ends lie from the engine's on dashed shape `d` laid by equal
    lengths: Manim maps each end's fraction of the length through its ten-chord estimate
    of each curve (`get_dash_proportions`), the engine through the exact arc length. V4's
    named difference of the shape before any reveal; the reveal adds none (the moving end
    is Manim's own, `test_the_trim_end_is_where_manims_dash_being_drawn_ends`)."""
    from palladion.geometry.dashed import manim_dash_spans

    pts = np.asarray(d._pts, dtype=float)
    P, T, L = _exact_arc_length(pts)
    starts, ends = manim_dash_spans(pts, d.node.dash.count, d.node.dash.ratio, d.node.dash_offset)
    worst = 0.0
    for (a, b), fracs in zip(d.get_dash_proportions(), zip(starts, ends, strict=True), strict=True):
        for manim, frac in zip((a, b), fracs, strict=True):
            exact = np.interp(frac, L, T)
            at = [np.array([np.interp(x, T, P[:, i]) for i in range(3)]) for x in (manim, exact)]
            worst = max(worst, float(np.linalg.norm(at[0] - at[1])))
    return worst


def _dash_tol(case) -> float | None:
    """The tolerance a case's dashes are compared at: 1e-9 (None), or for dashes laid by
    equal lengths on a curve where Manim's estimate misses, the shape's own static
    difference (`_static_difference`), with a margin for the chords the comparison
    measures by (`golden.drawn_apart`, some 6e-6 on these curves)."""
    if not _named(case):
        return None
    d = golden.PROGRAMS.run(case["steps"], golden.Namespace(), Color, lambda step, v: None)["d"]
    static = _static_difference(d)
    return None if static < 1e-9 else 1.25 * static + 5e-5


def _cut_kept() -> bool:
    """Whether a dashed shape keeps the cut Manim made when it was made (V4's
    `manim_dash_cut`), which a case moved after dashing needs where a dash meets a joint."""
    from palladion.geometry.dashed import _Dashed

    return hasattr(_Dashed, "manim_dash_cut")


def _needs_cut(case) -> bool:
    """Whether the dashes Manim cut when the shape was made (its spans before the moves
    after dashing) start or end on other curves than the moved points place them on."""
    from palladion.animation.dashed_reveal import _Dash

    def made(steps):
        d = golden.PROGRAMS.run(steps, golden.Namespace(), Color, lambda step, v: None)["d"]
        curves = len(d._pts) // 4
        return [(x.li, x.ui) for x in (_Dash(a, b, curves) for a, b in d.get_dash_proportions())]

    moved = [st for st in case["steps"] if not (st[0] == "do" and st[1] == "d")]
    return len(moved) != len(case["steps"]) and made(moved) != made(case["steps"])


ORIGIN = np.zeros(3)


def _played_before(case):
    """A case moved after dashing, its moves played as one `.animate` before the Create:
    the steps without them, and the animation (Manim's steps make its end state)."""
    steps = [st for st in case["steps"] if not (st[0] == "do" and st[1] == "d")]

    def before(objs):
        return [objs["d"].animate.shift([2.0, 1.0, 0.0]).rotate(0.7, about_point=ORIGIN)
                .scale(1.3, about_point=ORIGIN)]

    return steps, before


RUNS = [(c, False) for c in CASES] + [(c, True) for c in CASES if "turned and scaled" in c["name"]]


@pytest.mark.parametrize("case, animated", [
    pytest.param(c, a, marks=pytest.mark.xfail(_needs_cut(c) and not a and not _cut_kept(), strict=True,
                                               reason="needs V4's manim_dash_cut (Manim's cut, kept from when the "
                                                      "shape was made)"))
    for c, a in RUNS], ids=[c["name"] + (", by an animation before" if a else "") for c, a in RUNS])
def test_the_evaluated_package_equals_manim_at_every_frame(case, animated, pld_ir, tmp_path) -> None:
    """Manim's frames in evaluation of the built package: the dashes drawn within 1e-9, or
    the shape's own static difference where dashes by equal lengths are placed where
    Manim's estimate misses; the evaluated trim end at every frame exactly where Manim's
    dash being drawn ends (`golden.check_trim_ends`, within 1e-9 in every case)."""
    steps, before = _played_before(case) if animated else (None, None)
    ev, keys = golden.compare(case, pld_ir, tmp_path, dash_tol=_dash_tol(case), steps=steps, before=before)
    if case["steps"][-1][2] != "Create":
        return
    # A finished Create leaves each path whole: its range is exactly [0, 1].
    o = ev.spans["play"][0]
    for key in keys:
        for frame in (o + case["frames"], o + 1 + case["frames"]):
            assert ev.prop(key, "trim_start", frame) == [0.0] and ev.prop(key, "trim_end", frame) == [1.0]


def test_the_static_difference_of_dashes_by_equal_lengths_is_the_shapes_own() -> None:
    """What the named cases are compared at, without the engine: Manim's ten-chord
    estimate is exact on a line and, by its symmetry, on a circle's quarters, and on one
    cubic whose speed varies it puts a dash end some 0.035 units from the exact arc
    length's (V4's docstring: "more on a curve whose speed varies sharply"). A fixed
    1e-3 held the circle and not the curve; the circle is compared at 1e-9."""
    by_name = {c["name"]: c for c in CASES}
    line = golden.PROGRAMS.run(by_name["Create a DashedLine: five dashes one after another"]["steps"],
                               golden.Namespace(), Color, lambda step, v: None)["d"]
    assert _static_difference(line) < 1e-9
    assert _dash_tol(by_name["Create a dashed circle, dashes of equal length"]) is None  # compared at 1e-9
    curve = _dash_tol(by_name["Create a dashed open curve, dashes of equal length"])
    assert 0.03 < curve < 0.05


def _program(case):
    objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(), Color, lambda step, v: None)
    anim = objs[case["play"]]
    anim._prepare()
    (f, _), = [(f, made) for f, made in anim._ready() if isinstance(f, _ByDash)]
    return anim, f


def _first_dash(case) -> int:
    """The index among Manim's recorded members of the dashed shape's first dash."""
    return 1 if case["watch"][0] == "sq" else 0


@pytest.mark.parametrize("case", [
    pytest.param(c, marks=pytest.mark.xfail(_needs_cut(c) and not _cut_kept(), strict=True,
                                            reason="needs V4's manim_dash_cut"))
    for c in CASES], ids=[c["name"] for c in CASES])
def test_the_trim_end_is_where_manims_dash_being_drawn_ends(case) -> None:
    """Without the engine, the map itself (`golden.check_trim_ends`): at each frame the
    trim end is where Manim's part-drawn dash ends, within 1e-9 (equal lengths included:
    the moving end is Manim's own), else in the void after the last whole dash."""
    anim, f = _program(case)
    frames = case["frames"]
    ends = [f(anim, k / frames) for k in range(frames + 1)]
    assert golden.check_trim_ends(case, f.member, _first_dash(case), ends,
                                  lambda m, e, k: golden.point_at(m, e)) >= frames // 3


def test_manims_spans_take_no_slot_for_the_dashed_shape() -> None:
    """Pinned Manim counts the dashes and not the shape (it has no points): with n dashes
    and lag 1 dash i is drawn over [i/n, (i+1)/n], not [i/(n+1), (i+1)/(n+1)]."""
    case = next(c for c in CASES if c["name"].startswith("Create a dashed circle, dashes by proportion"))
    assert case["members"] == [8] and case["lag_ratio"] == 1.0
    anim, f = _program(case)
    assert (f.first, f.total) == (0, 8)
    spans = f.member.get_dash_proportions()
    for i in range(8):  # dash i whole from its window's end on, not begun before its start
        assert f(anim, (i + 1) / 8) == pytest.approx((spans[i][1] + (spans[i + 1][0] if i < 7 else 2.0)) / 2
                                                     if i < 7 else 1.0)
        assert f(anim, i / 8 + 1e-9) == pytest.approx(spans[i][0], abs=1e-6)


def _wire(*items, add=()) -> bytes:
    s = Scene(fps=30)
    s.add(*add)
    s.timeline = Sequential(*items)
    return s.to_wire()


def _dashed_circle(**kw):
    return DashedVMobject(Circle(), num_dashes=kw.pop("num_dashes", 8), **kw)


def _refused(anim, match: str) -> None:
    """`anim` is refused by name (MANIM_FORM_UNSUPPORTED) at its own line, its text matching."""
    with pytest.raises(DashRevealRefused, match=match) as info:
        _wire(anim)
    assert info.value.code == "MANIM_FORM_UNSUPPORTED" and isinstance(info.value, NotImplementedError)
    assert (info.value.file, info.value.line) == (anim.site[0], anim.site[1])


# -- refused by name, each beside the nearest form that builds -----------------------------------------
def _trims(subject, ev, frames) -> list:
    return [float(np.ravel(ev.prop(subject, "trim_end", k))[0]) for k in frames]


def test_dashes_that_move_are_drawn_along_their_path(pld_ir, tmp_path) -> None:
    """A line between moving points and a plot of a live value have no Manim dashes to be drawn
    one after another: Create moves the end of the visible range, as of an undashed path."""
    def scene(line, plot, **kw):
        s = Scene(fps=10)
        k = P.ValueTracker(1.)
        s.add(k)
        s.play(Create(line(k), rate_func=R.linear), Create(plot(k), rate_func=R.linear), k.animate.set_value(2.))
        return golden.Evaluated(pld_ir, s, tmp_path)

    ev = scene(lambda k: DashedLine((-2., 0., 0.), (2*k.value, 0., 0.), dash_length=.4, key="line"),
               lambda k: DashedVMobject(P.ParametricFunction(lambda u: (u, k.value*u*u, 0), t_range=(0, 1)),
                                        num_dashes=32, key="plot"))
    np.testing.assert_allclose(_trims("line", ev, range(0, 11, 5)), (0, .5, 1), atol=1e-6)
    np.testing.assert_allclose(_trims("plot", ev, range(0, 11, 5)), (0, .5, 1), atol=1e-6)


def test_a_dashed_plot_of_a_live_value_is_the_plot_with_a_dash() -> None:
    k = P.ValueTracker(1.)
    plot = P.ParametricFunction(lambda u: (u, k.value*u*u, 0), t_range=(0, 1), color=P.RED, stroke_width=5)
    dashed = DashedVMobject(plot, num_dashes=32, dashed_ratio=.4, z_index=3)
    assert isinstance(dashed, P.ParametricFunction) and dashed is not plot and plot.node.dash is None
    assert (dashed.node.dash.count, dashed.node.dash.ratio, dashed.z_index) == (32, .4, 3)
    assert dashed.get_stroke_width() == 5
    _wire(Create(P.VGroup(dashed, dashed.copy()), lag_ratio=0))


def test_a_dash_across_a_closed_paths_start_is_refused_and_an_offset_that_leaves_none_builds() -> None:
    d = _dashed_circle(dash_offset=0.5)
    assert any(a > b for a, b in d.get_dash_proportions())
    _refused(Create(d), r"runs across the closed path's start.*a trim never wraps.*"
                        r"`DashedVMobject\(path, dash_offset=0\)`")
    _wire(Create(_dashed_circle(dash_offset=0)))


def test_dashes_out_of_order_along_an_open_path_are_refused_and_an_offset_in_order_builds() -> None:
    d = DashedVMobject(Arc(angle=2.0), num_dashes=4, dash_offset=0.9, equal_lengths=False)
    _refused(Create(d), r"lies before dash .* out of order along the path.*`DashedVMobject\(path, dash_offset=0\)`")
    _wire(Create(DashedVMobject(Arc(angle=2.0), num_dashes=4, dash_offset=0.25, equal_lengths=False)))
    _wire(Create(DashedVMobject(Arc(angle=2.0), num_dashes=4, dash_offset=0, equal_lengths=False)))


def test_a_count_past_the_engines_limit_is_refused_and_no_dash_or_one_builds() -> None:
    """Past 2^20 the engine draws no dash where Manim draws each; with no dash Manim's shape
    has no member to draw and the path writes no trim; one dash is drawn as one range."""
    _refused(Create(_dashed_circle(num_dashes=(1 << 20) + 1)),
             r"of 1048577 dashes: past 2\^20 the engine draws none.*`DashedVMobject\(path, num_dashes=n\)`")
    none = _dashed_circle(num_dashes=0)
    c = Create(VGroup(Square(), none))
    _wire(c)
    assert all(ch.node is not none.node for _, made in c._ready() for ch in made)
    _wire(Create(_dashed_circle(num_dashes=1)))


def test_uncreate_of_several_dashes_is_refused_and_of_one_dash_or_unreversed_builds() -> None:
    _refused(Uncreate(_dashed_circle()), r"rate function reversed.*undraws each of its 8 dashes.*`FadeOut\(mob\)`")
    _refused(Create(_dashed_circle(), reverse_rate_function=True), "rate function reversed")
    d = _dashed_circle()
    _wire(FadeOut(d), add=(d,))  # the remedy as worded
    _wire(Uncreate(_dashed_circle(num_dashes=1)))
    _wire(Uncreate(_dashed_circle(), reverse_rate_function=False))


@pytest.mark.parametrize("lag", [0.0, 0.5, 0.99])
def test_a_lag_below_one_is_refused_and_one_of_two_builds(lag) -> None:
    _refused(Create(_dashed_circle(), lag_ratio=lag),
             rf"with a lag ratio of {lag:g}.*a dash begins before.*`Create\(mob, lag_ratio=1\)`")
    _wire(Create(_dashed_circle(), lag_ratio=1))  # the remedy as worded
    _wire(Create(_dashed_circle(), lag_ratio=2.0))


@pytest.mark.parametrize("rate", [R.there_and_back, R.wiggle, R.there_and_back_with_pause])
def test_a_rate_function_that_turns_back_is_refused_and_ones_that_end_at_one_build(rate) -> None:
    _refused(Create(_dashed_circle(), rate_func=rate),
             rf"under the rate function {rate.__name__}.*one visible range.*`Create\(mob, rate_func=smooth\)`")
    for ok in (R.linear, R.smooth, R.rush_into, R.double_smooth):
        _wire(Create(_dashed_circle(), rate_func=ok))


@pytest.mark.parametrize("cls", [DrawBorderThenFill, Write, ShowPassingFlash])
def test_the_other_reveals_of_a_dashed_shape_are_refused_naming_create(cls) -> None:
    """They draw or style several dashes at once, each its own way, which one path's trim
    and paint cannot hold; the control is Create of the same shape."""
    from palladion.animation import FadeIn
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError, match=rf"MANIM_FORM_UNSUPPORTED: {cls.__name__} of .*a dashed path.*"
                                              rf"Write `Create\(\.\.\.\)` of the same subject in place of "
                                              rf"`{cls.__name__}\(\.\.\.\)`.*or `FadeIn\(\.\.\.\)` of it") as info:
        refused = cls(DashedLine([-1.0, 0.0, 0.0], [1.0, 0.0, 0.0]))
        _wire(refused)
    assert isinstance(info.value, NotImplementedError)
    assert (info.value.file, info.value.line) == (refused.site[0], refused.site[1])  # the animation's own line
    # The remedy as worded: Create of the same subject, or FadeIn of it, in its place.
    _wire(Create(DashedLine([-1.0, 0.0, 0.0], [1.0, 0.0, 0.0])))
    _wire(FadeIn(DashedLine([-1.0, 0.0, 0.0], [1.0, 0.0, 0.0])))


def test_a_dashed_shape_with_members_besides_its_tips_is_refused_and_a_dashed_arrow_builds() -> None:
    grid = Rectangle(width=2.0, height=1.0, grid_xstep=0.5)
    assert grid.submobjects
    _refused(Create(DashedVMobject(grid, num_dashes=6)),
             r"keeps members of its source other than its tips.*`Create\(VGroup\(DashedVMobject\(path\), \*members\)\)`")
    # The remedy as worded: the path without its members, dashed, beside them.
    _wire(Create(VGroup(DashedVMobject(Rectangle(width=2.0, height=1.0), num_dashes=6), *grid.submobjects)))
    arrow = DashedVMobject(Arrow([-1.0, 0.0, 0.0], [1.0, 0.0, 0.0]), num_dashes=4)
    c = Create(arrow)
    _wire(c)
    # The tip is Manim's fifth member, after the four dashes.
    (f, _), (g, _) = c._ready()
    assert (f.first, f.total) == (0, 5)
    assert g(c, 0.8) == 0.0 and g(c, 1.0) == 1.0


class _Offset(Animation):
    """Moves a dashed shape's dash offset to `to`."""

    def __init__(self, shape, to: float):
        super().__init__(shape)
        self.to = to

    def changes(self) -> list:
        return [Change(self.mobjects[0].node, "dash_offset", lambda p, cur: (cur[0] + (self.to - cur[0]) * p,))]


def test_a_dash_offset_moved_beside_or_before_is_refused_and_one_moved_after_builds() -> None:
    d = _dashed_circle()
    with pytest.raises(NotImplementedError, match="_Offset changes its dash offset beside it"):
        _wire(AnimationGroup(Create(d), _Offset(d, 0.25)))
    d = _dashed_circle()
    with pytest.raises(NotImplementedError, match="_Offset changes its dash offset before it"):
        _wire(_Offset(d, 0.25), Create(d))
    d = _dashed_circle()
    _wire(Create(d), _Offset(d, 0.25))
    d = _dashed_circle()
    _wire(_Offset(d, 0.0), Create(d))  # moved back to where the dashes were placed


def _quartic(p):
    return np.array([p[0], p[1] + p[0] ** 4, p[2]])


@pytest.mark.parametrize("equal", [True, False])
def test_a_warp_not_proven_affine_before_or_beside_is_refused_whatever_the_dashes(equal) -> None:
    """Manim maps each cut dash's anchors and handles, and the engine lays its dashes on
    the mapped path: a map that is not affine moves them apart, by proportion of curves
    too (the reviewer's two-dash line under y += x^4: at 0.25 Manim's end is
    (-0.75, 0.31328), the engine's would be (-0.75, 0.13371)). The controls: the node's own
    transform, and a warp after the Create."""
    from palladion.animation import ApplyPointwiseFunction

    def line():
        return DashedVMobject(Line([-1.0, 0.0, 0.0], [1.0, 0.0, 0.0]), num_dashes=2, equal_lengths=equal)

    d = line()
    with pytest.raises(NotImplementedError, match="ApplyPointwiseFunction changes its points before it by a map not "
                                                  "proven affine"):
        _wire(ApplyPointwiseFunction(_quartic, d), Create(d, rate_func=R.linear))
    d = line()
    with pytest.raises(NotImplementedError, match="ApplyPointwiseFunction changes its points beside it"):
        _wire(AnimationGroup(ApplyPointwiseFunction(_quartic, d, run_time=1.0), Create(d)))
    d = line()
    _wire(d.animate.shift([1.0, 0.0, 0.0]).rotate(0.5).scale(2.0), Create(d))
    d = line()
    _wire(Create(d), ApplyPointwiseFunction(_quartic, d))


def test_apply_matrix_before_builds_where_cutting_commutes_with_it() -> None:
    """An affine map takes the subcurve of an image to the image of the subcurve: dashes by
    proportion of curves stay Manim's under any, dashes by equal lengths under a
    similarity (a turn and a uniform scale, a reflection); a stretch is refused there."""
    from palladion.animation import ApplyMatrix

    similar = [[0.0, -2.0], [2.0, 0.0]]
    stretch = [[2.0, 0.0], [0.0, 1.0]]
    for equal, matrix in ((True, similar), (True, [[-1.0, 0.0], [0.0, 1.0]]), (False, stretch)):
        d = _dashed_circle(equal_lengths=equal)
        _wire(ApplyMatrix(matrix, d), Create(d))
    d = _dashed_circle()
    with pytest.raises(NotImplementedError, match="ApplyMatrix changes its points before it by a map that is not a "
                                                  "similarity"):
        _wire(ApplyMatrix(stretch, d), Create(d))


def test_dashes_with_round_caps_are_refused_and_butt_or_square_caps_build() -> None:
    """Manim's dash not yet begun is a curve of no length, which Cairo's round cap draws as
    a dot and its square cap as nothing (pinned Manim: a square-capped three-dash line
    draws no pixel at progress 0, and only the dash being drawn at 0.1); the trim draws
    nothing past it. One dash has none such."""
    from palladion.core.nodes import CAPS
    from palladion.theme import Theme, set_theme

    previous = set_theme(Theme(line_cap="round"))
    try:
        d = _dashed_circle()
        _refused(Create(d), r"whose stroke has round caps.*butt or square caps.*"
                            r"`set_theme\(Theme\(line_cap=\"butt\"\)\)`")
        set_theme(Theme(line_cap="butt"))  # the remedy as worded
        _wire(Create(_dashed_circle()))
    finally:
        set_theme(previous)
    for cap in ("butt", "square"):
        d = _dashed_circle()
        d.node.cap = CAPS[cap]
        _wire(Create(d))
    one = _dashed_circle(num_dashes=1)
    one.node.cap = CAPS["round"]
    _wire(Create(one))


def test_a_rate_function_that_meets_one_within_roundoff_builds() -> None:
    """`ease_in_sine(1)` is 0.9999999999999999: its last dash is whole to a sliver no frame
    shows. The control of the turning rates' refusal is kept: there_and_back stays refused."""
    assert R.ease_in_sine(1.0) < 1.0
    for rate in (R.ease_in_sine, R.ease_out_sine, R.ease_in_out_sine, R.ease_in_quad, R.ease_out_cubic):
        _wire(Create(_dashed_circle(), rate_func=rate))
    # It finishes whole: the trim end at the end is exactly 1, so a Create after it builds.
    d = _dashed_circle()
    c = Create(d, rate_func=R.ease_in_sine)
    _wire(c, Create(d))
    (f, made), = c._ready()
    assert made[0].value(f(c, 1.0), (1.0,)) == (1.0,)
    with pytest.raises(NotImplementedError, match="under the rate function there_and_back"):
        _wire(Create(_dashed_circle(), rate_func=R.there_and_back))


def test_a_plain_line_beside_a_dashed_one_keeps_its_own_slot() -> None:
    """Manim's members are the line, then the dashes: the line is member 0 of 1 + n."""
    line, d = Line([0.0, 1.0, 0.0], [1.0, 1.0, 0.0]), DashedLine([-2.0, 0.0, 0.0], [2.0, 0.0, 0.0],
                                                                    dash_length=0.4)
    c = Create(VGroup(line, d))
    _wire(c)
    (f0, made0), (f1, _) = c._ready()
    assert (f1.first, f1.total) == (1, 6)
    assert made0[0].value(f0(c, 1 / 6), (0.0,)) == (pytest.approx(R.smooth(1.0)),)


@pytest.mark.parametrize("lag", [0.0, 0.25])
def test_a_group_below_a_lag_of_one_draws_each_dashed_shape_as_its_own_create_does(lag) -> None:
    """Its lag is over its shapes: at 0 all of them are drawn together, each dash after dash."""
    def shapes():
        return _dashed_circle(), _dashed_circle(num_dashes=3), Square()

    together = Create(VGroup(*shapes()), lag_ratio=lag)
    _wire(together)
    turns = [f for f, _ in together._ready()]
    for i, shape in enumerate(shapes()[:2]):
        alone = Create(shape)
        _wire(alone)
        (f, _), = alone._ready()
        for k in range(21):
            p = k / 20
            own = min(max(p * (2 * lag + 1) - i * lag, 0.0), 1.0)  # its turn, of three members
            assert turns[i](together, p) == pytest.approx(f(alone, own), abs=1e-9)
