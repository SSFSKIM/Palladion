"""A video leaf in a scene that `pld-ir build` solves: it takes its declared length and
is placed like any leaf; and the requests of every kind reach the runner's manifest."""

from __future__ import annotations

import json
from fractions import Fraction
from pathlib import Path

import pytest

from palladion import runner
from palladion.rate import linear
from palladion.timeline.animation import Animation
from palladion.timeline import AnimationGroup, Parallel, Scene, Sequential, Succession, Wait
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


def test_a_video_of_another_scene_is_refused_on_this_timeline(tmp_path) -> None:
    vid = scene(tmp_path).video("gen/clip", "push in", duration_s=5)
    other = scene(tmp_path, 24)
    other.timeline = Sequential(vid)
    with pytest.raises(ValueError, match="another scene"):
        other.to_wire()


@pytest.mark.parametrize("group", [
    lambda v: AnimationGroup(v, run_time=1),
    lambda v: AnimationGroup(v, Wait(1)),
    lambda v: Sequential(AnimationGroup(v)),
])
def test_a_group_that_would_retime_or_absorb_a_video_is_refused(tmp_path, group) -> None:
    s = scene(tmp_path)
    s.timeline = group(s.video("gen/clip", "push in", duration_s=5))
    with pytest.raises(ValueError, match="gen/clip.*Sequential or Parallel"):
        s.to_wire()


class _Stand(Animation):
    """A wrapper that plays a copy of what it holds in its place (`Item._stands_for`)."""

    def __init__(self, anim, *, run_time, key=None):
        super().__init__(run_time=run_time, rate_func=linear, key=key)
        self.anim = anim.copy()

    @property
    def animations(self) -> list:
        return [self.anim]

    def _stands_for(self):
        return self.anim

    def _hold(self, held) -> None:
        self.anim = held


@pytest.mark.parametrize("key, run_time", [("wrapper", 5), ("wrapper", 1), (None, 1)])
def test_a_wrapper_that_loses_the_videos_key_or_length_is_refused(tmp_path, key, run_time) -> None:
    s = scene(tmp_path)
    s.timeline = Sequential(_Stand(s.video("gen/clip", "push in", duration_s=5), run_time=run_time, key=key))
    with pytest.raises(ValueError, match="gen/clip"):
        s.to_wire()


def test_a_video_in_a_succession_keeps_its_own_interval(pld_ir, tmp_path) -> None:
    s = scene(tmp_path)
    s.timeline = Succession(Wait(1, key="before"), s.video("gen/clip", "push in", duration_s=5))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    got = {label: (a, b) for label, a, b in pld_ir.spans()}
    assert got["gen/clip"] == (30, 180)


def test_a_video_as_the_whole_timeline_or_in_nested_groups_builds(tmp_path) -> None:
    s = scene(tmp_path)
    s.timeline = s.video("gen/clip", "push in", duration_s=5)
    s.to_wire()
    s = scene(tmp_path)
    s.timeline = Parallel(Sequential(Wait(1), s.video("gen/clip", "push in", duration_s=5).at(2.0)))
    s.to_wire()
    s = scene(tmp_path)
    s.timeline = Succession(Wait(1), s.video("gen/clip", "push in", duration_s=5))
    s.to_wire()
    s = scene(tmp_path)
    s.timeline = Sequential(_Stand(s.video("gen/clip", "push in", duration_s=5), run_time=5))  # key and length kept
    s.to_wire()


def _foreign_lock(tmp_path: Path) -> Path:
    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "v3-test"}))
    other = tmp_path / "other.lock"
    other.mkdir()
    (other / "lock.json").write_text(json.dumps({"format": "palladion.lock/1", "project": "elsewhere",
                                                 "scene": "other"}))
    return other


def test_a_scene_whose_generated_assets_read_another_lock_directory_is_refused(tmp_path) -> None:
    from palladion_materializer.codes import MaterializerError

    other = _foreign_lock(tmp_path)
    s = scene(tmp_path)
    s.lock_dir = other
    s.video("gen/clip", "push in", duration_s=5)
    with pytest.raises(MaterializerError) as e:
        runner.write_requests(s, tmp_path / "scene.py", tmp_path / "requests.json")
    assert e.value.code == "PROJECT_MISMATCH" and not (tmp_path / "requests.json").exists()
    joined = runner._Joined([s], tmp_path / "scene.py")
    with pytest.raises(MaterializerError) as e:
        runner.write_requests(joined, tmp_path / "scene.py", tmp_path / "requests.json")
    assert e.value.code == "PROJECT_MISMATCH"
