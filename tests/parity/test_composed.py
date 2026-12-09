"""The composed parity set, compared in evaluation (C3 composite, "Parity registration";
`A3`): each scene of `scenes/composed_palladion.py` is built, its registered frames are
evaluated, and every registered quantity's box is read against Manim's
(`goldens/v10_composed.json`) by the registered measurement's bound, one pixel at 1080p.
Nothing is rendered: the rendered comparison waits for `K9`."""
from __future__ import annotations

import base64
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / "scenes")]
import palladion  # noqa: E402

import composed_palladion  # noqa: E402
import evaluated  # noqa: E402
import measure  # noqa: E402
import registry  # noqa: E402

GOLDEN = {c["scene"]: c for c in json.loads((HERE / "goldens" / "v10_composed.json").read_text())["cases"]}
ON_TRUNK = {"V3.M2", "V4"}  # the milestones whose vocabulary trunk holds


def build(scene, pld_ir, tmp_path) -> Path:
    wire, package = tmp_path / "scene.wire", tmp_path / "scene.pldn"
    wire.write_bytes(scene.to_wire())
    built = subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    return package


def test_every_scene_whose_vocabulary_is_on_trunk_has_its_script():
    due = {s["scene"] for s in registry.ALL if set(s["needs"]) <= ON_TRUNK}
    assert set(composed_palladion.SCENES) | set(composed_palladion.PENDING) == due
    assert not set(composed_palladion.SCENES) & set(composed_palladion.PENDING)
    for scene, name in composed_palladion.PENDING.items():  # once the name is there, the script is owed
        assert not hasattr(palladion, name), f"{name} is on trunk: write {scene}"


@pytest.mark.parametrize("name", sorted(composed_palladion.SCENES))
def test_a_scene_reads_as_manims_at_its_registered_frames(name, pld_ir, tmp_path):
    entry, golden = registry.BY_NAME[name], GOLDEN[name]
    package = build(composed_palladion.SCENES[name](), pld_ir, tmp_path)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(package)], capture_output=True, text=True, check=True).stdout)
    assert max(s["end"] for s in dump["baked"]["solved"]) == golden["frames"]  # as many frames as Manim shows
    for frame, expected in zip(golden["registered"], golden["geometry"], strict=True):
        got = evaluated.quantities(evaluated.draws(pld_ir, package, frame), entry["quantities"])
        for q, ours, manims in zip(entry["quantities"], got, expected, strict=True):
            where = f"{name}, frame {frame}, {q.get('name', q['colour'])}"
            assert (ours is None) == (manims is None), where
            if manims is None:
                continue
            assert measure.agree(ours, manims), f"{where}: {measure.worst(ours, manims) / measure.PIXEL:.3f} px"
            assert abs(ours["opacity"] - manims["opacity"]) <= 1 / 255, where
            if "level" in q:  # a white shape over black reads its opacity (root I4: blended in encoded values)
                assert abs(255 * ours["opacity"] - q["level"]) <= 1, where


@pytest.mark.xfail(strict=True, reason=(
    "trunk strokes with a miter limit of 4 (python/palladion/core/nodes.py, Path2D's default; nothing in "
    "palladion.mobject sets it) where the composite gives the default theme Cairo's 10, so this corner is bevelled "
    "here and mitred by Manim, 15 pixels apart. Routed to V1 (the stroke fields) and V3 (the vocabulary's default): "
    "when the fix lands this test passes, and the mark goes."))
def test_a_sharp_stroked_corner_is_mitred_as_manim_draws_it(pld_ir, tmp_path):
    """A stroked corner of 20 degrees: its miter is 5.76 half-widths long, inside Cairo's
    limit of 10 (`goldens/v10_miter.json`, checked there against Manim's own frame)."""
    (case,) = json.loads((HERE / "goldens" / "v10_miter.json").read_text())["cases"]

    def f64(v):
        return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])

    triangle = palladion.Polygon(*f64(case["points"]), color=palladion.PURE_RED)
    assert triangle.get_stroke_width() * 0.01 == case["stroke_width"] and triangle.get_fill_opacity() == 0
    package = build(composed_palladion.still(triangle), pld_ir, tmp_path)
    (ours,) = evaluated.quantities(evaluated.draws(pld_ir, package, 0), [{"colour": case["colour"]}])
    manims = dict(zip(("x", "y", "width", "height"), f64(case["geometry"])))
    assert measure.agree(ours, manims), f"{measure.worst(ours, manims) / measure.PIXEL:.3f} px"


def test_a_path_is_read_as_the_curves_it_draws():
    """Lines and a quadratic raised to cubics: the box of a unit square with a rounded bite."""
    verbs = [evaluated.MOVE, evaluated.LINE, evaluated.QUAD, evaluated.LINE, evaluated.CLOSE]
    (sub,) = evaluated.cubics(verbs, [(0, 0), (1, 0), (2, 0.5), (1, 1), (0, 1)])
    assert sub.shape == (16, 2)
    box = measure.ink_box([sub], filled=True)
    assert np.allclose(box, (0, 0, 1.5, 1), atol=1e-3)  # the quadratic's apex is half-way to its control point
