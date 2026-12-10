"""Every refusal of M4's warps beside the nearest form that must still build (V5, M4): each
row is a refused form, which raises naming why, and its control, the legitimate form
nearest to it, which builds a package (`Scene.to_wire`, and the engine's `pld-ir build`
where it is available). A refusal checked without its control could be refusing more
than it names."""

from __future__ import annotations

import math
import subprocess

import numpy as np
import pytest

from palladion import (ApplyComplexFunction, ApplyMatrix, ApplyPointwiseFunction, ApplyPointwiseFunctionToCenter,
                       ApplyWave, ComplexHomotopy, Group, Homotopy, PhaseFlow, ReplacementTransform, Square, VGroup)
from palladion import expr as X
from palladion.timeline import LaggedStart, Scene, Sequential, Wait

from ._warp_functions import H, W


def build(animation, pld_ir: str | None = None, tmp=None) -> None:
    """`animation` played alone, handed over (`to_wire`), and with `pld_ir` built into a
    package by the engine."""
    s = Scene(fps=30)
    s.add(*[a.mobject for a in getattr(animation, "animations", [animation])])
    s.timeline = Sequential(animation, Wait(1 / 30))
    wire = s.to_wire()
    if pld_ir is not None:
        built(wire, pld_ir, tmp)


def built(wire: bytes, pld_ir: str, tmp) -> None:
    """`pld-ir build` of `wire` succeeds."""
    path = tmp / "scene.wire"
    path.write_bytes(wire)
    p = subprocess.run([pld_ir, "build", str(path), "-o", str(tmp / "scene.pldn")], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr


def square(**attrs):
    s = Square()
    for k, v in attrs.items():
        setattr(s, k, v)
    return s


def vgroup(**attrs):
    """A VGroup of one square, the group's settings `attrs`."""
    g = VGroup(Square())
    for k, v in attrs.items():
        setattr(g, k, v)
    return g


def smoothed():
    return square(make_smooth_after_applying_functions=True)


def flows(group, count=2, **kwargs):
    """`count` PhaseFlows of 1 s, on squares side by side, in `group`."""
    return group(*[PhaseFlow(W.current, Square().shift((2.0 * i, 0.0, 0.0))) for i in range(count)], **kwargs)


def morph(f):
    s = smoothed()
    return ReplacementTransform(s, s.copy().apply_function(f), run_time=1)


ONE = {"run_time": 1}
# (id: the check, refused form, control form, exception, what the refusal names)
ROWS = [
    # _warp.py: keeps_z, each class that traces a map
    ("keeps_z: Homotopy", lambda: Homotopy(H.lift, Square()), lambda: Homotopy(H.bend, Square(), **ONE),
     NotImplementedError, "moves z"),
    ("keeps_z: ApplyPointwiseFunction", lambda: ApplyPointwiseFunction(W.lift, Square()),
     lambda: ApplyPointwiseFunction(W.tilt, Square(), **ONE), NotImplementedError, "moves z"),
    ("keeps_z: PhaseFlow", lambda: PhaseFlow(W.climb, Square()), lambda: PhaseFlow(W.seep, Square()),
     NotImplementedError, "moves z"),
    # _warp.py: member_smooths
    ("handle factor", lambda: Homotopy(H.bend, square(pre_function_handle_to_anchor_scale_factor=0.001), **ONE),
     lambda: Homotopy(H.bend, square(pre_function_handle_to_anchor_scale_factor=0.01), **ONE),
     NotImplementedError, r"0\.001 of their distance"),
    # _warp.py: receiver_smooths, the settings of the subject a flow or a transform maps
    ("receiver: a Group under PhaseFlow", lambda: PhaseFlow(W.current, Group(Square())),
     lambda: PhaseFlow(W.current, VGroup(Square())), NotImplementedError, "not a VMobject.*VGroup"),
    ("receiver: a Group under a map that is not affine",
     lambda: ApplyPointwiseFunction(W.bend, Group(Square()), **ONE),
     lambda: ApplyMatrix([[1.0, 0.5], [0.0, 1.0]], Group(Square()), **ONE), NotImplementedError,
     "not a VMobject.*VGroup"),
    ("receiver: a handle factor",
     lambda: PhaseFlow(W.current, vgroup(pre_function_handle_to_anchor_scale_factor=0.001)),
     lambda: PhaseFlow(W.current, VGroup(square(pre_function_handle_to_anchor_scale_factor=0.001))),
     NotImplementedError, r"0\.001 of their distance"),
    # movement_warp.py
    ("Homotopy: not callable", lambda: Homotopy("shear", Square()), lambda: Homotopy(H.shear, Square(), **ONE),
     TypeError, r"\(x, y, z, t\) -> \(x', y', z'\)"),
    ("Homotopy: a Python branch on t", lambda: Homotopy(H.wave, Square()),
     lambda: Homotopy(lambda x, y, z, t: (x, y + np.where(t <= 0.25, t, 0.25) * np.sin(x), z), Square(), **ONE),
     TypeError, "cannot be traced.*np.where"),
    ("Homotopy: math on a traced value", lambda: Homotopy(lambda x, y, z, t: (x + math.sin(t), y, z), Square()),
     lambda: Homotopy(lambda x, y, z, t: (x + np.sin(t), y, z), Square(), **ONE), TypeError, "cannot be traced"),
    ("Homotopy: two components", lambda: Homotopy(lambda x, y, z, t: (x, y), Square()),
     lambda: Homotopy(lambda x, y, z, t: (x, y, z), Square(), **ONE), ValueError, r"gives a point \(x', y', z'\)"),
    ("Homotopy: apply_function_kwargs", lambda: Homotopy(H.shear, Square(), apply_function_kwargs={"about": 0}),
     lambda: Homotopy(H.shear, Square(), apply_function_kwargs={"about_point": (1.0, 0.0, 0.0)}, **ONE),
     TypeError, "about_point, about_edge"),
    # homotopies.py, _complex.py
    ("ComplexHomotopy: not callable", lambda: ComplexHomotopy(1j, Square()),
     lambda: ComplexHomotopy(W.spin, Square(), **ONE), TypeError, r"\(z, t\) -> w"),
    ("Traced: a Python branch on ==", lambda: ComplexHomotopy(lambda z, t: z if z == 0 else z * (1 + t), Square()),
     lambda: ComplexHomotopy(lambda z, t: z * (1 + t * X.where(z == 0, 0.0, 1.0)), Square(), **ONE),
     TypeError, r"bool\(\).*np.where"),
    ("Traced: a Python branch on !=", lambda: ComplexHomotopy(lambda z, t: z * (1 + t) if z != 0 else z, Square()),
     lambda: ComplexHomotopy(lambda z, t: z * (1 + t * X.where(z != 0, 1.0, 0.0)), Square(), **ONE),
     TypeError, r"bool\(\).*np.where"),
    ("Traced: an order of complex values", lambda: ComplexHomotopy(lambda z, t: z * (1 + t * (z < 1)), Square()),
     lambda: ComplexHomotopy(lambda z, t: z * (1 + X.where(t < 0.5, t.real, 0.5)), Square(), **ONE),
     TypeError, "complex numbers have no order"),
    ("Traced: a value that is not a number", lambda: ComplexHomotopy(lambda z, t: z + [t], Square()),
     lambda: ComplexHomotopy(lambda z, t: z + t, Square(), **ONE), TypeError, "list is not a number"),
    ("Traced: a numpy function with no traced form", lambda: ComplexHomotopy(lambda z, t: z + t * np.tan(z), Square()),
     lambda: ComplexHomotopy(lambda z, t: z + t * np.sin(z), Square(), **ONE), TypeError,
     "numpy.tan has no traced form"),
    ("Traced: a result that is not a number", lambda: ApplyComplexFunction(lambda z: "w", Square()),
     lambda: ApplyComplexFunction(lambda z: 2.0, Square()), TypeError, "returned str"),
    ("ApplyWave: a direction of 2 numbers", lambda: ApplyWave(Square(), direction=(0.0, 1.0)),
     lambda: ApplyWave(Square(), direction=(0.0, 1.0, 0.0)), ValueError, "vector of 3 numbers"),
    ("ApplyWave: a direction out of the plane", lambda: ApplyWave(Square(), direction=(0.0, 1.0, 1.0)),
     lambda: ApplyWave(Square(), direction=(1.0, 1.0, 0.0)), NotImplementedError, "moves z"),
    ("ApplyWave: ripples", lambda: ApplyWave(Square(), ripples=1.5), lambda: ApplyWave(Square(), ripples=3),
     ValueError, "whole number of at least 1"),
    ("ApplyWave: an untraceable wave_func", lambda: ApplyWave(Square(), wave_func=lambda t: t if t < 0.5 else 1 - t),
     lambda: ApplyWave(Square(), wave_func=lambda t: np.where(t < 0.5, t, 1 - t)), TypeError,
     r"wave_func cannot be traced.*bool\(\)"),
    # pointwise.py
    ("ApplyPointwiseFunction: not callable", lambda: ApplyPointwiseFunction(None, Square()),
     lambda: ApplyPointwiseFunction(W.bend, Square(), **ONE), TypeError, "maps a point to a point"),
    ("ApplyPointwiseFunction: a Python branch",
     lambda: ApplyPointwiseFunction(lambda p: p if p[0] > 0 else -p, Square()),
     lambda: ApplyPointwiseFunction(lambda p: np.array([np.where(p[0] > 0, p[0], -p[0]), p[1], p[2]]), Square(),
                                    **ONE), TypeError,
     r"cannot be traced.*bool\(\).*ReplacementTransform"),
    ("ApplyPointwiseFunction: two coordinates", lambda: ApplyPointwiseFunction(lambda p: p[:2], Square()),
     lambda: ApplyPointwiseFunction(lambda p: p, Square(), **ONE), ValueError, "point of 3 coordinates"),
    ("path_arc: not a number", lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc="wide"),
     lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc=X.const(0.8), **ONE), TypeError,
     "number or an expression"),
    ("path_arc_axis: 2 numbers",
     lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc=0.8, path_arc_axis=(0.0, 1.0)),
     lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc=0.8, path_arc_axis=(0.0, 0.0, -1.0), **ONE),
     ValueError, "vector of 3 numbers"),
    ("path_arc_axis: not finite",
     lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc=0.8, path_arc_axis=(0.0, 0.0, math.inf)),
     lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc=0.8, path_arc_axis=(0.0, 0.0, 2.0), **ONE),
     ValueError, "3 finite numbers"),
    ("path_arc_axis: out of the plane", lambda: ApplyComplexFunction(W.quarter, Square(), path_arc=1,
                                                                      path_arc_axis=(1, 0, 0)),
     lambda: ApplyComplexFunction(W.quarter, Square(), path_arc=1, path_arc_axis=(0, 0, X.const(-1.0))),
     NotImplementedError, "leaves the plane.*0 by their form"),
    ("path_arc_axis: read only off the straight path",
     lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc=0.8, path_arc_axis=(1.0, 0.0, 0.0), **ONE),
     lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc=0, path_arc_axis=(1.0, 0.0, 0.0), **ONE),
     NotImplementedError, "leaves the plane"),
    ("path_func", lambda: ApplyPointwiseFunction(W.bend, Square(), path_func=lambda a, b, t: a),
     lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc=1.0, **ONE), NotImplementedError, "give path_arc"),
    ("path_arc_centers", lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc=1, path_arc_centers=(0, 0, 0)),
     lambda: ApplyPointwiseFunction(W.bend, Square(), path_arc=1, **ONE), NotImplementedError, "give path_arc"),
    ("replace_mobject_with_target_in_scene",
     lambda: ApplyPointwiseFunction(W.bend, Square(), replace_mobject_with_target_in_scene=True),
     lambda: ApplyPointwiseFunction(W.bend, Square(), replace_mobject_with_target_in_scene=False, **ONE),
     NotImplementedError, "replace_mobject_with_target_in_scene"),
    ("a member that smooths after functions", lambda: ApplyPointwiseFunction(W.bend, smoothed(), **ONE),
     lambda: morph(W.bend), NotImplementedError, "make_smooth_after_applying_functions.*ReplacementTransform"),
    ("ApplyComplexFunction: not callable", lambda: ApplyComplexFunction(2.0, Square()),
     lambda: ApplyComplexFunction(W.quarter, Square()), TypeError, "maps a complex number to one"),
    ("ApplyComplexFunction: complex() of a part", lambda: ApplyComplexFunction(lambda z: complex(z) * 2, Square()),
     lambda: ApplyComplexFunction(lambda z: z * 2, Square()), TypeError, r"cannot be traced.*complex\(\)"),
    ("ApplyMatrix: a z row that moves z", lambda: ApplyMatrix([[1, 0, 0], [0, 1, 0], [0, 0, 2]], Square(),
                                                              about_point=(0, 0, 1)),
     lambda: ApplyMatrix([[1, 0, 0], [0, 1, 0], [0, 0, 2]], Square(), about_point=(1, 0, 0), **ONE),
     NotImplementedError, r"moves z.*\(0, 0, m\) about a point at z = 0"),
    ("ApplyMatrix: bad dimensions", lambda: ApplyMatrix([[1, 0, 0], [0, 1, 0]], Square()),
     lambda: ApplyMatrix([[1, 0], [0.5, 1]], Square(), **ONE), ValueError, "Matrix has bad dimensions"),
    ("ApplyPointwiseFunctionToCenter: not callable", lambda: ApplyPointwiseFunctionToCenter(None, Square()),
     lambda: ApplyPointwiseFunctionToCenter(W.toward, Square(), **ONE), TypeError, "maps a point to a point"),
    ("ApplyPointwiseFunctionToCenter: path_arc", lambda: ApplyPointwiseFunctionToCenter(W.toward, Square(), path_arc=1),
     lambda: ApplyPointwiseFunctionToCenter(W.toward, Square(), path_arc=0, **ONE), NotImplementedError,
     "give no path_arc"),
    # phaseflow.py
    ("PhaseFlow: a loop of the field over the point",
     lambda: PhaseFlow(lambda p: np.array([X.summation(3, lambda k: 0.1 * (k + 1) * p[1]), -p[0], 0.0]), Square()),
     lambda: PhaseFlow(lambda p: np.array([p[1] + X.summation(3, lambda k: 0.1 * k), -p[0], 0.0]), Square()),
     NotImplementedError, r"holds a loop.*body reads the point.*Python's own loop"),
    ("PhaseFlow: a loop of the field over the point, by expr.loop",
     lambda: PhaseFlow(lambda p: np.array([X.loop(2, 0.0, lambda k, s: s + 0.3 * p[1]), -p[0], 0.0]), Square()),
     lambda: PhaseFlow(lambda p: np.array([X.loop(2, p[1], lambda k, s: 0.5 * s), -p[0], 0.0]), Square()),
     NotImplementedError, r"holds a loop.*body reads the point"),
    ("PhaseFlow: not callable", lambda: PhaseFlow(None, Square()), lambda: PhaseFlow(W.current, Square()),
     TypeError, "maps a point to a velocity"),
    ("PhaseFlow: a Python branch", lambda: PhaseFlow(lambda p: p if p[0] > 0 else -p, Square()),
     lambda: PhaseFlow(lambda p: np.array([np.where(p[0] > 0, p[1], -p[1]), -p[0], 0.0]), Square()), TypeError,
     r"cannot be traced.*bool\(\).*stepped bake"),
    ("PhaseFlow: two coordinates", lambda: PhaseFlow(lambda p: p[:2], Square()),
     lambda: PhaseFlow(lambda p: np.array([p[1], -p[0], 0.0]), Square()), ValueError, "velocity of 3 coordinates"),
    ("PhaseFlow: an elastic run time", lambda: PhaseFlow(W.current, Square(), run_time=(1, 2)),
     lambda: PhaseFlow(W.current, Square(), run_time=2), ValueError, "elastic run time"),
    ("PhaseFlow: a group whose run time is not whole frames", lambda: flows(LaggedStart, lag_ratio=0.25),
     lambda: flows(LaggedStart, 3, lag_ratio=0.25), ValueError, r"LaggedStart's run time of 5/4 s is not whole frames"),
    ("PhaseFlow: part of a frame", lambda: PhaseFlow(W.current, Square(), run_time=1.01),
     lambda: PhaseFlow(W.current, Square(), run_time=1.1), ValueError, "not whole frames at 30 fps"),
]


@pytest.mark.parametrize(("refused", "control", "error", "names"), [r[1:] for r in ROWS], ids=[r[0] for r in ROWS])
def test_the_refused_form_raises_naming_why_and_the_nearest_legitimate_form_builds(refused, control, error,
                                                                                    names) -> None:
    with pytest.raises(error, match=names):
        build(refused())
    build(control())


@pytest.mark.parametrize("refused", [r[1] for r in ROWS if "loop of the field" in r[0]],
                         ids=[r[0] for r in ROWS if "loop of the field" in r[0]])
def test_a_fields_loop_over_the_point_is_refused_at_the_authors_line(refused) -> None:
    """Refused when the PhaseFlow is made, not later at the compile."""
    with pytest.raises(NotImplementedError, match="holds a loop"):
        refused()


def test_a_field_closing_over_a_finished_loops_index_is_not_named_a_loop_over_the_point() -> None:
    """The probe tries only the substitution: a field with no loop of its own is never
    told it has one, whatever else in it the flow's compile refuses later."""
    saved = []
    X.loop(1, 0.0, lambda k, s: (saved.append(k), s)[1])
    try:
        PhaseFlow(lambda p: np.array([p[1] + saved[0], -p[0], 0.0]), Square())
    except NotImplementedError as e:
        assert "holds a loop" not in str(e)
    except Exception:
        pass


@pytest.mark.parametrize("control", [r[2] for r in ROWS], ids=[r[0] for r in ROWS])
def test_the_nearest_legitimate_form_builds_a_package_the_engine_accepts(control, pld_ir, tmp_path) -> None:
    build(control(), pld_ir, tmp_path)


def test_a_homotopy_that_never_reads_its_progress_builds_under_any_rate() -> None:
    """A map of (x, y, z, t) that reads no t: its progress is never substituted, so a rate
    whose value is a boolean builds, as it did before the warps used C1's substitute."""
    from palladion import Homotopy

    build(Homotopy(lambda x, y, z, t: (x + 1, y, z), Square(), rate_func=lambda t: t >= 0.5))
