"""A real speech edit moves one action; area survives the entire transformation."""

import json
import math
from pathlib import Path
import runpy
import shutil
import subprocess

import numpy as np
import pytest

from palladion.chart.tests.test_pie import area
from palladion.runner.tests.test_speech import standin
from palladion_materializer.blobstore import BlobStore

from .test_transform_owned_build import _run
from .test_transform_typeset_build import daemon, release  # noqa: F401


def test_unrolling_does_not_create_or_lose_area_between_the_word_cues(release, pld_ir, tmp_path, monkeypatch):
    script = Path(__file__).resolve().parents[4] / "examples/circle_area/scene.py"
    asset = "assets/narr/area.json"
    entry = json.loads((script.with_suffix(".lock") / asset).read_text())
    if not BlobStore.default().has(entry["blob"]):
        # The unit workers need no paid audio. Keep the real timing and
        # the same sample count, rebind only a private copy of this cut.
        store = BlobStore(tmp_path / "blobs")
        monkeypatch.setenv("PALLADION_BLOB_ROOT", str(store.root))
        for name in ("scene.py", "palladion.json", "unroll.py"):
            shutil.copyfile(script.with_name(name), tmp_path / name)
        lock = shutil.copytree(script.with_suffix(".lock"), tmp_path / "scene.lock")
        (lock / asset).write_text(json.dumps(standin(store, entry)))
        script = tmp_path / "scene.py"
    build = runpy.run_path(str(script.with_name("unroll.py")))["build"]

    def cut(name, cue, start, play):
        ev = _run(build(cue=cue, play=play), tmp_path / name, pld_ir, script=script)
        assert ev.spans["open"] == (start, start + 54)
        assert ev.spans["base"][0] == 156
        assert ev.spans["height"][0] == 211
        assert ev.spans["result"][0] == 287
        # The coloured bands partition the disk. Integrate the curves the
        # renderer actually gets, including at the intermediate poses.
        for f in range(start, start + 55):
            t = (f - start) / 54
            k = 1 - (3*t**2 - 2*t**3)
            end = [math.pi * 1.8 * np.sinc(k), .64 - 1.8 * math.cos(math.pi * k)]
            # The outer arc ends on the cut. Its endpoint tracks the
            # smoothstep clock to one pixel even at the straight limit.
            seam = ev.points("ring12", f)[3::4, :2]
            assert np.linalg.norm(seam - end, axis=1).min() < 1/135
            for i in range(1, 13):
                points = ev.points(f"ring{i}", f)
                expected = math.pi * (1.8 / 12)**2 * (2*i - 1)
                assert area(points) == pytest.approx(expected, rel=2e-5), (i, f)
        outer = ev.points("ring12", start + 54)
        np.testing.assert_allclose([outer[:, 0].min(), outer[:, 0].max()], [-1.8*math.pi, 1.8*math.pi], atol=1/135)
        rows = subprocess.check_output([pld_ir, "keys", ev.package, "--steps", "1"])
        return [json.loads(row)["frame_key"] for row in rows.splitlines()]

    # Speech offsets: 70.02 and 91.59 frames. The new onset is 22 frames later.
    before = cut("first", "Unroll", 70, False)
    assert before == cut("plays", "Unroll", 70, True)
    after = cut("late", "thin", 92, False)
    assert [i for i, (a, b) in enumerate(zip(before, after, strict=True)) if a != b] == list(range(71, 146))
    assert before[70:125] == after[92:147]  # same movement, 22 frames later
