"""N-plot: check the actual example and its revised score and camera, without a reference movie."""

import json
import math
import runpy
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion import runner
from palladion.tex.tests.conftest import tool  # noqa: F401 (measure provider)

from .test_camera_emitters import _f32s, _points, daemon  # noqa: F401 (private build runtime)


def _ease(t):
    return .5 + .5 * math.tanh(5 * (min(1., max(0., t)) - .5)) / math.tanh(2.5)


def _ends(draw, mapping):
    # Draw2D stores path-local points and a column-major Affine2f.
    affine = _f32s(draw[mapping]).reshape(3, 2)
    return _points(draw["geometry"])[[0, -1]] @ affine[:2] + affine[2]


@pytest.mark.parametrize("changes", [
    pytest.param({}, id="original"),
    pytest.param(dict(duration=3, coefficient=.55, follow=.14, capture_at=2), id="revised"),
])
def test_live_tangent_revision(tmp_path, pld_ir, daemon, tool, changes):
    source = Path(__file__).resolve().parents[4] / "examples/live_tangent/scene.py"
    build = runpy.run_path(str(source))["build"]
    scene = build(**changes)
    status = runner.run(scene, ["--build", "--out", str(tmp_path)], script=source)
    assert status == runner.EXIT_OK, (tmp_path / "report.json").read_text()

    def query(command, *args):
        return json.loads(subprocess.check_output([pld_ir.exe, command, tmp_path / "scene.pldn", *args]))

    package = query("dump")
    composition = package["composition"]
    assert not any(c["content"]["type"] == "StepClip" for t in composition["tracks"] for c in t["clips"])
    ids = {n["key"]: str(n["id"]) for n in composition["nodes"] if "key" in n}
    names = [composition["nodes"][e["node"]].get("key") for e in package["entities"]]
    duration = changes.get("duration", 4)
    coefficient = changes.get("coefficient", .75)
    follow = changes.get("follow", .09)
    end = 30 * duration
    cut = 30 * changes.get("capture_at", duration)
    captured = .4 + (coefficient - .4) * _ease(cut / end)
    glyph_offset = None
    # Seek out of order across the capture. In the revision the live control
    # keeps rising after the comparison freezes, then falls on the return.
    for f in dict.fromkeys((end + 42, 10, cut, cut - 1, cut + 1, end // 2, end - 1, end, end + 86)):
        u = _ease(f / end)
        x = 4*u - 2
        a = .4 + (coefficient - .4) * (u - _ease((f - end - 18) / 48))
        slope = 2*a*x
        point = np.array([-2.6 + 1.2*x, -1.8 + 1.2*a*x*x])
        arm = 1.2 * np.array([1., slope]) / math.hypot(1., slope)
        nodes = query("evaluate", "--frames", f"{f}:{f+1}")["nodes"]

        def center(key):
            return np.array([float.fromhex(v) for v in nodes[ids[key]]["world"][12:14]])

        camera = np.array([follow * 1.2*x, 0.])
        projected = point - camera
        assert center("contact") == pytest.approx(projected, abs=1e-6)
        normal = np.array([-slope, 1.]) / math.hypot(1., slope)
        label = projected + .42 * normal
        assert center("mask") == pytest.approx(label, abs=1e-6)
        # Text's origin is font-dependent, but its offset from the backing is fixed.
        if glyph_offset is None:
            glyph_offset = center("point_label") - label
        assert center("point_label") == pytest.approx(label + glyph_offset, abs=1e-6)
        assert float.fromhex(nodes[ids["abscissa"]]["opacity"]) == pytest.approx(_ease(f / 21))

        draws = query("snapshot", "--frame", str(f))["overlay"]["steps"][0]["draws"]
        paths = {names[d["entity"]]: d for d in draws if d.get("stroke")}
        held_y = -1.8 + 4.8 * (a if f < cut else captured)
        expected = {
            "tangent": np.array([point - arm, point + arm]),
            "abscissa": np.array([[point[0], -1.8], point]),
            "held": np.array([[-5., held_y], [-.2, held_y]]),
        }
        for mapping, offset in (("scene_map", np.zeros(2)), ("transform", camera)):
            tip = _ends(paths["parabola"], mapping)[-1]
            assert tip == pytest.approx(point - offset, abs=2e-4), (f, mapping)
            for key, ends in expected.items():
                actual = _ends(paths[key], mapping)
                assert actual == pytest.approx(ends - offset, abs=1e-6), (f, mapping, key)


def test_independent_history_stays_local_through_formula_and_camera_edits(tmp_path, pld_ir, daemon, tool):
    """One leaky integrator beside the real shot; the reveal and followers stay expressions."""
    from palladion import ValueTracker
    from palladion.ir import container, schema_fb as fb

    source = Path(__file__).resolve().parents[4] / "examples/live_tangent/scene.py"
    build = runpy.run_path(str(source))["build"]
    history = [.1]
    for _ in range(207):
        history.append(history[-1] + (.8 - history[-1]) / 30)
    histories = []
    for i, changes in enumerate(({}, dict(coefficient=.55, follow=.14, capture_at=2))):
        scene = build(**changes)
        signal = ValueTracker(.8, key="drive")
        level = ValueTracker(.1, key="history")
        level.add_updater(lambda m, dt: m.increment_value((signal.get_value() - m.get_value()) * dt))
        scene.add(signal, level)
        target = tmp_path / str(i)
        status = runner.run(scene, ["--build", "--out", str(target)], script=source)
        assert status == runner.EXIT_OK, (target / "report.json").read_text()
        package = target / "scene.pldn"
        dump = json.loads(subprocess.check_output([pld_ir.exe, "dump", package]))
        comp = dump["composition"]
        ids = {n["key"]: str(n["id"]) for n in comp["nodes"] if "key" in n}
        [(track, clip, step)] = [(ti, ci, c["content"]["value"])
                                 for ti, t in enumerate(comp["tracks"]) for ci, c in enumerate(t["clips"])
                                 if c["content"]["type"] == "StepClip"]
        assert comp["nodes"][comp["tracks"][track]["node"]]["key"] == "history"
        assert step.get("source", 0) == fb.StepSource.Traced
        [record] = [r for r in dump["baked"]["tracks"] if (r["track"], r["clip"]) == (track, clip)]
        digest = bytes(dump["resources"][record["data"]["index"]]["hash"]["bytes"])
        data = dict(container.read(package.read_bytes()).resources)[digest]
        baked = fb.BakedTrackData.GetRootAs(data, 0)
        np.testing.assert_allclose(baked.ValuesAsNumpy().reshape(-1, baked.Dims())[:, 0], history,
                                   rtol=0., atol=1e-12)
        histories.append(digest)

        def state(f):
            result = subprocess.check_output([pld_ir.exe, "evaluate", package, "--frames", f"{f}:{f+1}"])
            return json.loads(result)["nodes"]

        for f in (207, 0, 1, 60, 59, 61, 119, 120, 137, 138, 166, 186):
            nodes = state(f)

            def read(key):
                return float.fromhex(nodes[ids[key]]["properties"]["value"][0])

            assert read("drive") == .8
            assert read("history") == pytest.approx(history[f], abs=1e-12)
            # A second recording or a frozen follower would fail even if
            # the independent integrator happened to have the right samples.
            u = _ease(f / 120)
            x = 4 * u - 2
            a = .4 + (changes.get("coefficient", .75) - .4) * (u - _ease((f - 138) / 48))
            world = nodes[ids["contact"]]["world"]
            assert float.fromhex(world[12]) == pytest.approx(-2.6 + 1.2*x*(1 - changes.get("follow", .09)))
            assert float.fromhex(world[13]) == pytest.approx(-1.8 + 1.2*a*x*x)
    assert histories[0] == histories[1]
