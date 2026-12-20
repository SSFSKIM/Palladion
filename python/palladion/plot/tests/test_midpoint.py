"""The midpoint rule: check the actual rectangles and the moving proof pieces."""

from pathlib import Path
import runpy

import numpy as np
import pytest

from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401


def area(points):
    # The path reader expands straight edges to cubics, but not the
    # final Close edge. Include it in the shoelace sum.
    x, y = np.vstack((points[0], points[3::4]))[:, :2].T
    return .5 * abs(x @ np.roll(y, 1) - y @ np.roll(x, 1))


@pytest.mark.parametrize("count,slope", [(4, 1.), (5, .75)])
def test_each_midpoint_surplus_fills_its_own_deficit(count, slope, release, pld_ir, tmp_path):
    script = Path(__file__).resolve().parents[4] / "examples/midpoint/scene.py"
    ev = _run(runpy.run_path(str(script))["build"](count=count, slope=slope), tmp_path, pld_ir)
    start, end = ev.spans["tilt"]
    turn, done = ev.spans["turn"]
    assert start < end <= turn < done
    dx = 4 / count
    # Axes cover [0,4] × [0,5] in a 10 × 5 box, with origin (-5,-3).
    for f in range(len(ev.frames)):
        t = np.clip((f - start) / (end - start), 0., 1.)
        m = .25 + (slope - .25) * t*t*(3 - 2*t)
        total = 0.
        for i in range(count):
            left = -5 + 2.5*i*dx
            right = left + 2.5*dx
            mid = (left + right) / 2
            y = -2 + m*dx*(i+.5)
            rect = ev.points(f"strip{i}", f)
            total += area(rect)
            np.testing.assert_allclose([rect.min(0), rect.max(0)], [[left, -3, 0], [right, y, 0]], atol=2e-6)
            # A half-turn around the sample takes the excess above the
            # line to the gap below it, without changing area in transit.
            piece = ev.points(f"piece{i}", f)
            assert area(piece) == pytest.approx(2.5*m*dx*dx/8, abs=2e-6)
            if f <= turn or f >= done:
                edge = left if f <= turn else right
                tip = y + (-1 if f <= turn else 1) * m*dx/2
                for target in ((mid, y), (edge, y), (edge, tip)):
                    assert np.linalg.norm(piece[:, :2] - target, axis=1).min() < 2e-6
        assert total / 2.5 == pytest.approx(4 + 8*m, abs=3e-6)
