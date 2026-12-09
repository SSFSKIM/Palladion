"""A video leaf in a scene that `pld-ir build` solves: it takes its declared length and
is placed like any leaf; and the requests of every kind reach the runner's manifest."""

from __future__ import annotations

import json
from fractions import Fraction
from pathlib import Path

import pytest

from palladion import runner
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import load_manifest

FIXTURE = Path(__file__).resolve().parents[3] / "palladion_materializer" / "fixtures" / "s4-narration"
SPEECH = json.loads((FIXTURE / "riemann.requests.json").read_text())["requests"][0]
SPEECH_SPEC = {k: v for k, v in SPEECH["spec"].items() if k != "text"}


def scene(tmp_path: Path, fps=30) -> Scene:
    s = Scene(fps=fps)
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", BlobStore(tmp_path / "blobs")
    return s


@pytest.mark.parametrize("fps", [30, Fraction(30000, 1001)])
def test_a_video_leaf_in_a_sequential_takes_its_declared_length(pld_ir, tmp_path, fps) -> None:
    s = scene(tmp_path, fps)
    second = Fraction(30, 1) / fps  # 30 frames
    vid = s.video("gen/clip", "push in", duration_s=5)
    s.timeline = Sequential(Wait(second, key="before"), vid, Wait(second, key="after"))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = {label: (a, b) for label, a, b in pld_ir.spans()}
    assert got["before"] == (0, 30) and got["gen/clip"] == (30, 180) and got["after"] == (180, 210)


def test_a_video_leaf_is_placed_by_at_like_any_leaf(pld_ir, tmp_path) -> None:
    s = scene(tmp_path)
    vid = s.video("gen/clip", "push in", duration_s=2).at(1.0)
    s.timeline = Parallel(Wait(4, key="bed"), vid)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = {label: (a, b) for label, a, b in pld_ir.spans()}
    assert got["gen/clip"] == (30, 90) and got["bed"] == (0, 120)


def test_image_and_video_requests_reach_the_written_manifest(tmp_path) -> None:
    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "v3-test"}))
    script = tmp_path / "scene.py"
    s = scene(tmp_path)
    s.narrate("narr/intro", SPEECH["spec"]["text"], **SPEECH_SPEC)
    still = s.image("gen/still", "a still", model="openai/gpt-image-2.6-flare")
    s.video("gen/clip", "push in", duration_s=5, references=(still,))
    doc = runner.write_requests(s, script, tmp_path / "requests.json")
    m = load_manifest(tmp_path / "requests.json")
    assert m == doc and [(r["id"], r["kind"]) for r in m["requests"]] == [
        ("narr/intro", "speech"), ("gen/still", "image"), ("gen/clip", "video")]


def test_a_scene_with_only_generated_requests_is_scoped(tmp_path) -> None:
    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "v3-test"}))
    s = scene(tmp_path)
    s.image("gen/still", "a still", model="openai/gpt-image-2.6-flare")
    doc = runner.write_requests(s, tmp_path / "scene.py", tmp_path / "requests.json")
    assert doc is not None and [r["id"] for r in doc["requests"]] == ["gen/still"]


def test_the_scenes_a_script_made_join_every_kind_of_request(tmp_path) -> None:
    a, b = scene(tmp_path), scene(tmp_path)
    a.image("gen/still", "a still", model="openai/gpt-image-2.6-flare")
    b.narrate("narr/intro", SPEECH["spec"]["text"], **SPEECH_SPEC)
    b.video("gen/clip", "push in", duration_s=5)
    joined = runner._Joined([a, b], tmp_path / "scene.py")
    assert [r["id"] for r in joined.requests] == ["gen/still", "narr/intro", "gen/clip"]
    assert [r["id"] for r in joined.speech_requests] == ["narr/intro"]
