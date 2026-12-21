"""The actual painted rectangles, in data units, sum to the stated right sum."""

import json
from pathlib import Path
import runpy
import shutil

import numpy as np
import pytest

from palladion.runner.tests.test_speech import standin
from palladion_materializer.blobstore import BlobStore

from .test_transform_owned_build import _run
from .test_transform_typeset_build import daemon, release  # noqa: F401


def test_right_sums_follow_the_interval_and_survive_a_cue_edit(release, pld_ir, tmp_path, monkeypatch):
    script = Path(__file__).resolve().parents[4] / "examples/foundation_seams/scene.py"
    asset = "assets/narr/seams.json"
    entry = json.loads((script.with_suffix(".lock") / asset).read_text())
    if not BlobStore.default().has(entry["blob"]):
        store = BlobStore(tmp_path / "blobs")
        monkeypatch.setenv("PALLADION_BLOB_ROOT", str(store.root))
        shutil.copy(script.parent.parent / "palladion.json", tmp_path)
        folder = tmp_path / "foundation_seams"
        folder.mkdir()
        for name in ("scene.py", "strips.py"):
            shutil.copy(script.with_name(name), folder)
        lock = shutil.copytree(script.with_suffix(".lock"), folder / "scene.lock")
        (lock / asset).write_text(json.dumps(standin(store, entry)))
        script = folder / "scene.py"
    build = runpy.run_path(str(script.with_name("strips.py")))["build"]

    def cut(cue, start, play):
        poses = {724: 4, 972: 4, 1160: 8, 1350: 100}
        ev = _run(build(cue=cue, play=play), tmp_path / cue, pld_ir, script=script, frames=poses)
        assert ev.spans["slice"][0] == start
        a, b = ev.spans["grow"]
        assert a == 701  # "rectangle whose" at 701.46 frames
        for f, n in poses.items():
            t = min(1., (f - a) / (b - a))
            x = .04 + 1.96 * (3*t*t - 2*t*t*t)
            areas = []
            for k in range(1, n+1):
                key = f"upper{n}_{k}"
                assert ev.visible(key, f)
                points = ev.points(key, f)
                width, height = np.ptp(points[:, :2], axis=0) / [6.25/2.18, 4.97/4.43]
                np.testing.assert_allclose([width, height], [x/n, (k*x/n)**2], atol=1e-6)
                areas.append(width * height)
            assert sum(areas) == pytest.approx(x**3 * (2*n*n + 3*n + 1) / (6*n*n), rel=2e-6)

    cut("slice", 508, False)
    cut("vertical strips", 551, True)
