"""K9.b's fixture, `examples/foundation_seams/scene.py`, built through a real daemon by its own
command line: no lint error, the seeded OFF_FRAME warning at its line, every Tier-1 part in
the package, the narration audio the only blob, and the first build's stop without the lock
directory. The scene runs from a copy whose lock entry is rebound to a silent stand-in of the
audio's length (the audio itself is a gate blob, not git's); nothing else changes."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import load_manifest

from .test_runner import _palladion, needs_daemon, runtime  # noqa: F401 (fixture)
from .test_speech import standin

EXAMPLES = Path(__file__).resolve().parents[4] / "examples"


def copy(tmp_path: Path, store: BlobStore) -> Path:
    root = tmp_path / "repo"
    (root / ".git").mkdir(parents=True)  # the project walk stops here, as at the checkout's root
    shutil.copytree(EXAMPLES / "foundation_seams", root / "examples" / "foundation_seams")
    shutil.copy(EXAMPLES / "palladion.json", root / "examples" / "palladion.json")
    entry = root / "examples" / "foundation_seams" / "scene.lock" / "assets" / "narr" / "seams.json"
    entry.write_text(json.dumps(standin(store, json.loads(entry.read_text()))))
    return root / "examples" / "foundation_seams" / "scene.py"


def run(script: Path, store: BlobStore, *flags: str) -> subprocess.CompletedProcess:
    """The script's own command line, with C6's store rule pointed at `store` (the scene binds
    its narration against that store, and the build checks blobs in it)."""
    return subprocess.run([sys.executable, str(script), *flags], cwd=script.parents[2], capture_output=True,
                          text=True, env={**os.environ, "PALLADION_BLOB_ROOT": str(store.root)})


@needs_daemon
def test_the_fixture_builds_and_lints(tmp_path, runtime):  # noqa: F811
    store = BlobStore(tmp_path / "blobs")
    script = copy(tmp_path, store)
    out = tmp_path / "out"
    p = run(script, store, "--lint", "--dump", "--out", str(out))
    assert p.returncode == 0, p.stderr[-3000:]

    lint = json.loads((out / "scene.lint.json").read_text())
    assert lint["errors"] == 0
    [stray] = [i + 1 for i, line in enumerate(script.read_text().splitlines()) if line.startswith("stray = ")]
    [warning] = lint["diagnostics"]
    assert (warning["code"], warning["line"]) == ("OFF_FRAME", stray) and warning["file"].endswith("scene.py")

    nodes = {n["key"]: n for n in json.loads((out / "scene.layout.json").read_text())["timestamps"][-1]["nodes"]
             if n["key"]}
    assert nodes["bowl"]["type"] == "ParametricSurface"
    assert (nodes["camera"]["type"], nodes["sun"]["type"], nodes["sky"]["type"]) == ("Camera", "Light", "Light")
    assert nodes["card"]["embedding"] == nodes["card_eq"]["embedding"] == "PlanarInWorld"
    assert nodes["label"]["embedding"] == "Screen"
    # Both are the vocabulary's graph (V7): the traced curve and the build-sampled staircase share its name.
    assert (nodes["curve"]["type"], nodes["stairs"]["type"]) == ("ParametricFunction", "ParametricFunction")
    assert (nodes["table"]["type"], nodes["caption"]["type"]) == ("Grid", "Flex")

    entry = json.loads((script.with_name("scene.lock") / "assets" / "narr" / "seams.json").read_text())
    listed = json.loads(subprocess.run([str(_palladion), "blobs", str(out / "scene.pldn"), "--blob-root",
                                        str(store.root)], capture_output=True, text=True, check=True).stdout)
    assert listed["blobs"] == [{"id": entry["blob"], "size": entry["size"], "role": "narration", "present": True,
                                "stored": entry["size"]}]

    # Without its lock directory, the first build: the manifest, and the run's own status.
    shutil.rmtree(script.with_name("scene.lock"))
    p = run(script, store, "--out", str(out))
    assert p.returncode == 4 and "narr/seams" in p.stderr
    m = load_manifest(out / "requests.json")
    assert (m["project"], m["scene"], [r["id"] for r in m["requests"]]) == ("palladion-examples", "scene",
                                                                            ["narr/seams"])
