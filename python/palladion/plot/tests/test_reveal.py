"""A plot's reveal (C3 V7; the kernel's `_reveal`, V5's reveals): `Create`, `Write` and
their kin show the part of a plotted graph Manim's `pointwise_become_partial` shows, by
proportion of Manim's curves. A traced plot answers with its own parameter range, a
sampled one with its trim; the parity golden `v7_reveal` holds where the pinned Manim's
visible part ends."""

from __future__ import annotations

import base64
import json
import math
from pathlib import Path

import numpy as np
import pytest

from palladion import expr as X
from palladion import rate as R
from palladion.animation import Create, Uncreate, Write
from palladion.core import ParametricCurve as CoreCurve
from palladion.core import SampledCurve
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.plot import Axes, ImplicitFunction
from palladion.timeline import Scene, Sequential

BOXES = RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))
GOLDEN = Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" / "v7_reveal.json"


class _Eval(X._Eval):
    """A traced expression at curve parameter `u`, a reveal's tracker at `ends`."""

    def __init__(self, u: float, ends: tuple) -> None:
        super().__init__()
        self.u, self.ends = u, ends

    def value(self, e, frame):
        from palladion.ir.schema_fb import ExprOp as Op

        if e.op == Op.Param:
            return np.float64(self.u)
        if e.op == Op.Read:
            return np.float64(self.ends[e.owner.component])
        return super().value(e, frame)


def _drawn(g, u: float, ends: tuple) -> np.ndarray:
    return np.array([float(_Eval(u, ends).value(X.lift(c), None)) for c in g.node.components[:2]])


def _revealed_ends(g, start, end, p: float) -> tuple:
    """The tracker's two components the reveal's changes give at progress `p`."""
    [c] = g._reveal(start, end)
    return tuple(float(v) for v in c.value(p, (0.0, 1.0)))


def _decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def test_create_of_a_plot_used_to_be_refused_and_now_builds() -> None:
    """The kernel's default refuses a handle that is not a path; a plot answers."""
    for cls in (Create, Write, Uncreate):
        for kw in ({}, {"samples": 50}):
            ax = Axes()
            g = ax.plot(lambda x: x * x, x_range=(0, 2), **kw)
            s = Scene(fps=30)
            s.add(ax, g)
            s.timeline = Sequential(cls(g))
            with using_measure_provider(BOXES):
                s.to_wire()


def test_a_traced_plot_reveals_its_parameter_range() -> None:
    ax = Axes()
    g = ax.plot(np.sin, x_range=(-3, 3))
    end = lambda p: p  # noqa: E731 -- the member's progress, as a reveal gives it
    for p in (0.0, 0.25, 0.5, 1.0):
        ends = _revealed_ends(g, None, end, p)
        assert ends == (0.0, p)
        assert isinstance(g.node, CoreCurve) and g.node.t_range == (0.0, 1.0)
        t = -3.0 + 6.0 * p  # 60 equal curves of 0.1: Manim's proportion is uniform in the range
        np.testing.assert_allclose(_drawn(g, 1.0, ends), ax.c2p(t, math.sin(t))[:2], atol=1e-12)
        np.testing.assert_allclose(_drawn(g, 0.0, ends), ax.c2p(-3.0, math.sin(-3.0))[:2], atol=1e-12)
    # Asked twice (the hand-over may ask again): the same tracker, the source rewritten once.
    first = g.node.components
    g._reveal(None, end)
    assert g.node.components is first


def test_a_proportion_outside_the_unit_range_is_clamped() -> None:
    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2))
    for p, t in ((-0.5, 0.0), (1.5, 2.0)):
        ends = _revealed_ends(g, None, lambda p: p, p)
        np.testing.assert_allclose(_drawn(g, 1.0, ends), ax.c2p(t, math.sin(t))[:2], atol=1e-12)


def test_the_start_end_moves_for_an_uncreate_from_the_end() -> None:
    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2))
    ends = _revealed_ends(g, lambda p: p, None, 0.5)
    assert ends == (0.5, 1.0)
    np.testing.assert_allclose(_drawn(g, 0.0, ends), ax.c2p(1.0, math.sin(1.0))[:2], atol=1e-12)
    np.testing.assert_allclose(_drawn(g, 1.0, ends), ax.c2p(2.0, math.sin(2.0))[:2], atol=1e-12)


def test_reads_stay_manims_points_after_a_reveal() -> None:
    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2))
    before = g.get_end().copy()
    g._reveal(None, lambda p: p)
    np.testing.assert_allclose(g.get_end(), before, atol=0)


def test_a_sampled_plot_reveals_by_its_trim() -> None:
    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2), samples=21)
    changes = g._reveal(None, lambda p: p)
    assert isinstance(g.node, SampledCurve)
    assert [c.prop for c in changes] == ["trim_end"]
    for p in (0.0, 0.5, 1.0):  # one piece: Manim's curves and the samples are both uniform in the range
        assert float(changes[0].value(p, (1.0,))[0]) == pytest.approx(p, abs=1e-15)


def test_a_sampled_plot_in_pieces_reveals_each_piece_in_its_share_of_manims_curves() -> None:
    """Manim gives each piece curves by its length over the step; the samples are n per
    piece, so the trim is the proportion of samples where Manim's curves end."""
    ax = Axes()
    g = ax.plot(lambda x: math.tan(x), x_range=(-3, 3), discontinuities=[-math.pi / 2, math.pi / 2], samples=11)
    [c] = g._reveal(None, lambda p: p)
    knots = g._manim_curve_knots()
    times = g._boundary_times()
    pieces = list(zip(times[0::2], times[1::2], strict=True))
    for a, t in knots:
        j = next(i for i, (t1, t2) in enumerate(pieces) if min(t1, t2) <= t <= max(t1, t2))
        t1, t2 = pieces[j]
        want = (j + (t - t1) / (t2 - t1)) / len(pieces)
        assert float(c.value(a, (1.0,))[0]) == pytest.approx(want, abs=1e-12)


def test_a_plot_whose_range_reads_a_value_is_refused_naming_what_to_write() -> None:
    from palladion import ValueTracker

    ax = Axes()
    t = ValueTracker(2.0)
    g = ax.plot(lambda x: x * x, x_range=(0, t.get_value()))
    s = Scene(fps=30)
    s.add(ax, g, t)
    s.timeline = Sequential(Create(g))
    with pytest.raises(NotImplementedError, match=r"range reads a value.*animate the value.*range of numbers"):
        with using_measure_provider(BOXES):
            s.to_wire()


def test_an_implicit_curve_reveals_as_a_path() -> None:
    f = ImplicitFunction(lambda x, y: x * x + y * y - 4, max_quads=200)
    s = Scene(fps=30)
    s.add(f)
    s.timeline = Sequential(Create(f))
    s.to_wire()


def test_the_reveal_ends_where_the_pinned_manims_ends() -> None:
    """Golden `v7_reveal`: the input where Manim's `Create` (linear) leaves the visible
    part's end, at several proportions, on a plain plot, one whose range is not a whole
    number of steps, and two with declared breaks.

    Without a break the proportion lands on equal curves and the ends agree exactly (the
    short last curve included: the proportion is of curves, not of the range). Where a
    piece's last curve is shorter than its neighbours, Manim's smoothed Bezier through
    unevenly spaced samples is not linear in its own parameter, so a proportion inside
    that curve ends a little off the input linear in it: at most 0.0059 of an input unit
    here (`tan`, a proportion of 0.75, inside the 0.042-long curve before the break at
    pi/2), under a pixel on default axes; every curve boundary agrees exactly."""
    doc = json.loads(GOLDEN.read_text())
    assert doc["manim"] == "0.20.1"
    for case in doc["cases"]:
        ax = Axes()
        kw = {k: case[k] for k in ("discontinuities", "dt") if k in case}
        g = ax.plot(np.tan if case["function"] == "tan" else np.sin, x_range=tuple(case["x_range"]), **kw)
        assert sum(1 for _ in g._manim_curve_knots()) >= 2
        tol = 1e-9 if "discontinuities" not in case else 0.06 * 0.1  # a step of the default axes is 0.1
        for a, x in zip(_decode(case["proportions"]), _decode(case["end_x"]), strict=True):
            ends = _revealed_ends(g, None, lambda p: p, float(a))
            got = ax.p2c(np.array([*_drawn(g, 1.0, ends), 0.0]))[0]
            assert got == pytest.approx(x, abs=tol), (case["name"], a)
        # Every boundary of Manim's curves is where Manim's visible part ends at that proportion
        # (at a break, the input after it: Manim's next curve starts there).
        for a, t in dict(g._manim_curve_knots()).items():
            ends = _revealed_ends(g, None, lambda p: p, a)
            np.testing.assert_allclose(_drawn(g, 1.0, ends), np.asarray(g.function(t), dtype=float)[:2], rtol=1e-12)


def _draw_points(snapshot) -> np.ndarray:
    """The points of the one stroked path a snapshot draws (pld-ir's JSON: each point
    `{"x", "y"}`, a number or float32 as "f32:<hex>")."""
    import struct

    found = []

    def num(v):
        return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0] if isinstance(v, str) else float(v)

    def walk(v) -> None:
        if isinstance(v, dict):
            if v.get("_type") == "Draw2D" and v.get("stroke"):
                path = (v.get("geometry") or {}).get("value") or {}
                found.append(np.array([(num(q["x"]), num(q["y"])) for q in path["points"]]))
                return
            for x in v.values():
                walk(x)
        elif isinstance(v, list):
            for x in v:
                walk(x)

    walk(snapshot)
    [points] = found
    return points


def test_a_mid_reveal_frame_draws_the_half_range_plot(pld_ir_build) -> None:
    """Through the engine: at the middle of a linear `Create` the drawn curve ends where the
    constant plot over the revealed range ends, and starts where it starts."""

    def frame(make, reveal: bool, at: int):
        ax = Axes(key="axes")
        with using_measure_provider(BOXES):
            s = Scene(fps=30)
            g = make(ax)
            s.add(g)
            if reveal:
                s.timeline = Sequential(Create(g, rate_func=R.linear, run_time=1.0))
            p = pld_ir_build(s)
        assert p.returncode == 0, p.stderr
        return _draw_points(pld_ir_build.snapshot_json(at))

    revealed = frame(lambda ax: ax.plot(np.sin, x_range=(-3, 3)), True, 15)
    half = frame(lambda ax: ax.plot(np.sin, x_range=(-3, 0)), False, 0)
    np.testing.assert_allclose(revealed[0], half[0], atol=1e-5)
    np.testing.assert_allclose(revealed[-1], half[-1], atol=1e-5)


@pytest.mark.parametrize("samples", [None, 40])
def test_a_reveal_of_a_plot_left_partial_is_refused_as_a_paths_is(samples) -> None:
    """As for a path (`ShowPartial._check`): Manim reveals the part as it stands when the
    reveal starts; here the reveal is of the whole plot, so a range an earlier reveal left
    short is refused, and a whole one is not."""
    for first, refused in ((Uncreate, True), (Create, False)):
        ax = Axes()
        g = ax.plot(np.sin, x_range=(0, 2), samples=samples)
        s = Scene(fps=30)
        s.add(ax, g)
        s.timeline = Sequential(first(g), Create(g))
        if refused:
            with pytest.raises(NotImplementedError, match="whose visible range is not all of it"):
                s.to_wire()
        else:
            s.to_wire()


def test_the_range_form_is_the_curve_traced_at_construction() -> None:
    """The reveal substitutes its range into the curve traced when the plot was made; it
    does not call the plotting function again, which would read the axes where they are
    now (they moved after the plot was made, the plot did not)."""
    from palladion.theme.constants import RIGHT

    ax = Axes()
    g = ax.plot(lambda x: x, x_range=(0, 2))
    made = [float(_Eval(2.0, (0.0, 1.0)).value(X.lift(c), None)) for c in g.node.components[:2]]
    ax.shift(2 * RIGHT)
    ends = _revealed_ends(g, None, lambda p: p, 1.0)
    np.testing.assert_allclose(_drawn(g, 1.0, ends), made, atol=1e-12)
    np.testing.assert_allclose(_drawn(g, 1.0, ends), g.get_end()[:2], atol=1e-12)


def test_a_refused_reveal_leaves_the_scene_as_it_was() -> None:
    """The range form is written inside the compile's transaction, so a compile that is
    refused (or that ends) leaves the plot's node as it was."""
    ax = Axes()
    g = ax.plot(lambda x: x * x, x_range=(-2, 2))
    s = Scene(fps=30)
    s.add(g)
    before = s.to_wire()
    s.timeline = Sequential(Uncreate(g), Create(g))
    with pytest.raises(NotImplementedError, match="whose visible range is not all of it"):
        s.to_wire()
    s.timeline = None
    assert s.to_wire() == before
    s.timeline = Sequential(Create(g))
    s.to_wire()
    s.timeline = None
    assert s.to_wire() == before


def test_a_traced_plot_with_a_trim_of_its_own_is_refused() -> None:
    ax = Axes()
    g = ax.plot(lambda x: x, x_range=(0, 4))
    g.node.trim_start = 0.25
    s = Scene(fps=30)
    s.add(g)
    s.timeline = Sequential(Create(g, rate_func=R.linear))
    with pytest.raises(NotImplementedError, match=r"trim_start of its own.*revealed by its parameter range"):
        s.to_wire()


def test_a_sampled_plot_trimmed_by_arc_length_is_refused() -> None:
    from palladion.ir import schema_fb as fb

    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2), samples=21)
    g.node.trim_mode = fb.TrimMode.ArcLength
    with pytest.raises(NotImplementedError, match="ArcLength"):
        g._reveal(None, lambda p: p)


def test_manims_curve_count_is_found_without_its_samples() -> None:
    """`np.arange`'s length and last value, found arithmetically: a step of 1e-9 over
    [0, 1] is a billion curves, counted without making them."""
    from palladion.plot import ParametricFunction

    import tracemalloc

    g = ParametricFunction(lambda t: (t, t, 0.0), t_range=(0, 1, 1e-9))
    tracemalloc.start()
    knots = g._manim_curve_knots()
    peak = tracemalloc.get_traced_memory()[1]
    tracemalloc.stop()
    assert peak < 2 ** 20
    n = len(np.arange(0.0, 1.0, 1e-3)) * 1_000_000  # 10^9, the length np.arange would give
    assert knots[0] == (0.0, 0.0) and knots[-1] == (1.0, 1.0)
    assert knots[1][0] == (n - 1) / n and knots[1][1] == pytest.approx(1.0 - 1e-9, abs=1e-15)
    for t_range in ((-3, 2.995, 0.1), (0, 1, 1 / 3), (5, -2, 0.25), (0, 1e-12, 0.1), (-2, 2, 0.01)):
        g = ParametricFunction(lambda t: (t, t, 0.0), t_range=t_range)
        a = np.arange(*t_range[:2], t_range[2] if t_range[1] >= t_range[0] else -t_range[2])
        k = g._manim_curve_knots()
        assert k[-2] == ((len(a) - 1) / len(a), float(a[-1])) or len(a) == 1, t_range


def test_a_copy_of_a_revealed_plot_is_revealed_on_its_own() -> None:
    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2))
    s = Scene(fps=30)
    s.add(g)
    s.timeline = Sequential(Create(g))
    s.to_wire()
    h = g.copy()
    s.add(h)
    s.timeline = Sequential(Create(g), Create(h))
    s.to_wire()
    [a], [b] = g._reveal(None, lambda p: p), h._reveal(None, lambda p: p)
    assert a.node is not b.node


def test_a_float32_range_is_counted_in_float32_as_numpy_counts_it() -> None:
    from palladion.plot import ParametricFunction

    g = ParametricFunction(lambda t: (t, t, 0), t_range=np.array([0, 7, .7], dtype=np.float32))
    assert len(np.arange(g.t_min, g.t_max, g.t_step)) == 10 == g.get_num_curves()
    ends = _revealed_ends(g, None, lambda p: p, 0.5)
    assert _drawn(g, 1.0, ends)[0] == pytest.approx(3.5, abs=1e-6)


def test_a_traced_plot_trimmed_by_arc_length_reveals_its_range() -> None:
    from palladion.ir import schema_fb as fb

    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2))
    g.node.trim_mode = fb.TrimMode.ArcLength
    s = Scene(fps=30)
    s.add(g)
    s.timeline = Sequential(Create(g))
    s.to_wire()
    ends = _revealed_ends(g, None, lambda p: p, 0.5)
    np.testing.assert_allclose(_drawn(g, 1.0, ends), ax.c2p(1.0, math.sin(1.0))[:2], atol=1e-12)


def test_a_constant_trim_expression_at_its_default_is_the_default() -> None:
    ax = Axes()
    g = ax.plot(lambda x: x, x_range=(0, 4))
    g.node.trim_end = X.minimum(1.0, 2.0)
    s = Scene(fps=30)
    s.add(g)
    s.timeline = Sequential(Create(g, rate_func=R.linear))
    s.to_wire()
    for trim in (X.minimum(0.5, 2.0), 0.75 + 0.0 * X.time()):  # genuinely partial, and one that varies
        h = ax.plot(lambda x: x, x_range=(0, 4))
        h.node.trim_end = trim
        s = Scene(fps=30)
        s.add(h)
        s.timeline = Sequential(Create(h, rate_func=R.linear))
        with pytest.raises(NotImplementedError, match="trim_end of its own"):
            s.to_wire()


def test_a_copy_of_a_compiled_plot_makes_its_own_tracker() -> None:
    import gc
    import weakref

    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2))
    s = Scene(fps=30)
    s.add(g)
    s.timeline = Sequential(Create(g))
    s.to_wire()
    h = g.copy()
    [c] = h._reveal(None, lambda p: p)
    assert c.node.visible_range is h.node and c.node is not g._reveal_share[1]
    original = weakref.ref(g.node)
    del g, s, c
    gc.collect()
    assert original() is None
