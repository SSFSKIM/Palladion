"""Follow a function into its linear approximation; check the rendered view."""

import json
import math
from pathlib import Path
import runpy
import subprocess

import numpy as np
import pytest

from palladion.animation.tests.conftest import pld_ir as executable  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from .test_plane import _f32


def test_three_decades_of_magnification(release, executable, tmp_path):
    src = Path(__file__).resolve().parents[4] / "examples/tangent_zoom/scene.py"
    ev = _run(runpy.run_path(str(src))["build"](), tmp_path, executable)
    # The unit labels live on the axes, unlike the screen-space zoom readout.
    # NumberPlane puts the upper-left of each numeral down and right from
    # its coordinate by the small buffer. Check ink, not the text node origin.
    for key, corner in (("x_axis.number0", (1.1, -.1)), ("y_axis.number0", (.1, .9))):
        base = ev.points(key, 0)[:, :2]
        np.testing.assert_allclose([base[:, 0].min(), base[:, 1].max()], corner, atol=1/135)
        for f in range(len(ev.frames)):
            z = float.fromhex(ev.node("tangent", f)["world"][0])
            ink = ev.points(key, f)[:, :2]
            np.testing.assert_allclose(ink, base * z, atol=1/135)
            if (np.abs(ink) < [64/9, 4]).all():
                assert ev.visible(key, f) and ev.style(key, f)[3] > 0

    # One unit maps to 135 pixels at rest. Sample the tangent curve
    # 1.25 screen units to the right of the origin at every stop.
    for frame, z in ((0, 1), (66, 10), (126, 100), (186, 1000)):
        matrix = ev.node("tangent", frame)["world"]
        assert float.fromhex(matrix[0]) == pytest.approx(z)
        pt = ev.points("sample", frame).mean(0)
        np.testing.assert_allclose(pt[:2], (1.25, z * math.tan(1.25/z)), atol=1/135)
        slab = ev.points("legend", frame)
        assert np.ptp(slab[:, 0]) == pytest.approx(4.4, abs=1/135)
        # Use the drawing, not the plane's base-level read geometry.
        snapshot = json.loads(subprocess.check_output([executable, "snapshot", ev.package, "--frame", str(frame)]))
        grid = [set(), set()]
        for draw in snapshot["overlay"]["steps"][0]["draws"]:
            if draw["geometry"]["type"] != "InlinePath":
                continue
            path = draw["geometry"]["value"]
            if path["verbs"] != [0, 1] * (len(path["points"])//2):
                continue
            for a, b in zip(path["points"][::2], path["points"][1::2]):
                for axis, name in enumerate(("x", "y")):
                    if a[name] == b[name]:
                        m = draw["transform"]["m"]
                        grid[axis].add(_f32(a[name]) * _f32(m[3*axis]) + _f32(m[4+axis]))
        for levels in grid:
            for expected in range(-3, 4):
                assert min(abs(x - expected) for x in levels) < 1/135

    # A segment must never join branches through a pole in the view.
    # Endpoints of the numerical extensions far beyond the clip can be
    # a fraction of a pixel across the asymptote on the same side in y.
    for f in range(len(ev.frames)):
        curve = ev.node("tangent", f)
        path = curve["geometry"]
        ends = np.cumsum([3 if v == "CubicTo" else 1 for v in path["verbs"]]) - 1  # a verb's last point is on the curve
        xy = np.array([float.fromhex(v) for v in path["points"]]).reshape(-1, 2)[ends]
        branches = np.floor(xy[:, 0] / math.pi + .5)
        y = xy[:, 1] * float.fromhex(curve["world"][5])
        for i in np.flatnonzero(np.diff(branches)) + 1:
            if min(y[i-1], y[i]) <= 4 and max(y[i-1], y[i]) >= -4:
                assert path["verbs"][i] == "MoveTo"
        visible = set(branches[np.abs(y) <= 4])
        assert 0 in visible
        if f == 0:
            assert visible == {-2, -1, 0, 1, 2}
