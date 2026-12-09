"""`Create` of a dashed shape, dash after dash (`dashed_reveal.py`), against Manim's frames
(`v5_creation_dashed`) and the forms it refuses, each beside the nearest that builds."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion import rate as R
from palladion.animation import Create, DrawBorderThenFill, ShowPassingFlash, Uncreate, Write
from palladion.animation.dashed_reveal import _ByDash
from palladion.geometry import Arc, Arrow, Circle, DashedLine, DashedVMobject, Line, Rectangle, Square
from palladion.mobject import VGroup
from palladion.mobject import manim_math as mm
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


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    ev, keys = golden.compare(case, pld_ir, tmp_path, dash_tol=_dash_tol(case))
    if case["steps"][-1][2] != "Create":
        return
    # A finished Create leaves each path whole: its range is exactly [0, 1].
    for key in keys:
        for frame in (1 + case["frames"], 2 + case["frames"]):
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


def _at(m, e: float) -> np.ndarray:
    """The point of path `m` at proportion `e` of its curves, in the scene."""
    pts = np.asarray(m._pts, dtype=float)
    i, t = mm.integer_interpolate(0, len(pts) // 4, e)
    local = mm.bezier(pts[4 * i:4 * i + 4])(t)
    return np.asarray(m._world(np.array([local])), dtype=float)[0]


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_trim_end_is_where_manims_dash_being_drawn_ends(case) -> None:
    """Without the engine: at each frame the trim end is where Manim's part-drawn dash ends
    (within 1e-9, equal lengths included: the moving end is Manim's own), else in the void
    after the last whole dash, so the trim shows exactly the dashes Manim has drawn."""
    anim, f = _program(case)
    first, n, frames = _first_dash(case), len(f.dashes), case["frames"]
    spans = f.member.get_dash_proportions()
    dashes = [golden.decode(p) if isinstance(p, dict) else [golden.decode(q) for q in p]
              for p in case["points"][first:first + n]]
    partial_seen = 0
    for k in range(frames + 1):
        e = float(f(anim, k / frames))
        drawn = []
        for d in dashes:
            now, whole = d[k], d[frames] if case["steps"][-1][2] == "Create" else d[0]
            if np.ptp(now, axis=0).max() < 1e-12:
                drawn.append("none")
            elif now.shape == whole.shape and np.allclose(now, whole, rtol=0, atol=1e-12):
                drawn.append("whole")
            else:
                drawn.append("part")
        assert drawn.count("part") <= 1, f"frame {k}: {drawn}"
        if "part" in drawn:
            j = drawn.index("part")
            assert drawn[:j] == ["whole"] * j and set(drawn[j + 1:]) <= {"none"}, f"frame {k}: {drawn}"
            np.testing.assert_allclose(_at(f.member, e), dashes[j][k][-1], rtol=0, atol=1e-9, err_msg=f"frame {k}")
            partial_seen += 1
        else:
            whole = drawn.count("whole")
            assert drawn == ["whole"] * whole + ["none"] * (n - whole), f"frame {k}: {drawn}"
            lo = spans[whole - 1][1] if whole else 0.0
            hi = spans[whole][0] if whole < n else 1.0
            assert lo - 1e-12 <= e <= hi + 1e-12, f"frame {k}: {e} outside [{lo}, {hi}]"
    assert partial_seen >= frames // 3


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


# -- refused by name, each beside the nearest form that builds -----------------------------------------
def test_a_dashed_line_whose_ends_vary_is_refused_and_one_whose_ends_are_numbers_builds() -> None:
    moving = DashedLine((-2.0, 0.0, 0.0), (2.0 + X.time(), 0.0, 0.0), dash_length=0.4)
    with pytest.raises(NotImplementedError, match="whose dashes have no one place.*points and dash offset are numbers"):
        _wire(Create(moving))
    _wire(Create(DashedLine([-2.0, 0.0, 0.0], [2.0, 0.0, 0.0])))


def test_a_dash_across_a_closed_paths_start_is_refused_and_an_offset_that_leaves_none_builds() -> None:
    d = _dashed_circle(dash_offset=0.5)
    assert any(a > b for a, b in d.get_dash_proportions())
    with pytest.raises(NotImplementedError, match="runs across the closed path's start.*a trim never wraps"):
        _wire(Create(d))
    _wire(Create(_dashed_circle(dash_offset=0.0)))


def test_dashes_out_of_order_along_an_open_path_are_refused_and_an_offset_in_order_builds() -> None:
    d = DashedVMobject(Arc(angle=2.0), num_dashes=4, dash_offset=0.9, equal_lengths=False)
    with pytest.raises(NotImplementedError, match="lies before dash .* out of order along the path"):
        _wire(Create(d))
    _wire(Create(DashedVMobject(Arc(angle=2.0), num_dashes=4, dash_offset=0.25, equal_lengths=False)))


def test_a_count_past_the_engines_limit_is_refused_and_no_dash_or_one_builds() -> None:
    """Past 2^20 the engine draws no dash where Manim draws each; with no dash Manim's shape
    has no member to draw and the path writes no trim; one dash is drawn as one range."""
    with pytest.raises(NotImplementedError, match=r"of 1048577 dashes: past 2\^20 the engine draws none"):
        _wire(Create(_dashed_circle(num_dashes=(1 << 20) + 1)))
    none = _dashed_circle(num_dashes=0)
    c = Create(VGroup(Square(), none))
    _wire(c)
    assert all(ch.node is not none.node for _, made in c._ready() for ch in made)
    _wire(Create(_dashed_circle(num_dashes=1)))


def test_uncreate_of_several_dashes_is_refused_and_of_one_dash_or_unreversed_builds() -> None:
    with pytest.raises(NotImplementedError, match="rate function reversed.*undraws each of its 8 dashes"):
        _wire(Uncreate(_dashed_circle()))
    with pytest.raises(NotImplementedError, match="rate function reversed"):
        _wire(Create(_dashed_circle(), reverse_rate_function=True))
    _wire(Uncreate(_dashed_circle(num_dashes=1)))
    _wire(Uncreate(_dashed_circle(), reverse_rate_function=False))


@pytest.mark.parametrize("lag", [0.0, 0.5, 0.99])
def test_a_lag_below_one_is_refused_and_one_of_two_builds(lag) -> None:
    with pytest.raises(NotImplementedError, match=f"with a lag ratio of {lag:g}.*a dash begins before"):
        _wire(Create(_dashed_circle(), lag_ratio=lag))
    _wire(Create(_dashed_circle(), lag_ratio=2.0))


@pytest.mark.parametrize("rate", [R.there_and_back, R.wiggle, R.there_and_back_with_pause])
def test_a_rate_function_that_turns_back_is_refused_and_ones_that_end_at_one_build(rate) -> None:
    with pytest.raises(NotImplementedError, match=f"under the rate function {rate.__name__}.*one visible range"):
        _wire(Create(_dashed_circle(), rate_func=rate))
    for ok in (R.linear, R.smooth, R.rush_into, R.double_smooth):
        _wire(Create(_dashed_circle(), rate_func=ok))


@pytest.mark.parametrize("cls", [DrawBorderThenFill, Write, ShowPassingFlash])
def test_the_other_reveals_of_a_dashed_shape_are_refused_naming_create(cls) -> None:
    """They draw or style several dashes at once, each its own way, which one path's trim
    and paint cannot hold; the control is Create of the same shape."""
    with pytest.raises(NotImplementedError, match="a dashed path: Manim draws it dash after dash.*Create it"):
        _wire(cls(DashedLine([-1.0, 0.0, 0.0], [1.0, 0.0, 0.0])))
    _wire(Create(DashedLine([-1.0, 0.0, 0.0], [1.0, 0.0, 0.0])))


def test_a_dashed_shape_with_members_besides_its_tips_is_refused_and_a_dashed_arrow_builds() -> None:
    grid = Rectangle(width=2.0, height=1.0, grid_xstep=0.5)
    assert grid.submobjects
    with pytest.raises(NotImplementedError, match="keeps members of its source other than its tips"):
        _wire(Create(DashedVMobject(grid, num_dashes=6)))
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
    with pytest.raises(NotImplementedError, match="_Offset changes its dash_offset beside it"):
        _wire(AnimationGroup(Create(d), _Offset(d, 0.25)))
    d = _dashed_circle()
    with pytest.raises(NotImplementedError, match="_Offset changes its dash_offset before it"):
        _wire(_Offset(d, 0.25), Create(d))
    d = _dashed_circle()
    _wire(Create(d), _Offset(d, 0.25))
    d = _dashed_circle()
    _wire(_Offset(d, 0.0), Create(d))  # moved back to where the dashes were placed


def test_a_warp_before_is_refused_by_equal_lengths_and_builds_by_proportion() -> None:
    """A change of shape moves dashes laid by equal lengths (the engine lays them on the
    shape at each instant), and leaves dashes laid by proportion of curves where they are."""
    from palladion.animation import ApplyPointwiseFunction

    bend = lambda p: np.array([p[0] + 0.1 * p[1] ** 2, p[1], p[2]])  # noqa: E731
    d = _dashed_circle()
    with pytest.raises(NotImplementedError, match="changes its geometry before it"):
        _wire(ApplyPointwiseFunction(bend, d), Create(d))
    d = _dashed_circle(equal_lengths=False)
    _wire(ApplyPointwiseFunction(bend, d), Create(d))


def test_a_plain_line_beside_a_dashed_one_keeps_its_own_slot() -> None:
    """Manim's members are the line, then the dashes: the line is member 0 of 1 + n."""
    line, d = Line([0.0, 1.0, 0.0], [1.0, 1.0, 0.0]), DashedLine([-2.0, 0.0, 0.0], [2.0, 0.0, 0.0],
                                                                    dash_length=0.4)
    c = Create(VGroup(line, d))
    _wire(c)
    (f0, made0), (f1, _) = c._ready()
    assert (f1.first, f1.total) == (1, 6)
    assert made0[0].value(f0(c, 1 / 6), (0.0,)) == (pytest.approx(R.smooth(1.0)),)
