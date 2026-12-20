"""The halfway crossing is between 22 and 23, not just near half a disk."""

import math
from pathlib import Path
import runpy

import numpy as np

from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401

from palladion.chart.tests.test_pie import area


def test_match_probability_at_each_hold(release, pld_ir, tmp_path):
    source = Path(__file__).resolve().parents[4] / "examples/birthday/scene.py"
    ev = _run(runpy.run_path(str(source))["build"](), tmp_path, pld_ir)
    for i, people in enumerate((10, 22, 23, 40)):
        f = 84 * i + 18
        share = area(ev.points("birthday.slice.Match", f))
        rest = area(ev.points("birthday.slice.No match", f))
        p = 1 - math.perm(365, people) / 365**people
        assert (share > rest) == (people >= 23)
        np.testing.assert_allclose(share / (share + rest), p, atol=3e-6)
