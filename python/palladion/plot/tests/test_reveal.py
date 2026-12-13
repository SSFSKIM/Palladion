"""A plot's reveal (C3 V7; the kernel's `_reveal`, V5's reveals): `Create`, `Write` and
their kin show the part of a plotted graph Manim's `pointwise_become_partial` shows, by
proportion of Manim's curves. Both kinds answer with their node's trim: a traced plot's is
a position on its parameter range (package.fbs TrimMode), a sampled one's a share of its
samples; the parity golden `v7_reveal` holds where the pinned Manim's visible part ends."""

from __future__ import annotations

import base64
import json
import math
from pathlib import Path

import numpy as np
import pytest

from palladion import expr as X
from palladion import rate as R
from palladion.animation import Create, ShowPassingFlash, Uncreate, Write
from palladion.core import ParametricCurve as CoreCurve
from palladion.core import SampledCurve
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.plot import Axes, ImplicitFunction
from palladion.timeline import Scene, Sequential

BOXES = RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))
GOLDEN = Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" / "v7_reveal.json"


class _Eval(X._Eval):
    """A traced expression at curve parameter `u`."""

    def __init__(self, u: float) -> None:
        super().__init__()
        self.u = u

    def value(self, e, frame):
        from palladion.ir.schema_fb import ExprOp as Op

        if e.op == Op.Param:
            return np.float64(self.u)
        return super().value(e, frame)


def _point(g, t: float) -> np.ndarray:
    """The traced curve's point at parameter `t`."""
    return np.array([float(_Eval(t).value(X.lift(c), None)) for c in g.node.components[:2]])


def _param(g, s: float) -> float:
    """The parameter a trim's position `s` names on a traced plot (package.fbs TrimMode)."""
    lo, hi = g.node.t_range
    if lo == hi or s <= 0:
        return lo
    if s >= 1:
        return hi
    return min(max(lo + s * (hi - lo), min(lo, hi)), max(lo, hi))


def _drawn(g, s: float) -> np.ndarray:
    """The traced curve's point at the trim's position `s`."""
    return _point(g, _param(g, s))


def _revealed_ends(g, start, end, p: float) -> tuple:
    """The trim's two positions the reveal's changes give at progress `p` (an end no change
    moves holds its default)."""
    out = {"trim_start": 0.0, "trim_end": 1.0}
    for c in g._reveal(start, end):
        assert c.node is g.node
        out[c.prop] = float(c.value(p, (out[c.prop],))[0])
    return out["trim_start"], out["trim_end"]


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


def test_a_traced_plot_reveals_by_a_trim_on_its_parameter_range() -> None:
    ax = Axes()
    g = ax.plot(np.sin, x_range=(-3, 3))
    first = g.node.components
    end = lambda p: p  # noqa: E731 -- the member's progress, as a reveal gives it
    [c] = g._reveal(None, end)
    assert (c.node, c.prop) == (g.node, "trim_end")
    for p in (0.0, 0.25, 0.5, 1.0):
        start, at = _revealed_ends(g, None, end, p)
        assert start == 0.0 and at == pytest.approx(p, abs=1e-15)  # 60 equal curves: Manim's proportion is the range's
        t = -3.0 + 6.0 * p
        np.testing.assert_allclose(_drawn(g, at), ax.c2p(t, math.sin(t))[:2], atol=1e-12)
    assert _revealed_ends(g, None, end, 0.0)[1] == 0.0 and _revealed_ends(g, None, end, 1.0)[1] == 1.0
    # Nothing of the plot is written, asked once or twice (the hand-over may ask again).
    assert isinstance(g.node, CoreCurve) and g.node.t_range == (-3.0, 3.0) and g.node.components is first


def test_a_proportion_outside_the_unit_range_is_clamped() -> None:
    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2))
    for p, t in ((-0.5, 0.0), (1.5, 2.0)):
        ends = _revealed_ends(g, None, lambda p: p, p)
        np.testing.assert_allclose(_drawn(g, ends[1]), ax.c2p(t, math.sin(t))[:2], atol=1e-12)


def test_the_start_end_moves_for_an_uncreate_from_the_end() -> None:
    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2))
    ends = _revealed_ends(g, lambda p: p, None, 0.5)
    assert ends[0] == pytest.approx(0.5, abs=1e-15) and ends[1] == 1.0
    np.testing.assert_allclose(_drawn(g, ends[0]), ax.c2p(1.0, math.sin(1.0))[:2], atol=1e-12)
    np.testing.assert_allclose(_drawn(g, ends[1]), ax.c2p(2.0, math.sin(2.0))[:2], atol=1e-12)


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
        if "animation" in case:
            continue  # Uncreate's and the flash's rows: the engine test below
        ax = Axes()
        kw = {k: case[k] for k in ("discontinuities", "dt") if k in case}
        g = ax.plot(np.tan if case["function"] == "tan" else np.sin, x_range=tuple(case["x_range"]), **kw)
        assert sum(1 for _ in g._manim_curve_knots()) >= 2
        tol = 1e-9 if "discontinuities" not in case else 0.06 * 0.1  # a step of the default axes is 0.1
        for a, x in zip(_decode(case["proportions"]), _decode(case["end_x"]), strict=True):
            ends = _revealed_ends(g, None, lambda p: p, float(a))
            got = ax.p2c(np.array([*_drawn(g, ends[1]), 0.0]))[0]
            assert got == pytest.approx(x, abs=tol), (case["name"], a)
        # Every boundary of Manim's curves is where Manim's visible part ends at that proportion
        # (at a break, the input after it: Manim's next curve starts there): the trim's position
        # names that parameter, to the round trip through the position (1e-16 of the range).
        lo, hi = g.node.t_range
        for a, t in dict(g._manim_curve_knots()).items():
            ends = _revealed_ends(g, None, lambda p: p, a)
            assert _param(g, ends[1]) == pytest.approx(t, abs=2e-16 * abs(hi - lo)), (case["name"], a)


def _draw_points(snapshot) -> np.ndarray:
    """The points of the one stroked path a snapshot draws."""
    [points] = _stroked_paths(snapshot)
    return points


def _stroked_paths(snapshot) -> list:
    """The points of each stroked path a snapshot draws (pld-ir's JSON: each point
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
    return found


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
    # The end is the sampling's chord's point nearest the curve's: within the curve's tolerance of
    # it (2^-13 of a unit on these axes, a point of the snapshot's float32 beside).
    np.testing.assert_allclose(revealed[-1], half[-1], atol=2 ** -13 + 1e-6)


@pytest.mark.parametrize("name", ["sin, Uncreate", "sin, ShowPassingFlash", "sin, a short last curve, Uncreate",
                                  "sin, a short last curve, ShowPassingFlash"])
def test_an_uncreate_and_a_flash_of_a_traced_plot_draw_the_part_manims_draw(pld_ir_build, name) -> None:
    """Golden `v7_reveal`'s rows with both ends, through the engine at 60 fps: `Uncreate`'s end moving
    back to the start, the flash's leading edge entering at 1/60 and its two ends moving at once.
    Each drawn end is held two ways, in scene units.

    - By the engine's own contract (5.2), against the curve's point at the parameter the evaluated
      trim names: an end at the range's own end, a vertex of every sampling, to float32 rounding
      (an ulp of the coordinate); any other end is a chord's point nearest the curve's, within the
      curve's tolerance (2^-13 of a unit, an ulp beside).
    - Against the release, the curve's point at Manim's input: within the same band plus the form's
      own offset, the distance between the curve's points at the trim's parameter and at Manim's
      input, computed from the golden. The trim is linear in the parameter within each of Manim's
      curves (form 4.2), and Manim's smoothed Bezier is not, beside a curve shorter than its
      neighbours: the offset passes the curve's tolerance at one end only, the flash's start at 59/60
      on a range ending in a short curve, a named difference of measured size (4.07e-4 of an x unit,
      4.41e-4 scene units, 0.060 px at 1920 x 1080). Any other end where it does fails.

    At 1, `Uncreate`'s finish, the plot is removed as Manim removes it, and the engine draws nothing."""
    case = next(c for c in json.loads(GOLDEN.read_text())["cases"] if c["name"] == name)
    make = {"Uncreate": lambda g: Uncreate(g, rate_func=R.linear, run_time=1.0),
            "ShowPassingFlash": lambda g: ShowPassingFlash(g, time_width=0.4, rate_func=R.linear, run_time=1.0)}
    ax = Axes(key="axes")
    lo, hi = case["x_range"]
    with using_measure_provider(BOXES):
        s = Scene(fps=60)
        g = ax.plot(np.sin, x_range=(lo, hi), key="plot")
        s.add(g)
        s.timeline = Sequential(make[case["animation"]](g))
        p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr
    plot = _node_ids(p)["plot"]
    chord = 2.0 ** -13

    def curve(x: float) -> np.ndarray:
        return np.asarray(ax.c2p(x, np.sin(x))[:2], dtype=float)

    named = set()
    for a, x0, x1 in zip(_decode(case["proportions"]), _decode(case["start_x"]), _decode(case["end_x"]),
                         strict=True):
        frame = round(float(a) * 60)
        if frame == 60:  # Uncreate's finish
            assert _stroked_paths(pld_ir_build.snapshot_json(frame)) == [], name
            continue
        drawn = _draw_points(pld_ir_build.snapshot_json(frame))
        trim = pld_ir_build.evaluate_json(frame)["nodes"][plot]["properties"]
        for which, got, x, prop in (("start", drawn[0], x0, "trim_start"), ("end", drawn[-1], x1, "trim_end")):
            t = _param(g, float.fromhex(trim[prop][0]))
            at_t, release = curve(t), curve(float(x))
            ulp = float(np.spacing(np.float32(np.abs(at_t).max())))
            band = ulp if t in (lo, hi) else chord + ulp
            offset = float(np.linalg.norm(at_t - release))
            assert np.linalg.norm(got - at_t) <= band, (name, frame, which, "the engine's own contract")
            assert np.linalg.norm(got - release) <= offset + band, (name, frame, which, "against the release")
            if offset > chord:
                named.add((frame, which))
    assert named == ({(59, "start")} if name == "sin, a short last curve, ShowPassingFlash" else set()), named


def _node_ids(built) -> dict:
    """Node ids by key in the package `pld_ir_build` last built."""
    import subprocess

    exe, pldn = built.args[0], built.args[-1]
    dump = json.loads(subprocess.run([exe, "dump", pldn], capture_output=True, text=True, check=True).stdout)
    return {n["key"]: str(n["id"]) for n in dump["composition"]["nodes"] if n.get("key")}


def _workload_axes() -> Axes:
    return Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0).shift((-3.6, -0.55, 0.0))


# The dot of a reader beside the plot during its reveal on trunk, from the design's run (its ledger's
# rev2/out/t_trunk_batch.txt, T2, printed to four decimals): `x*x` on the workload's axes, its start at
# (-6.4, -3.05). Frames 0 of `Create`, a lagged start up to its member's turn, `Uncreate`'s finish and
# after, and the flash at 0 are the state of equal ends, where the dot stays at the start.
_TRUNK_DOT = {
    "create": {0: (-6.25, -3.05), 1: (-6.1670, -3.0494), 30: (-3.7611, -2.4944), 60: (-1.2722, -0.8278)},
    "uncreate": {0: (-1.2722, -0.8278), 30: (-3.7611, -2.4944), 59: (-6.1670, -3.0494), 60: (-6.25, -3.05),
                 63: (-6.25, -3.05)},
    "flash": {0: (-6.25, -3.05), 1: (-6.1339, -3.0488), 30: (-2.7656, -1.7611), 59: (-1.2722, 1.2920),
              60: (-1.2722, -0.8278), 63: (-1.2722, -0.8278)},
    "lagged": {0: (-6.25, -3.05), 15: (-6.25, -3.05), 29: (-6.25, -3.05), 31: (-6.0841, -3.0475),
               45: (-3.7611, -2.4944), 60: (-1.2722, -0.8278)},
}


@pytest.mark.parametrize("anim", list(_TRUNK_DOT))
def test_a_reader_beside_a_revealed_plot_is_where_trunk_has_it(pld_ir_build, anim) -> None:
    """A dot written on the plot's live anchor box (`next_to(plot, RIGHT, buff=0.1)`, radius 0.05)
    through `Create`, `Uncreate`, a flash and a lagged start: where trunk's is at every frame of the
    design's run, the states of equal ends included (a point with no length reads as the curve's
    point, not as an empty box at the origin), and within the curve's tolerance mid-reveal, where the
    end is a cut of the kept sampling rather than trunk's sampling of the visible range (2^-13 of a
    unit, and the run's four decimals)."""
    from palladion import Dot, Line, VGroup, Wait

    with using_measure_provider(BOXES):
        g = _workload_axes().plot(lambda x: x * x, x_range=(0, 2), key="subj")
        d = Dot(radius=0.05, key="dot")
        b = lambda k: g.node.read_box("anchor", k)  # noqa: E731
        d.node.translation = (b(3) + 0.1 + 0.05, (b(1) + b(4)) / 2, 0.0)
        s = Scene(fps=60)
        if anim == "create":
            s.add(d)
            s.timeline = Sequential(Create(g, rate_func=R.linear, run_time=1.0), Wait(0.1))
        elif anim == "uncreate":
            s.add(g, d)
            s.timeline = Sequential(Uncreate(g, rate_func=R.linear, run_time=1.0), Wait(0.1))
        elif anim == "flash":
            s.add(g, d)
            s.timeline = Sequential(ShowPassingFlash(g, time_width=0.4, rate_func=R.linear, run_time=1.0), Wait(0.1))
        else:
            first = Line((-5.0, 3.0, 0.0), (-4.0, 3.0, 0.0), key="first")
            s.add(d)
            s.timeline = Sequential(Create(VGroup(first, g), rate_func=R.linear, run_time=1.0), Wait(0.1))
        p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr
    dot = _node_ids(p)["dot"]
    for frame, want in _TRUNK_DOT[anim].items():
        world = pld_ir_build.evaluate_json(frame)["nodes"][dot]["world"]
        got = (float.fromhex(world[12]), float.fromhex(world[13]))
        assert got == pytest.approx(want, abs=2 ** -13 + 5e-5), (anim, frame)


def test_a_reader_of_the_trim_sees_the_reveals_position(pld_ir_build) -> None:
    """Section 9.3: a reader of a traced plot's `trim_end` sees the reveal's position on the
    parameter range, which moves (on trunk it read 1 throughout, the reveal being a tracker's), and
    `trim_start` likewise under a flash. The position is of Manim's curves, not the progress: on
    [0, 1.9] by steps of 0.5 Manim has four curves, the last 0.4 long. Halfway through `Create` two
    have been drawn, which end at 1, the position 1/1.9; halfway through the flash (`time_width` 0.4)
    the part from 1.2 curves to 2.8 is shown, from 0.6 to 1.4."""
    from palladion import Dot

    with using_measure_provider(BOXES):
        g = _workload_axes().plot(lambda x: x * x, x_range=(0, 1.9, 0.5), key="subj")
        d = Dot(radius=0.05, key="dot")
        d.node.translation = (g.node.read("trim_end"), g.node.read("trim_start"), 0.0)
        s = Scene(fps=60)
        s.add(d)
        s.timeline = Sequential(Create(g, rate_func=R.linear, run_time=1.0),
                                ShowPassingFlash(g, time_width=0.4, rate_func=R.linear, run_time=1.0))
        p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr
    dot = _node_ids(p)["dot"]
    for frame, (end, start) in {0: (0.0, 0.0), 30: (1 / 1.9, 0.0), 90: (1.4 / 1.9, 0.6 / 1.9)}.items():
        world = pld_ir_build.evaluate_json(frame)["nodes"][dot]["world"]
        assert (float.fromhex(world[12]), float.fromhex(world[13])) == pytest.approx((end, start), abs=1e-12), frame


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


def test_the_reveal_is_of_the_curve_traced_at_construction() -> None:
    """The reveal trims the curve traced when the plot was made; it does not call the
    plotting function again, which would read the axes where they are now (they moved after
    the plot was made, the plot did not)."""
    from palladion.theme.constants import RIGHT

    ax = Axes()
    g = ax.plot(lambda x: x, x_range=(0, 2))
    made = _point(g, 2.0)
    ax.shift(2 * RIGHT)
    ends = _revealed_ends(g, None, lambda p: p, 1.0)
    np.testing.assert_allclose(_drawn(g, ends[1]), made, atol=1e-12)
    np.testing.assert_allclose(_drawn(g, ends[1]), g.get_end()[:2], atol=1e-12)


def test_a_refused_reveal_leaves_the_scene_as_it_was() -> None:
    """Nothing of the plot is written at a reveal, so a compile that is refused (or that
    ends) leaves the scene as it was, and a second build gives the same bytes."""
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
    built = s.to_wire()
    assert s.to_wire() == built
    s.timeline = None
    assert s.to_wire() == before


def test_a_traced_plot_with_a_trim_of_its_own_follows_a_paths_rule() -> None:
    """As a path and a sampled plot do (`_check_whole`): `Create` leaves an authored start
    where it is and moves the end from 0 to 1 (the authored end is not restored)."""
    for samples in (None, 40):
        ax = Axes()
        g = ax.plot(lambda x: x, x_range=(0, 4), samples=samples)
        g.node.trim_start, g.node.trim_end = 0.25, 0.75
        s = Scene(fps=30)
        s.add(g)
        s.timeline = Sequential(Create(g, rate_func=R.linear))
        s.to_wire()
        assert [c.prop for c in g._reveal(None, lambda p: p)] == ["trim_end"]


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
    assert _drawn(g, ends[1])[0] == pytest.approx(3.5, abs=1e-6)


def test_a_traced_plot_trimmed_by_arc_length_is_refused_by_name() -> None:
    from palladion.ir import schema_fb as fb

    ax = Axes()
    g = ax.plot(np.sin, x_range=(0, 2))
    g.node.trim_mode = fb.TrimMode.ArcLength
    s = Scene(fps=30)
    s.add(g)
    s.timeline = Sequential(Create(g))
    with pytest.raises(NotImplementedError, match=r"trim mode is ArcLength: a plot is revealed by a share of its "
                                                  r"parameter range.*leave the trim mode at its default"):
        s.to_wire()


def test_an_authored_trim_expression_is_overwritten_by_create() -> None:
    """A trim end the author wrote, constant or varying, is the end `Create` moves: it
    builds, as a path's does."""
    ax = Axes()
    for trim in (X.minimum(1.0, 2.0), X.minimum(0.5, 2.0), 0.75 + 0.0 * X.time()):
        h = ax.plot(lambda x: x, x_range=(0, 4))
        h.node.trim_end = trim
        s = Scene(fps=30)
        s.add(h)
        s.timeline = Sequential(Create(h, rate_func=R.linear))
        s.to_wire()


def test_a_copy_of_a_compiled_plot_reveals_its_own_node_and_holds_nothing_of_the_original() -> None:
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
    assert c.node is h.node and c.node is not g.node
    original = weakref.ref(g.node)
    del g, s, c
    gc.collect()
    assert original() is None
