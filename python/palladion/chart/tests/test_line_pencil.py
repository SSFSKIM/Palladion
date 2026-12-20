"""The animated line and its dual point must describe the same equation."""

from pathlib import Path
import runpy

import numpy as np
import pytest

from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401


@pytest.mark.parametrize("through,seconds", [((4, 6), 2.5), ((3, 5), 1.5)])
def test_incidence_under_revision(release, tmp_path, pld_ir, through, seconds):
    source = Path(__file__).resolve().parents[4] / "examples/line_pencil/scene.py"
    build = runpy.run_path(str(source))["build"]
    ev = _run(build(through=through, seconds=seconds), tmp_path, pld_ir)
    n = int(30 * seconds)
    assert len(ev.frames) == 90 + 2*n + 1  # evaluate includes the terminal pose
    # Linear maps preserve ratios, so neither test needs the chart's scale
    # functions or coordinate conversions, even after both axes are resized.
    slopes = {"A": (-1, -.25, .5), "B": (.5, 1.25, .75), "C": (1.25, .25, -1)}
    # A starts at slope -1. This reference keeps the check independent
    # of the chosen tick step and catches a swap of two lines at a crossing.
    a, b = ev.points("graph.line.A", 0)[[0, -1]]
    rise = a[1] - b[1]
    assert rise > 0
    for f in range(len(ev.frames)):
        i = int(f >= 54 + n)
        u = min(1, max(0, (f - (54 + n if i else 30)) / n))
        common = ev.points("common", f).mean(0)
        lo, hi = ev.points("dual", f)[[0, -1]]
        for key, m in slopes.items():
            start, end = ev.points("graph.line." + key, f)[[0, -1]]
            np.testing.assert_allclose(start + (end - start) * through[0] / 8, common, atol=1e-6)
            slope = (1 - u) * m[i] + u * m[i+1]
            assert end[1] - start[1] == pytest.approx(slope * rise, abs=1e-6)
            point = ev.points("space.mark." + key, f).mean(0)
            np.testing.assert_allclose(point, lo + (hi - lo) * ((slope + 1) / 2.25), atol=1e-6)
