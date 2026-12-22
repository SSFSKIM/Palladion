"""The midpoint rule: the drawn line, the rectangles, the black cutouts and the turning
triangles are measured on the built frames, each against the line as drawn."""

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


def has(points, *targets):
    for x, y in targets:
        assert np.linalg.norm(points[:, :2] - (x, y), axis=1).min() < 2e-6, (x, y)


def smooth(t):
    t = np.clip(t, 0., 1.)
    return t*t*(3 - 2*t)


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
        m = .25 + (slope - .25) * smooth((f - start) / (end - start))
        # The line as drawn: a straight segment from x=-5 to 5, read back at any x.
        assert ev.visible("line", f)
        drawn = ev.points("line", f)[:, :2]
        np.testing.assert_allclose(drawn[:, 1], -3 + 1 + m*(drawn[:, 0] + 5)/2.5, atol=2e-6)
        assert (drawn[:, 0].min(), drawn[:, 0].max()) == pytest.approx((-5, 5), abs=2e-6)
        line = lambda x: np.interp(x, *drawn[np.argsort(drawn[:, 0])].T)
        # Clockwise by up to a half-turn, by the animation's own smoothstep.
        theta = -np.pi * smooth((f - turn) / (done - turn))
        spin = np.array([[np.cos(theta), -np.sin(theta)], [np.sin(theta), np.cos(theta)]])
        under = 0.
        for i in range(count):
            left = -5 + 2.5*i*dx
            right = left + 2.5*dx
            mid = (left + right) / 2
            top = line(mid)
            assert top == pytest.approx(-2 + m*dx*(i+.5), abs=2e-6)
            rect = ev.points(f"strip{i}", f)
            np.testing.assert_allclose([rect.min(0), rect.max(0)], [[left, -3, 0], [right, top, 0]], atol=2e-6)
            # The edge between neighbouring strips stands on the line.
            if i:
                has(ev.points(f"edge{i}", f), (left, -3), (left, line(left)))
                assert ev.visible(f"edge{i}", f)
            # The cutout is the triangle of rectangle above the line, left of the sample.
            cut = ev.points(f"cut{i}", f)
            has(cut, (mid, top), (left, top), (left, line(left)))
            assert area(cut) == pytest.approx(2.5*m*dx*dx/8, abs=2e-6)
            assert ev.visible(f"cut{i}", f) and ev.style(f"cut{i}", f)[:4] == pytest.approx([0, 0, 0, 1])
            # The piece starts on the cutout and turns rigidly about the sample.
            piece = ev.points(f"piece{i}", f)
            assert area(piece) == pytest.approx(area(cut), abs=2e-6)
            if f < done:
                has(piece, *((mid, top) + spin @ (x - mid, y - top) for x, y in ((left, top), (left, line(left)))))
            else:
                has(piece, (right, top), (right, line(right)))
            has(piece, (mid, top))
            if f >= done:
                # With the cutout removed, rectangle and piece fill the strip under the line.
                fill = area(rect) - area(cut) + area(piece)
                assert fill == pytest.approx((3 + (line(left) + line(right)) / 2) * 2.5*dx, abs=3e-6)
                under += fill
        if f >= done:
            assert under / 2.5 == pytest.approx(4 + 8*m, abs=3e-6)
