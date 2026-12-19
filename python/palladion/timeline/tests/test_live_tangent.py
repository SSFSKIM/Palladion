"""N-plot: check the actual example and its two-input revision, without a reference movie."""

import json
import math
import runpy
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion import runner
from palladion.plot.tests.test_reveal import _stroked_paths
from palladion.tex.tests.conftest import tool  # noqa: F401 (measure provider)

from .test_camera_emitters import daemon  # noqa: F401 (private build runtime)


def _ease(t):
    return .5 + .5 * math.tanh(5 * (min(1., max(0., t)) - .5)) / math.tanh(2.5)


@pytest.mark.parametrize("duration,coefficient", [(4, .75), (3, .55)])
def test_live_tangent_revision(tmp_path, pld_ir, daemon, tool, duration, coefficient):
    source = Path(__file__).resolve().parents[4] / "examples/live_tangent/scene.py"
    build = runpy.run_path(str(source))["build"]
    scene = build(duration=duration, coefficient=coefficient)
    status = runner.run(scene, ["--build", "--out", str(tmp_path)], script=source)
    assert status == runner.EXIT_OK, (tmp_path / "report.json").read_text()

    def query(command, *args):
        return json.loads(subprocess.check_output([pld_ir.exe, command, tmp_path / "scene.pldn", *args]))

    package = query("dump")
    composition = package["composition"]
    assert not any(c["content"]["type"] == "StepClip" for t in composition["tracks"] for c in t["clips"])
    ids = {n["key"]: str(n["id"]) for n in composition["nodes"] if "key" in n}
    names = [composition["nodes"][e["node"]].get("key") for e in package["entities"]]
    end = 30 * duration
    glyph_offset = None
    # Cold seeks: during the return, inside the guide's fade, at the cut
    # and on the way to it. Change neither the followers nor their timing.
    for f in (end + 42, 10, end, end - 1, end // 2, end + 86):
        u = _ease(f / end)
        x = 4*u - 2
        a = .4 + (coefficient - .4) * (u - _ease((f - end - 18) / 48))
        slope = 2*a*x
        point = np.array([-2.6 + 1.2*x, -1.8 + 1.2*a*x*x])
        arm = 1.2 * np.array([1., slope]) / math.hypot(1., slope)
        nodes = query("evaluate", "--frames", f"{f}:{f+1}")["nodes"]

        def center(key):
            return np.array([float.fromhex(v) for v in nodes[ids[key]]["world"][12:14]])

        projected = point - [.09 * 1.2*x, 0.]
        assert center("contact") == pytest.approx(projected, abs=1e-6)
        normal = np.array([-slope, 1.]) / math.hypot(1., slope)
        label = projected + .42 * normal
        assert center("mask") == pytest.approx(label, abs=1e-6)
        # Text's origin is font-dependent, but its offset from the backing is fixed.
        if glyph_offset is None:
            glyph_offset = center("point_label") - label
        assert center("point_label") == pytest.approx(label + glyph_offset, abs=1e-6)
        assert float.fromhex(nodes[ids["abscissa"]]["opacity"]) == pytest.approx(_ease(f / 21))

        # Geometry is in scene coordinates, before the camera follows the dot.
        draws = query("snapshot", "--frame", str(f))["overlay"]["steps"][0]["draws"]
        paths = {names[d["entity"]]: _stroked_paths(d)[0] for d in draws
                 if names[d["entity"]] in {"held", "parabola", "tangent", "abscissa"}}
        assert paths["parabola"][-1] == pytest.approx(point, abs=2e-4)
        assert paths["tangent"][[0, -1]] == pytest.approx(np.array([point - arm, point + arm]), abs=1e-6)
        assert paths["abscissa"][-1] == pytest.approx(point, abs=1e-6)
        held = a if f < end else coefficient
        assert paths["held"][-1] == pytest.approx((-.2, -1.8 + 4.8*held), abs=1e-6)
