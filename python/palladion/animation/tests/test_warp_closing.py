"""The closing review's fixes to M4's warps (V5, M4), each refusal beside the nearest form
that builds: a pointwise target made once at the start; a PhaseFlow field whose inputs
may change, or a delayed flow that smooths, refused; planarity past neutral operations;
the complex square root's cut; a straight path that never reads its axis; a depth read
after a warp on a turned node."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import (ApplyComplexFunction, ApplyPointwiseFunction, Homotopy, PhaseFlow, Rotate, Square,
                       ValueTracker, VGroup)
from palladion import expr as X
from palladion.animation._complex import Traced, traced_complex
from palladion.animation._warp import Z, bind, keeps_z, live_reads, neutral
from palladion.theme import OUT, RIGHT
from palladion.timeline import LaggedStart, Parallel, Scene, Sequential, Wait
from palladion.timeline import compile as kernel

from . import golden
from ._warp_functions import W
from .test_warp_refusals import built


def scene_of(*items, adds):
    s = Scene(fps=30)
    s.add(*adds)
    s.timeline = Sequential(*items, Wait(1 / 30))
    return s


def build(scene, pld_ir=None, tmp=None):
    wire = scene.to_wire()
    if pld_ir is not None:
        built(wire, pld_ir, tmp)


# -- 4: a pointwise target is made once, at the start --------------------------------------
def _pushed(k):
    return lambda p: p + np.array([k.get_value(), 0.0, 0.0])


def _with_tracker(make, beside: bool):
    """`make(square, k)` with the tracker `k` animated from 0 to 1 beside it (or before)."""
    k, s = ValueTracker(0.0), Square()
    s.node.key = "s"
    move = k.animate(run_time=1).set_value(1.0)
    items = [Parallel(make(s, k), move)] if beside else [move, make(s, k)]
    return scene_of(*items, adds=[s, k]), k


def test_a_pointwise_target_reads_its_inputs_once_at_the_start(monkeypatch) -> None:
    maps = []
    real = kernel.Compiler.warp

    def spy(self, node, fn, *, during, **kw):
        maps.append(fn(X.param(0), X.param(1), X.param(2)))
        return real(self, node, fn, during=during, **kw)

    monkeypatch.setattr(kernel.Compiler, "warp", spy)
    scene, _ = _with_tracker(lambda s, k: ApplyPointwiseFunction(_pushed(k), s, run_time=1), beside=True)
    build(scene)
    (m,) = maps
    stack, reads = list(m), []
    while stack:
        e = stack.pop()
        reads += [e.owner] if e.op == X.Op.Read else []
        stack.extend(e.args)
    assert reads and not live_reads(m) and all(r.captured for r in reads)


def test_a_pointwise_function_of_the_scenes_time_is_refused_and_a_homotopy_of_it_builds() -> None:
    s = Square()
    with pytest.raises(NotImplementedError, match="reads the scene's time.*Homotopy"):
        build(scene_of(ApplyPointwiseFunction(lambda p: p + np.array([X.time(), 0.0, 0.0]), s, run_time=1),
                       adds=[s]))
    s = Square()
    build(scene_of(Homotopy(lambda x, y, z, t: (x + X.time() * t, y, z), s, run_time=1), adds=[s]))


def test_a_pointwise_target_with_a_tracker_animated_beside_holds_its_value_at_the_start(pld_ir, tmp_path) -> None:
    """Manim's target is the square pushed by the tracker's value at `begin`, 0: the square
    does not move, whatever the tracker does meanwhile."""
    scene, _ = _with_tracker(lambda s, k: ApplyPointwiseFunction(_pushed(k), s, run_time=1), beside=True)
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    start = ev.points("s", 0)
    for f in (10, 20, 30):
        np.testing.assert_allclose(ev.points("s", f), start, rtol=0, atol=1e-12)


# -- 5: a PhaseFlow field whose inputs may change ------------------------------------------
def _field(k):
    return lambda p: np.array([k.get_value() * np.sin(p[1]), -0.6 * p[0], 0.0])


def test_a_flow_whose_field_reads_a_value_changing_beside_it_is_refused_naming_the_stepped_bake() -> None:
    scene, _ = _with_tracker(lambda s, k: PhaseFlow(_field(k), s), beside=True)
    with pytest.raises(NotImplementedError, match="may change while the flow plays.*stepped bake"):
        build(scene)
    s = Square()
    with pytest.raises(NotImplementedError, match="may change while the flow plays"):
        build(scene_of(PhaseFlow(lambda p: np.array([X.time(), 0.0, 0.0]), s), adds=[s]))


def test_a_flow_whose_field_reads_a_value_changed_before_it_builds_and_flows_at_that_value(pld_ir,
                                                                                         tmp_path) -> None:
    """The tracker changed before the flow holds 1 throughout it: the frames are the flow of
    the field at 1, as Manim's (numpy oracle: one Euler step per frame, each handle pulled
    to 0.01 of its distance from its anchor, stepped, and pushed back, as
    `VMobject.apply_function` carries it)."""
    scene, _ = _with_tracker(lambda s, k: PhaseFlow(_field(k), s), beside=False)
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    field = _field(type("K", (), {"get_value": lambda self: 1.0})())

    def flow(q):
        for _ in range(30):
            q = q + (1 / 30) * field(q)
        return q

    pts, want = ev.points("s", 30), []
    for j in range(0, len(pts), 4):
        a0, h1, h2, a1 = pts[j:j + 4]
        f0, f1 = flow(a0), flow(a1)
        want += [f0, f0 + 100 * (flow(a0 + 0.01 * (h1 - a0)) - f0), f1 + 100 * (flow(a1 + 0.01 * (h2 - a1)) - f1), f1]
    np.testing.assert_allclose(ev.points("s", 60), np.array(want), rtol=0, atol=1e-9)


# -- 10: a delayed flow whose subject smooths ----------------------------------------------
def _smoothing(smooth: bool):
    g = VGroup(Square())
    g.make_smooth_after_applying_functions = smooth
    return g


@pytest.mark.parametrize(("refused", "control"), [
    (lambda: [PhaseFlow(W.current, _smoothing(True)) for _ in range(2)],
     lambda: [PhaseFlow(W.current, _smoothing(False)) for _ in range(2)]),
], ids=["smoothing members, the second delayed"])
def test_a_delayed_flow_that_smooths_is_refused_beside_an_unsmoothed_delayed_and_an_undelayed_smoothed(
        refused, control) -> None:
    flows = refused()
    with pytest.raises(NotImplementedError, match="smooths its handles.*starts it later.*no lag"):
        build(scene_of(LaggedStart(*flows, lag_ratio=0.5), adds=[f.mobject for f in flows]))
    flows = control()
    build(scene_of(LaggedStart(*flows, lag_ratio=0.5), adds=[f.mobject for f in flows]))
    flows = refused()
    build(scene_of(LaggedStart(*flows, lag_ratio=0.0), adds=[f.mobject for f in flows]))


# -- 14: planarity past neutral operations -------------------------------------------------
def test_neutral_operations_are_taken_off_before_planarity_is_classified() -> None:
    for z in (Z + 0.0, 0.0 + Z, Z - 0.0, Z * 1.0, 1.0 * Z, Z / 1.0, -(-Z), (Z + 0.0) * 1.0):
        assert neutral(z) is Z
        assert keeps_z(z, "t") is False
    assert keeps_z(Z * 2.0, "t") is True and keeps_z(X.const(0.0), "t") is True


def test_a_constant_shift_keeps_z_at_a_depth_and_a_flattening_is_refused_there() -> None:
    s = Square().shift(OUT)
    with pytest.raises(NotImplementedError, match="keeps z only on the plane z = 0"):
        build(scene_of(ApplyPointwiseFunction(lambda p: np.array([p[0] + 1.0, p[1], 0.0 * p[2]]), s, run_time=1),
                       adds=[s]))
    s = Square().shift(OUT)
    build(scene_of(ApplyPointwiseFunction(lambda p: p + RIGHT, s, run_time=1), adds=[s]))


# -- 15: the complex square root's cut -----------------------------------------------------
@pytest.mark.parametrize("f", [np.sqrt, lambda z: np.sqrt(np.conjugate(z))], ids=["sqrt", "sqrt of the conjugate"])
def test_the_square_root_is_numpys_on_the_cut_and_near_the_real_axis(f) -> None:
    w = traced_complex(f, Traced(X.param(0), X.param(1)))
    for a, b in ((-1.0, 0.0), (-1.0, -0.0), (1.0, 1e-8), (0.0, 0.0), (0.0, -0.0), (-4.0, 1e-300), (3.0, -4.0),
                 (-3.0, 4.0), (1e-8, 1.0), (-2.5, -1e-12)):
        got = complex(*[X._evaluate(bind((e,), {0: a, 1: b})[0]) for e in w])
        want = complex(f(complex(a, b)))
        assert abs(got - want) <= 1e-15 * max(1.0, abs(want)), (a, b, got, want)
        assert np.copysign(1.0, got.imag) == np.copysign(1.0, want.imag), (a, b, got, want)


def test_a_complex_function_with_a_square_root_builds() -> None:
    s = Square()
    build(scene_of(ApplyComplexFunction(lambda z: np.sqrt(z + 3.0), s), adds=[s]))


# -- the depth read after a warp on a turned node ------------------------------------------
@pytest.mark.parametrize(("axis", "refused"), [((1.0, 0.0, 0.0), True), ((0.0, 0.0, 1.0), False)],
                         ids=["turned about RIGHT: refused", "turned about OUT: builds"])
def test_a_depth_read_after_a_warp_on_a_turned_node(axis, refused) -> None:
    s = Square()
    scene = scene_of(Rotate(s, 0.4, axis=axis, run_time=1 / 3), ApplyPointwiseFunction(W.bend, s, run_time=1),
                     Homotopy(W.sink, s, run_time=1), adds=[s])
    if refused:
        with pytest.raises(NotImplementedError, match="reads z, and ApplyPointwiseFunction warps.*turned out"):
            build(scene)
    else:
        build(scene)


def test_the_controls_build_packages_the_engine_accepts(pld_ir, tmp_path) -> None:
    scene, _ = _with_tracker(lambda s, k: PhaseFlow(_field(k), s), beside=False)
    build(scene, pld_ir, tmp_path)
    s = Square().shift(OUT)
    build(scene_of(ApplyPointwiseFunction(lambda p: p + RIGHT, s, run_time=1), adds=[s]), pld_ir, tmp_path)
    flows = [PhaseFlow(W.current, _smoothing(True)) for _ in range(2)]
    build(scene_of(LaggedStart(*flows, lag_ratio=0.0), adds=[f.mobject for f in flows]), pld_ir, tmp_path)
    flows = [PhaseFlow(W.current, _smoothing(False)) for _ in range(2)]
    build(scene_of(LaggedStart(*flows, lag_ratio=0.5), adds=[f.mobject for f in flows]), pld_ir, tmp_path)
    s = Square()
    build(scene_of(Rotate(s, 0.4, run_time=1 / 3), ApplyPointwiseFunction(W.bend, s, run_time=1),
                   Homotopy(W.sink, s, run_time=1), adds=[s]), pld_ir, tmp_path)
    s = Square()
    build(scene_of(ApplyComplexFunction(lambda z: np.sqrt(z + 3.0), s), adds=[s]), pld_ir, tmp_path)


# -- a field that reads the flow's own geometry, or a channel nothing writes ---------------
def _reading(source_of):
    """A flow of a square at x = 1 whose x velocity is `source_of(square).live.get_x()`."""
    from palladion import Circle

    s, other = Square().shift(RIGHT), Circle().shift((0.0, 2.0, 0.0))
    src = source_of(s, other)
    flow = PhaseFlow(lambda p: np.array([src.live.get_x(), 0.0, 0.0]), s)
    return s, other, flow


@pytest.mark.parametrize("source_of", [lambda s, o: s, lambda s, o: VGroup(s, o)],
                         ids=["its own centre", "a group that holds it"])
def test_a_field_that_reads_the_geometry_the_flow_writes_is_refused(source_of) -> None:
    """Manim's x velocity is the square's centre at each step (from x = 1 it ends at
    2.674 after 30 steps); one value for every step would end at 2."""
    s, other, flow = _reading(source_of)
    with pytest.raises(NotImplementedError, match="may change while the flow plays.*stepped bake"):
        build(scene_of(flow, adds=[s, other]))


def test_a_field_that_reads_a_shape_the_flow_does_not_move_builds() -> None:
    s, other, flow = _reading(lambda s, o: o)
    build(scene_of(flow, adds=[s, other]))


def test_a_field_reads_only_the_channel_it_depends_on() -> None:
    """A fade of the circle beside the flow changes its opacity, not the centre the field
    reads: it builds. A shift of the circle beside it is refused."""
    from palladion import FadeIn

    s, other, flow = _reading(lambda s, o: o)
    build(scene_of(Parallel(flow, FadeIn(other, run_time=1)), adds=[s]))
    s, other, flow = _reading(lambda s, o: o)
    with pytest.raises(NotImplementedError, match="may change while the flow plays"):
        build(scene_of(Parallel(flow, other.animate(run_time=1).shift(RIGHT)), adds=[s, other]))


def test_a_field_that_reads_a_box_being_revealed_is_refused() -> None:
    """A reveal writes the path's trim, not its geometry, and still moves its box: Manim's
    centre of a line from x = 0 to 2 goes from 0 to 1 over its Create. A field reading it
    beside the reveal is refused; the fade beside it (above) builds."""
    from palladion import Create, Line

    s, line = Square(), Line((0.0, 2.0, 0.0), (2.0, 2.0, 0.0))
    flow = PhaseFlow(lambda p: np.array([line.live.get_x(), 0.0, 0.0]), s)
    with pytest.raises(NotImplementedError, match="may change while the flow plays"):
        build(scene_of(Parallel(Create(line, run_time=1), flow), adds=[s]))
    s, line = Square(), Line((0.0, 2.0, 0.0), (2.0, 2.0, 0.0))
    flow = PhaseFlow(lambda p: np.array([line.live.get_x(), 0.0, 0.0]), s)
    build(scene_of(Create(line, run_time=1), flow, adds=[s]))


def test_the_last_controls_build_packages_the_engine_accepts(pld_ir, tmp_path) -> None:
    from palladion import FadeIn

    s, other, flow = _reading(lambda s, o: o)
    build(scene_of(flow, adds=[s, other]), pld_ir, tmp_path)
    s, other, flow = _reading(lambda s, o: o)
    build(scene_of(Parallel(flow, FadeIn(other, run_time=1)), adds=[s]), pld_ir, tmp_path)
