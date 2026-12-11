"""examples-xbackend (examples/tools/examples_xbackend.py) and the frames replay leaves for it
(replay_check.xbackend_frames): every scene of examples/SUPPORTED is compared or fails; the
frames compared are derived from the kept render's count and the choice rule, cover each class
of frame present, and are matched by id; the reference comes from Metal and the candidate from
Vulkan; a comparison that fails fails the job."""

from __future__ import annotations

import importlib.util
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]
TOOLS = ROOT / "examples" / "tools"


def _load(name: str):
    spec = importlib.util.spec_from_file_location(name, TOOLS / f"{name}.py")
    mod = importlib.util.module_from_spec(spec)
    sys.path.insert(0, str(TOOLS))
    try:
        spec.loader.exec_module(mod)
    finally:
        sys.path.remove(str(TOOLS))
    return mod


RC = _load("replay_check")
COUNT = 100
TIER1 = range(40, 46)  # a 3D stretch between the evenly spread frames (0, 33, 66, 99)


def _fake_engine(monkeypatch, mod, device: str, tier1=TIER1, renders=None, compares=None, compare_status=0):
    """Fakes the subprocesses: `palladion frame` and `render --entity` (what xbackend_frames runs)
    and pld-compare (one `subprocess` module serves both scripts, so one fake answers all)."""

    def run(cmd, **_kw):
        if cmd[0].endswith("pld-compare"):
            if compares is not None:
                compares.append(cmd)
            return subprocess.CompletedProcess(cmd, compare_status, "", "")
        if renders is not None:
            renders.append(cmd)
        assert Path(cmd[2]).is_absolute(), f"the native renderer runs at cwd=/ and needs an absolute package: {cmd}"
        if cmd[1] == "frame":
            f = int(cmd[cmd.index("--frame") + 1])
            Path(cmd[cmd.index("--png") + 1]).write_bytes(b"png")
            reply = {"frame": f, "index": f, "source": "rendered", "tier1": f in tier1}
            return subprocess.CompletedProcess(cmd, 0, json.dumps(reply), "")
        if cmd[1] == "render":
            f = int(cmd[cmd.index("--frames") + 1])
            d = Path(cmd[cmd.index("--out") + 1])
            (d / "frames").mkdir(parents=True)
            (d / "frames" / f"{f:06d}.entity").write_bytes(b"\0" * 4)
            (d / "frames.json").write_text(json.dumps({"device": device}))
            return subprocess.CompletedProcess(cmd, 0, "", "")
        raise AssertionError(cmd)

    monkeypatch.setattr(mod.subprocess, "run", run)


def test_the_choice_covers_each_class_present_within_the_budget():
    probes = RC.xbackend_probes(COUNT)
    classes = {f: f in TIER1 for f in probes}
    chosen = RC.xbackend_choice(COUNT, classes)
    assert len(chosen) == RC.XBACKEND_FRAMES and any(f in TIER1 for f in chosen)
    assert any(f not in TIER1 for f in chosen)
    assert RC.xbackend_choice(COUNT, {f: False for f in probes}) == RC.xbackend_indices(COUNT)
    with pytest.raises(ValueError):
        RC.xbackend_choice(COUNT, {0: False})


def test_xbackend_frames_classifies_chooses_and_keeps_entity_buffers_for_3d_frames(monkeypatch, tmp_path):
    renders: list = []
    _fake_engine(monkeypatch, RC, "metal Apple M2 Pro", renders=renders)
    result: dict = {"failures": []}
    RC.xbackend_frames(tmp_path / "scene.pldn", COUNT, ["--preset", "preview"], {}, tmp_path / "x", result)
    assert result["failures"] == []
    m = json.loads((tmp_path / "x" / "frames.json").read_text())
    assert m["count"] == COUNT and m["device"] == "metal Apple M2 Pro"
    assert [p["frame"] for p in m["probes"]] == RC.xbackend_probes(COUNT)
    assert [f["frame"] for f in m["frames"]] == RC.xbackend_choice(COUNT, {p["frame"]: p["tier1"] for p in m["probes"]})
    for f in m["frames"]:
        assert ("entity" in f) == f["tier1"] == (f["frame"] in TIER1)
        assert (tmp_path / "x" / f["file"]).is_file()
    assert all("--no-cache" in c for c in renders)


@pytest.mark.parametrize("reply", [
    {"index": 7, "source": "rendered", "tier1": False},  # another frame
    {"index": 0, "source": "cached", "tier1": False},  # served, though --no-cache asks for a render
    {"index": 0, "source": "rendered", "tier1": 0},  # a class that is not a JSON boolean
    {"index": 0, "source": "rendered"},
])
def test_a_frame_reply_that_is_not_the_frame_rendered_is_refused(monkeypatch, tmp_path, reply):
    monkeypatch.setattr(RC.subprocess, "run",
                        lambda cmd, **kw: subprocess.CompletedProcess(cmd, 0, json.dumps(reply), ""))
    with pytest.raises(RuntimeError):
        RC.frame_tier1(tmp_path / "p", 0, [], {}, tmp_path / "0.png")
    result: dict = {"failures": []}
    RC.xbackend_frames(tmp_path / "p", COUNT, [], {}, tmp_path / "x", result)
    assert result["failures"] and not (tmp_path / "x" / "frames.json").exists()


def test_a_failing_frame_job_is_a_failure_not_a_manifest(monkeypatch, tmp_path):
    monkeypatch.setattr(RC.subprocess, "run", lambda cmd, **kw: subprocess.CompletedProcess(cmd, 1, "", "boom"))
    result: dict = {"failures": []}
    RC.xbackend_frames(tmp_path / "p", COUNT, [], {}, tmp_path / "x", result)
    assert result["failures"] and not (tmp_path / "x" / "frames.json").exists()


# --- the cross job ---------------------------------------------------------------------------


def _mac(root: Path, scenes, monkeypatch, device="metal Apple M2 Pro", edit=None) -> Path:
    for s in scenes:
        d = root / s
        (d / "run").mkdir(parents=True)
        (d / "run" / "frames.json").write_text(json.dumps({"frames": [{"frame": i} for i in range(COUNT)]}))
        (d / "run" / "report.json").write_text(json.dumps({"preset": "preview", "size": [640, 360]}))
        _fake_engine(monkeypatch, RC, device)
        result: dict = {"failures": []}
        RC.xbackend_frames(d / "run" / "scene.pldn", COUNT, [], {}, d / "xbackend", result)
        assert not result["failures"]
        if edit:
            m = json.loads((d / "xbackend" / "frames.json").read_text())
            edit(m)
            (d / "xbackend" / "frames.json").write_text(json.dumps(m))
    return root


def _cross(monkeypatch, tmp_path, mac: Path, scenes, device="vulkan NVIDIA L4", compare_status=0):
    xb = _load("examples_xbackend")
    compares: list = []
    _fake_engine(monkeypatch, xb.replay_check, device, compares=compares, compare_status=compare_status)
    monkeypatch.setattr(xb.replay_check, "daemon", lambda env, *a: None)
    monkeypatch.setattr(xb.replay_check, "supported", lambda: [(s, []) for s in scenes])
    monkeypatch.setattr(xb.replay_check, "scene_name", lambda s: s)
    monkeypatch.setattr(sys, "argv", ["x", str(mac), "--out", str(tmp_path / "out")])
    status = xb.main()
    return status, compares, json.loads((tmp_path / "out" / "examples-xbackend.json").read_text())


def test_every_chosen_frame_is_compared_by_id_under_its_profile(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["s"])
    assert status == 0 and len(compares) == RC.XBACKEND_FRAMES
    for cmd, r in zip(compares, results):
        f = r["frame"]
        assert cmd[2].endswith(f"/s/xbackend/{f:06d}.png") and cmd[3].endswith(f"/s/{f:06d}.png")
        assert cmd[cmd.index("--profile") + 1] == ("xbackend-3d" if f in TIER1 else "within-1")
        assert ("--entity" in cmd) == (f in TIER1)


def test_a_failing_comparison_fails_the_job(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    status, _, results = _cross(monkeypatch, tmp_path, mac, ["s"], compare_status=1)
    assert status == 1 and not any(r["pass"] for r in results)


def test_a_malformed_scene_fails_and_the_next_is_still_compared(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["a", "b"], monkeypatch)
    m = json.loads((mac / "a" / "xbackend" / "frames.json").read_text())
    m["probes"][0].pop("frame")
    (mac / "a" / "xbackend" / "frames.json").write_text(json.dumps(m))
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["a", "b"])
    assert status == 1 and len(compares) == RC.XBACKEND_FRAMES
    assert [r["pass"] for r in results if r["scene"] == "a"] == [False]
    assert all(r["pass"] for r in results if r["scene"] == "b")


def test_a_supported_scene_without_artifacts_fails(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    status, _, results = _cross(monkeypatch, tmp_path, mac, ["s", "missing"])
    assert status == 1
    assert [r for r in results if r["scene"] == "missing" and not r["pass"]]


@pytest.mark.parametrize("edit", [
    lambda m: m.update(frames=[]),  # compares nothing
    lambda m: m["frames"].pop(),  # one frame short
    lambda m: m["frames"].append(dict(m["frames"][0])),  # one frame twice
    lambda m: m.update(count=COUNT - 1),  # not the kept render's count
    lambda m: m["probes"].pop(),  # a probe missing
    lambda m: m["frames"][1].update(file=m["frames"][0]["file"]),  # two rows open one PNG
    lambda m: [f.update(tier1=False) for f in m["frames"]],  # a 3D frame's class contradicts its probe
    lambda m: m["probes"][0].pop("tier1"),  # a malformed probe row
])
def test_a_reference_manifest_that_is_not_the_rule_fails_uncompared(monkeypatch, tmp_path, edit):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch, edit=edit)
    status, compares, _ = _cross(monkeypatch, tmp_path, mac, ["s"])
    assert status == 1 and compares == []


def test_the_reference_must_be_metal_and_the_candidate_vulkan(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch, device="vulkan NVIDIA L4")
    assert _cross(monkeypatch, tmp_path, mac, ["s"])[0] == 1
    mac2 = _mac(tmp_path / "mac2", ["s"], monkeypatch)
    status, compares, _ = _cross(monkeypatch, tmp_path / "b", mac2, ["s"], device="metal Apple M2 Pro")
    assert status == 1 and compares == []


def test_hosts_that_disagree_on_a_probes_class_fail(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    xb = _load("examples_xbackend")
    monkeypatch.setattr(xb.replay_check, "supported", lambda: [("s", [])])
    monkeypatch.setattr(xb.replay_check, "scene_name", lambda s: s)
    monkeypatch.setattr(xb.replay_check, "daemon", lambda env, *a: None)
    compares: list = []
    _fake_engine(monkeypatch, xb.replay_check, "vulkan NVIDIA L4", tier1=range(36, 47), compares=compares)
    monkeypatch.setattr(sys, "argv", ["x", str(mac), "--out", str(tmp_path / "out")])
    assert xb.main() == 1 and compares == []


def test_a_relative_mac_dir_is_resolved(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    monkeypatch.chdir(tmp_path)
    status, _, _ = _cross(monkeypatch, tmp_path, Path("mac"), ["s"])
    assert status == 0
