"""The tracer's velocity agrees with the displayed field through a signed revision."""

import math
from pathlib import Path
import runpy

import numpy as np
import pytest

from palladion.animation.tests.conftest import pld_ir as executable  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401


@pytest.mark.parametrize("gain,seconds", [(.4, 8), (-.25, 5)])
def test_one_turn(release, executable, tmp_path, gain, seconds):
    src = Path(__file__).resolve().parents[4] / "examples/orbit/scene.py"
    scene = runpy.run_path(str(src))["build"](gain=gain, seconds=seconds)
    ev = _run(scene, tmp_path, executable)
    center = np.array([-3., 0.])
    # Integrate the radial equation in angle; the tangential term advances
    # the angle by exactly one radian per unit of the independent variable.
    for i in range(seconds * 30 + 1):
        angle = i * math.tau / (seconds * 30)
        radius = 1.7 * math.exp(gain * math.sin(angle))
        xy = radius * np.array([math.cos(angle), math.sin(angle)])
        actual = ev.points("tracer", i).mean(0)[:2] - center
        np.testing.assert_allclose(actual, xy, atol=1/135)
        # Compare the live arrow at a fixed sample and the one following
        # the orbit. Screen length encodes speed nonlinearly; compare directions.
        for start, key in (((1.5, 0.), "wind.at.1.5,0.0"), (xy, "velocity")):
            x, y = start
            a = gain * math.cos(angle)
            v = np.array([a*x-y, x+a*y])
            points = ev.points(key, i)[:, :2] - center - start
            tip = points[np.argmax(np.linalg.norm(points, axis=1))]
            np.testing.assert_allclose(tip / np.linalg.norm(tip), v / np.linalg.norm(v), atol=2e-5)
