"""An area-preserving matrix and a label that stays clear of the whole sweep."""

from pathlib import Path
import runpy

import numpy as np
import pytest

from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.chart.tests.test_pie import area


@pytest.mark.parametrize("shear", [1.4, .25])
def test_the_area_label_responds_to_the_actual_shear(shear, release, pld_ir, tmp_path):
    src = Path(__file__).resolve().parents[4] / "examples/shear/scene.py"
    scene = runpy.run_path(str(src))["build"](shear=shear)
    ev = _run(scene, tmp_path, pld_ir)
    first, peak = ev.spans["shear"]
    back, settled = ev.spans["restore"]
    _, end = ev.spans["place"]

    def ink_origin(f):
        return np.array([float.fromhex(x) for x in ev.node("area", f)["world"][12:14]])

    start = ev.points("badge", 0).mean(0)[:2]
    for f in range(end+1):
        t = np.clip((f-first)/(peak-first), 0., 1.) - np.clip((f-back)/(settled-back), 0., 1.)
        u = t*t*(3.-2.*t)
        shape = ev.points("panel", f)
        assert area(shape) == pytest.approx(12., rel=1e-6)
        assert shape[:, 0].max() == pytest.approx(3*shear*u, abs=1.e-5)
        # The central slice actually moves by the matrix; it must
        # stay on the panel and keep its length in the reverse motion.
        mid = ev.points("section", f)
        left = -4. + 1.5 * shear * u
        np.testing.assert_allclose(mid[[0, -1], :2], [[left, 0.], [left + 4., 0.]], atol=1.e-5)
        badge = ev.points("badge", f).mean(0)[:2]
        np.testing.assert_allclose(ink_origin(f) - ink_origin(0), badge - start, atol=1.e-5)
        # The first choice alongside the rectangle is safe only for the
        # smaller shear. Both versions can use it after the return.
        if f <= settled or f == end:
            assert badge[1] == pytest.approx(-2.25 if shear > 1 and f <= settled else 0., abs=1.e-5)
