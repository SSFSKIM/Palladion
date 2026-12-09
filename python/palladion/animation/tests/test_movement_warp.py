"""Manim's `Homotopy` against evaluation of the built package (`golden.py`; V5's warp
pilot), and what it refuses."""

from __future__ import annotations

import importlib.util

import numpy as np
import pytest

from palladion import Homotopy, Square
from palladion.timeline import Scene, Sequential, Wait

from . import golden

CASES = golden.load("v5_movement_warp")
_spec = importlib.util.spec_from_file_location("v5_homotopies", golden.PARITY / "generators" / "_v5_homotopies.py")
H = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(H)


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, extra=H.namespace())


def test_a_subject_moved_and_turned_earlier_is_warped_from_where_it_then_stands(pld_ir, tmp_path) -> None:
    """The warp captures the geometry at its start: a square moved and turned on the
    timeline (a turn of its node's transform, not of its points) is warped as Manim warps
    the square moved and turned before the play."""
    case = next(c for c in CASES if c["name"] == "a bend of a square moved and turned before it")
    s = Square(side_length=1.5)
    s.node.key = "s"
    scene = Scene(fps=30)
    scene.add(s)
    move = s.animate(run_time=10 / 30).shift((0.5, 0.25, 0.0)).rotate(0.6)
    scene.timeline = Sequential(move, Homotopy(H.bend, s, run_time=1), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    expected = golden.decode(case["points"][0])
    for k in range(case["frames"] + 1):
        np.testing.assert_allclose(ev.points("s", 10 + k), expected[k], rtol=0, atol=golden.TOL, err_msg=f"frame {k}")


def test_a_homotopy_that_cannot_be_traced_is_refused_with_the_reason() -> None:
    """Manim's own example branches on `t`: it is refused at the author's line, naming
    the tracer's reason, and never sampled."""
    with pytest.raises(TypeError, match=r"cannot be traced into the warp's map.*domain parameter.*stepped bake of the "
                                        r"points, which does not exist yet"):
        Homotopy(H.wave, Square())
    import math

    with pytest.raises(TypeError, match="cannot be traced"):
        Homotopy(lambda x, y, z, t: (x + math.sin(t), y, z), Square())


def test_a_homotopy_that_moves_z_is_refused() -> None:
    with pytest.raises(NotImplementedError, match="moves z"):
        Homotopy(H.lift, Square())


def test_apply_function_kwargs_are_manims_keywords() -> None:
    Homotopy(H.shear, Square(), apply_function_kwargs={"about_point": (1.0, 0.0, 0.0)})
    with pytest.raises(TypeError, match="about_point, about_edge"):
        Homotopy(H.shear, Square(), apply_function_kwargs={"about": (1.0, 0.0, 0.0)})


def test_the_defaults_are_manims() -> None:
    from palladion.rate import smooth

    h = Homotopy(H.shear, Square())
    assert (h.run_time, h.rate_func, h.lag_ratio, h.apply_function_kwargs) == (3, smooth, 0.0, {})


def test_a_homotopy_that_reads_a_tracker_puts_the_tracker_in_the_package(pld_ir, tmp_path) -> None:
    """The map reads a tracker only inside the author's function: the read reaches the
    package with the warp, and the frames are the shear's at the tracker's value."""
    from palladion import ValueTracker

    k = ValueTracker(0.6)

    def tracked(x, y, z, t):
        return (x + k.get_value() * t * y, y, z)

    case = next(c for c in CASES if c["name"] == "a shear of a square by the defaults: three seconds, smooth")
    golden.compare(case, pld_ir, tmp_path, extra={"homotopy_shear": lambda: tracked})


def test_the_authors_function_runs_once(pld_ir, tmp_path) -> None:
    """Traced once when the animation is written; each member's progress is bound into
    the traced map, so the function is not called again per member."""
    calls = []

    def counted(x, y, z, t):
        calls.append(t)
        return H.bend(x, y, z, t)

    case = next(c for c in CASES if c["name"] == "a group under a lag")
    golden.compare(case, pld_ir, tmp_path, extra={"homotopy_bend": lambda: counted})
    assert len(calls) == 1
