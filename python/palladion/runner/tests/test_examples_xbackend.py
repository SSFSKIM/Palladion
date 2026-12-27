"""examples-xbackend (examples/tools/examples_xbackend.py) and the every-frame set the job xbackend-carrier leaves
for it (replay_check.py --xbackend-only: xbackend_only, xbackend_frames, pack_frames, unpack_frames): every scene of
examples/SUPPORTED is compared or fails; every frame of the kept render is carried, decoded to its recorded bytes and
compared by id under the profile of its class, which comes from the render manifest's `tier1` and is never guessed;
the reference comes from Metal and the candidate from Vulkan; a frame that fails fails the job, and the failures read
as a table; the carrier prints its bytes against the gate's cap and fails above it."""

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
COUNT = 12
TIER1 = range(4, 8)
W, H = 4, 2


def _pixels(device: str, f: int, kind: str, differ: bool) -> bytes:
    """A frame's buffer: the same on both hosts unless `differ`, then the Vulkan one is off by a code."""
    base = bytes((f * 7 + i * (3 if kind == "rgba" else 1)) % 251 for i in range(W * H * 4))
    if differ and device.startswith("vulkan") and kind == "rgba":
        return bytes((b + 1) % 256 for b in base)
    return base


def _fake_engine(monkeypatch, mod, device: str, tier1=TIER1, renders=None, compares=None, compare_status=0,
                 differ=True, classed=True, report=None):
    """Fakes the subprocesses: `palladion render --entity` (what render_every runs) and pld-compare (one `subprocess`
    module serves both scripts, so one fake answers all)."""

    def run(cmd, **_kw):
        if cmd[0].endswith("pld-compare"):
            if compares is not None:
                compares.append(cmd)
            ent = {"pixels": W * H, "differing": 0, "fraction": 0.0} if "--entity" in cmd else None
            rep = report(cmd) if callable(report) else report or {"size": [W, H], "max_abs_code": 1, "pixels_over": {"0": 8, "1": 0, "3": 0, "8": 0},
                             **({"entity": ent} if ent else {}),
                             "checks": [{"check": "max_abs_code <= 1", "pass": compare_status == 0, "value": "1"}]}
            status = compare_status if not callable(report) else int(not all(c["pass"] for c in rep["checks"]))
            return subprocess.CompletedProcess(cmd, status, json.dumps(rep), "")
        if renders is not None:
            renders.append(cmd)
        assert Path(cmd[2]).is_absolute(), f"the native renderer runs at cwd=/ and needs an absolute package: {cmd}"
        assert cmd[1] == "render" and "--entity" in cmd and "--no-cache" in cmd and "--no-reuse" in cmd, cmd
        d = Path(cmd[cmd.index("--out") + 1])
        (d / "frames").mkdir(parents=True)
        frames = []
        for f in range(COUNT):
            (d / "frames" / f"{f:06d}.rgba").write_bytes(_pixels(device, f, "rgba", differ))
            (d / "frames" / f"{f:06d}.entity").write_bytes(_pixels(device, f, "entity", differ))
            frames.append({"frame": f, "file": f"frames/{f:06d}.rgba", **({"tier1": f in tier1} if classed else {})})
        (d / "frames.json").write_text(json.dumps({"device": device, "width": W, "height": H, "frames": frames}))
        return subprocess.CompletedProcess(cmd, 0, "", "")

    monkeypatch.setattr(mod.subprocess, "run", run)


# --- the reference side (replay) ------------------------------------------------------------------


def test_every_frame_is_carried_with_its_class_and_decodes_to_its_bytes(monkeypatch, tmp_path):
    renders: list = []
    _fake_engine(monkeypatch, RC, "metal Apple M2 Pro", renders=renders)
    result: dict = {"failures": []}
    RC.xbackend_frames(tmp_path / "scene.pldn", COUNT, ["--preset", "preview"], {}, tmp_path / "s", tmp_path / "x",
                       result)
    assert result["failures"] == [] and len(renders) == 1
    assert not (tmp_path / "s").exists(), "the raw frames are removed once packed"
    m = json.loads((tmp_path / "x" / "frames.json").read_text())
    assert m["count"] == COUNT and m["device"] == "metal Apple M2 Pro" and m["format"] == RC.XB_FORMAT
    assert [f["frame"] for f in m["frames"]] == list(range(COUNT))
    decoded = list(RC.unpack_frames(tmp_path / "x", m))
    for f, rgba, ent in decoded:
        assert f["tier1"] == (f["frame"] in TIER1) == ("entity" in f) == (ent is not None)
        assert rgba == _pixels("metal", f["frame"], "rgba", True)
        if ent is not None:
            assert ent == _pixels("metal", f["frame"], "entity", True)


def test_a_render_manifest_without_the_class_is_refused_by_name(monkeypatch, tmp_path):
    _fake_engine(monkeypatch, RC, "metal Apple M2 Pro", classed=False)
    result: dict = {"failures": []}
    RC.xbackend_frames(tmp_path / "p", COUNT, [], {}, tmp_path / "s", tmp_path / "x", result)
    assert result["failures"] and '"tier1"' in result["failures"][0] and "guessed" in result["failures"][0]
    assert not (tmp_path / "x" / "frames.json").exists()


def test_a_render_of_other_frames_is_refused(monkeypatch, tmp_path):
    _fake_engine(monkeypatch, RC, "metal Apple M2 Pro")
    result: dict = {"failures": []}
    RC.xbackend_frames(tmp_path / "p", COUNT + 1, [], {}, tmp_path / "s", tmp_path / "x", result)
    assert result["failures"] and not (tmp_path / "x" / "frames.json").exists()


def test_the_carrier_carries_only_from_a_metal_render(monkeypatch, tmp_path):
    run = tmp_path / "run"
    run.mkdir()
    (run / "frames.json").write_text(json.dumps({"device": "vulkan NVIDIA L4", "frames": [{"frame": 0}]}))
    (run / "report.json").write_text(json.dumps({"preset": "preview", "size": [W, H]}))
    renders: list = []
    _fake_engine(monkeypatch, RC, "metal Apple M2 Pro", renders=renders)
    result: dict = {"failures": []}
    RC.carry(run, tmp_path / "x", {}, tmp_path / "s", result)
    assert result["failures"] and "Metal" in result["failures"][0] and renders == []


def _kept(replay: Path, scene: str) -> Path:
    run = replay / scene / "run"
    run.mkdir(parents=True)
    (run / "frames.json").write_text(json.dumps({"device": "metal Apple M2 Pro",
                                                 "frames": [{"frame": i} for i in range(COUNT)]}))
    (run / "report.json").write_text(json.dumps({"preset": "preview", "size": [W, H]}))
    (run / "scene.pldn").write_bytes(b"package of " + scene.encode())
    (run / "scene.sheet.png").write_bytes(b"not carried")
    return run


def _carrier(monkeypatch, tmp_path, scenes, kept=None, renders=None) -> int:
    replay = tmp_path / "replay"
    for s in kept if kept is not None else scenes:
        _kept(replay, s)
    _fake_engine(monkeypatch, RC, "metal Apple M2 Pro", renders=renders)
    monkeypatch.setattr(RC, "daemon", lambda env, *a: None)
    monkeypatch.setattr(RC, "scene_name", lambda s: s)
    monkeypatch.delenv("PALLADION_ARTIFACTS", raising=False)
    monkeypatch.setattr(sys, "argv", ["x", "--out", str(tmp_path / "out"), "--xbackend-only", str(replay), *scenes])
    return RC.main()


def test_the_carrier_alone_over_a_replays_run_directories(monkeypatch, tmp_path, capsys):
    renders: list = []
    assert _carrier(monkeypatch, tmp_path, ["s"], renders=renders) == 0
    out = tmp_path / "out" / "s"
    m = json.loads((out / "xbackend" / "frames.json").read_text())
    assert m["count"] == COUNT
    # The node holds what examples-xbackend reads, and the package carried from is the copy it renders.
    assert sorted(x.name for x in (out / "run").iterdir()) == sorted(RC.CARRIED_RUN)
    assert (out / "run" / "scene.pldn").read_bytes() == b"package of s"
    assert [Path(c[2]) for c in renders] == [(out / "run" / "scene.pldn").resolve()]
    text = capsys.readouterr().out
    carried = (out / "xbackend" / "frames.bin").stat().st_size
    total = sum(f.stat().st_size for f in (tmp_path / "out").rglob("*") if f.is_file())
    assert f"s: carried {carried} bytes" in text
    assert f"the node holds {total} bytes" in text and "cap of 128 MiB" in text and "FAIL" not in text


def _sized(monkeypatch, made: dict) -> None:
    """Each scene's set made `made[scene]` bytes once packed (beside about 3 kB of manifests and package)."""
    real = RC.pack_frames

    def pack(render, m, out, threads=None):
        r = real(render, m, out, threads)
        (out / "frames.bin").write_bytes(b"\0" * made[out.parent.name])
        return r

    monkeypatch.setattr(RC, "pack_frames", pack)


def test_the_carrier_at_the_cap_fails_and_names_a_group_for_a_second_job(monkeypatch, tmp_path, capsys):
    made = {"a": 3000, "b": 9000, "c": 4000}
    _sized(monkeypatch, made)
    monkeypatch.setattr(RC, "ARTIFACT_CAP", 16000)
    assert _carrier(monkeypatch, tmp_path, ["a", "b", "c"]) == 1
    text = capsys.readouterr().out
    for scene, n in made.items():
        assert f"{scene}: carried {n} bytes" in text
    assert "the node holds" in text and "FAIL: over the cap" in text
    # The fewest scenes that leave both jobs within the cap: b moves alone (the trailing b and c would not fit).
    assert "second carrier job" in text and "for the scenes b," in text and "three or more" not in text


def test_the_remedy_finds_a_split_a_largest_first_order_misses(monkeypatch):
    monkeypatch.setattr(RC, "ARTIFACT_CAP", 11)
    rows = [{"scene": s, "node_bytes": n} for s, n in zip("abcdef", (5, 5, 4, 3, 3, 2))]
    group, why = RC.second_group(rows, 0)
    assert why == "" and sum(r["node_bytes"] for r in rows if r["scene"] in group) <= 11
    assert sum(r["node_bytes"] for r in rows if r["scene"] not in group) <= 11


@pytest.mark.parametrize("made,said", [
    ({"a": 9000, "b": 9000, "c": 9000}, "three or more"),  # any two of them are over the cap
    ({"a": 3000, "b": 20000, "c": 4000}, "b: each alone is over the cap"),  # no job holds b
])
def test_the_remedy_says_when_two_jobs_are_not_enough(monkeypatch, tmp_path, capsys, made, said):
    _sized(monkeypatch, made)
    monkeypatch.setattr(RC, "ARTIFACT_CAP", 16000)
    assert _carrier(monkeypatch, tmp_path, ["a", "b", "c"]) == 1
    text = capsys.readouterr().out
    assert said in text and "No second carrier job is named" in text and "second carrier job on" not in text


def test_past_sixteen_scenes_the_remedy_claims_only_what_it_found(monkeypatch):
    monkeypatch.setattr(RC, "ARTIFACT_CAP", 11)
    sizes = (5, 5, 4, 3, 3, 2) + (0,) * 11  # a split exists (5+4+2, 5+3+3); largest first misses it
    group, why = RC.second_group([{"scene": f"s{i}", "node_bytes": n} for i, n in enumerate(sizes)], 0)
    assert group == [] and "may still exist" in why


def test_a_scene_without_a_kept_run_fails_by_name(monkeypatch, tmp_path, capsys):
    assert _carrier(monkeypatch, tmp_path, ["s", "t"], kept=["s"]) == 1
    text = capsys.readouterr().out
    assert "s: carried" in text and "t: FAIL" in text


def test_a_failing_render_is_a_failure_not_a_manifest(monkeypatch, tmp_path):
    monkeypatch.setattr(RC.subprocess, "run", lambda cmd, **kw: subprocess.CompletedProcess(cmd, 1, "", "boom"))
    result: dict = {"failures": []}
    RC.xbackend_frames(tmp_path / "p", COUNT, [], {}, tmp_path / "s", tmp_path / "x", result)
    assert result["failures"] and not (tmp_path / "x" / "frames.json").exists()


# --- the cross job ---------------------------------------------------------------------------------


def _mac(root: Path, scenes, monkeypatch, device="metal Apple M2 Pro", edit=None, differ=True) -> Path:
    for s in scenes:
        d = root / s
        (d / "run").mkdir(parents=True)
        (d / "run" / "frames.json").write_text(json.dumps({"frames": [{"frame": i} for i in range(COUNT)]}))
        (d / "run" / "report.json").write_text(json.dumps({"preset": "preview", "size": [W, H]}))
        _fake_engine(monkeypatch, RC, device, differ=differ)
        result: dict = {"failures": []}
        RC.xbackend_frames(d / "run" / "scene.pldn", COUNT, [], {}, root / f"{s}.scratch", d / "xbackend", result)
        assert not result["failures"]
        if edit:
            m = json.loads((d / "xbackend" / "frames.json").read_text())
            edit(m)
            (d / "xbackend" / "frames.json").write_text(json.dumps(m))
    return root


def _cross(monkeypatch, tmp_path, mac: Path, scenes, device="vulkan NVIDIA L4", **kw):
    xb = _load("examples_xbackend")
    compares: list = []
    _fake_engine(monkeypatch, xb.replay_check, device, compares=compares, **kw)
    monkeypatch.setattr(xb.replay_check, "daemon", lambda env, *a: None)
    monkeypatch.setattr(xb.replay_check, "supported", lambda: [(s, []) for s in scenes])
    monkeypatch.setattr(xb.replay_check, "scene_name", lambda s: s)
    monkeypatch.setattr(sys, "argv", ["x", str(mac), "--out", str(tmp_path / "out"), "--workers", "3"])
    status = xb.main()
    return status, compares, json.loads((tmp_path / "out" / "examples-xbackend.json").read_text())["rows"]


def test_every_frame_is_compared_by_id_under_its_profile(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["s"])
    assert status == 0 and len(compares) == COUNT and [r["frame"] for r in results] == list(range(COUNT))
    by_frame = {int(Path(c[2]).stem): c for c in compares}
    assert sorted(by_frame) == list(range(COUNT))
    for f, cmd in by_frame.items():
        assert cmd[3].endswith(f"/s/frames/{f:06d}.rgba")
        assert cmd[cmd.index("--profile") + 1] == ("xbackend-3d" if f in TIER1 else "within-1")
        assert ("--entity" in cmd) == (f in TIER1)
        assert cmd[cmd.index("--size") + 1] == f"{W}x{H}"
    for r in results:
        assert r["pass"] and r["max_code"] == 1 and r["beyond_1"] == 0.0
        assert (r["entity_fraction"] is None) == (r["frame"] not in TIER1)


def test_shadows_on_one_host_leave_out_the_3d_frames_colours_alone(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch, edit=lambda m: m.update(undrawn=["LAMP_SHADOWS_NOT_DRAWN"]))
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["s"])
    assert status == 0
    assert {int(Path(c[2]).stem) for c in compares} == set(range(COUNT)) - set(TIER1)
    for r in results:
        assert r["pass"] and ("colours" in r) == (r["frame"] in TIER1) and not r.get("identical")


def test_light_sampled_by_rays_is_held_to_its_noise_and_to_the_same_ids(monkeypatch, tmp_path):
    scene = "disc_method"
    mac = _mac(tmp_path / "mac", [scene], monkeypatch)
    status, compares, _ = _cross(monkeypatch, tmp_path, mac, [scene])
    assert status == 0
    for c in compares:
        assert c[c.index("--profile") + 1] == ("psnr-48" if int(Path(c[2]).stem) in TIER1 else "within-1")
    report = {"size": [W, H], "max_abs_code": 40, "pixels_over": {"0": 8, "1": 2, "3": 1, "8": 1},
              "entity": {"pixels": W * H, "differing": 1, "fraction": 0.125}, "checks": []}
    status, _, results = _cross(monkeypatch, tmp_path, mac, [scene], report=report)
    assert status == 1 and all("entity fraction" in r["why"] for r in results if r["frame"] in TIER1)


def test_identical_frames_pass_without_a_comparison(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch, differ=False)
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["s"], differ=False)
    assert status == 0 and compares == [] and all(r["identical"] and r["pass"] for r in results)
    assert all(r["isolated"] == [] and r["excepted"] == 0 for r in results)


def test_failing_frames_fail_the_job_and_read_as_a_table(monkeypatch, tmp_path, capsys):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    report = {"size": [W, H], "max_abs_code": 107, "pixels_over": {"0": 8, "1": 2, "3": 1, "8": 1},
              "entity": {"pixels": W * H, "differing": 1, "fraction": 0.125},
              "checks": [{"check": "max_abs_code <= 8", "pass": False, "value": "107"}]}
    status, _, results = _cross(monkeypatch, tmp_path, mac, ["s"], compare_status=1, report=report)
    assert status == 1 and not any(r["pass"] for r in results) and len(results) == COUNT
    assert results[0]["beyond_1"] == 0.25 and results[0]["max_code"] == 107 and results[0]["entity_fraction"] == 0.125
    assert (tmp_path / "out" / "s-000000.json").is_file()
    out = capsys.readouterr().out
    table = [line for line in out.splitlines() if line.startswith("s ")]
    assert len(table) == COUNT and "107" in table[0] and "0.125" in table[0]


def test_hosts_that_class_a_frame_differently_fail_that_frame(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["s"], tier1=range(4, 9))
    assert status == 1 and len(compares) == COUNT - 1
    assert [r["frame"] for r in results if not r["pass"]] == [8]


def test_a_candidate_without_the_class_is_refused_by_name(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["s"], classed=False)
    assert status == 1 and compares == [] and '"tier1"' in results[0]["why"]


def test_a_payload_that_does_not_decode_to_its_hash_fails(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    m = json.loads((mac / "s" / "xbackend" / "frames.json").read_text())
    m["frames"][5]["rgba"][2] = "0" * 64
    (mac / "s" / "xbackend" / "frames.json").write_text(json.dumps(m))
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["s"])
    assert status == 1 and len(compares) == 5
    assert any("frame 5's colour does not decode to its recorded SHA-256" in r.get("why", "") for r in results)


def test_a_malformed_scene_fails_and_the_next_is_still_compared(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["a", "b"], monkeypatch)
    m = json.loads((mac / "a" / "xbackend" / "frames.json").read_text())
    m["frames"][0].pop("frame")
    (mac / "a" / "xbackend" / "frames.json").write_text(json.dumps(m))
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["a", "b"])
    assert status == 1 and len(compares) == COUNT
    assert [r["pass"] for r in results if r["scene"] == "a"] == [False]
    assert all(r["pass"] for r in results if r["scene"] == "b")


def test_a_carrier_cut_short_fails_uncompared(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    b = mac / "s" / "xbackend" / "frames.bin"
    b.write_bytes(b.read_bytes()[:-1])
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["s"])
    assert status == 1 and compares == [] and "incomplete" in results[0]["why"]


def test_each_scene_reports_the_bytes_carried(monkeypatch, tmp_path, capsys):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    _cross(monkeypatch, tmp_path, mac, ["s", "missing"])
    summary = {s["scene"]: s for s in json.loads((tmp_path / "out" / "examples-xbackend.json").read_text())["scenes"]}
    carried = sum((mac / "s" / "xbackend" / n).stat().st_size for n in ("frames.json", "frames.bin"))
    assert summary["s"]["carried_bytes"] == carried and summary["s"]["frames"] == COUNT
    assert summary["missing"]["carried_bytes"] is None and summary["missing"]["fail"] == 1
    out = capsys.readouterr().out
    assert f"carried {carried} bytes" in out and "missing: 0 frames compared" in out


def test_a_supported_scene_without_artifacts_fails(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    status, _, results = _cross(monkeypatch, tmp_path, mac, ["s", "missing"])
    assert status == 1
    assert [r for r in results if r["scene"] == "missing" and not r["pass"]]


@pytest.mark.parametrize("edit", [
    lambda m: m.update(frames=[]),  # compares nothing
    lambda m: m["frames"].pop(),  # one frame short
    lambda m: m["frames"].append(dict(m["frames"][0])),  # one frame twice
    lambda m: m["frames"].reverse(),  # out of order
    lambda m: m.update(count=COUNT - 1),  # not the kept render's count
    lambda m: m.update(format="palladion.xbackend-frames/1"),  # the four-frame format
    lambda m: m.update(codec="zlib"),  # another codec
    lambda m: m["frames"][0].update(tier1=1),  # a class that is not a boolean
    lambda m: m["frames"][4].pop("entity"),  # a 3D frame without its entity ids
    lambda m: m["frames"][0].update(entity=m["frames"][4]["entity"]),  # a 2D-only frame with entity ids
])
def test_a_reference_manifest_that_is_not_the_rule_fails_uncompared(monkeypatch, tmp_path, edit):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch, edit=edit)
    status, compares, _ = _cross(monkeypatch, tmp_path, mac, ["s"])
    assert status == 1 and compares == []


def test_the_reference_must_be_metal_and_the_candidate_vulkan(monkeypatch, tmp_path):
    # The carrier refuses to pack a render that is not Metal's ...
    _fake_engine(monkeypatch, RC, "vulkan NVIDIA L4")
    result: dict = {"failures": []}
    RC.xbackend_frames(tmp_path / "p", COUNT, [], {}, tmp_path / "s", tmp_path / "x", result)
    assert result["failures"] and "Metal" in result["failures"][0] and not (tmp_path / "x" / "frames.json").exists()
    # ... and the consumer refuses a reference that names another device.
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch, edit=lambda m: m.update(device="vulkan NVIDIA L4"))
    assert _cross(monkeypatch, tmp_path, mac, ["s"])[0] == 1
    mac2 = _mac(tmp_path / "mac2", ["s"], monkeypatch)
    status, compares, _ = _cross(monkeypatch, tmp_path / "b", mac2, ["s"], device="metal Apple M2 Pro")
    assert status == 1 and compares == []


def test_a_relative_mac_dir_is_resolved(monkeypatch, tmp_path):
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    monkeypatch.chdir(tmp_path)
    status, _, _ = _cross(monkeypatch, tmp_path, Path("mac"), ["s"])
    assert status == 0


def test_a_frame_naming_another_frames_file_is_refused(monkeypatch, tmp_path):
    _fake_engine(monkeypatch, RC, "metal Apple M2 Pro")
    real = RC.subprocess.run

    def run(cmd, **kw):
        r = real(cmd, **kw)
        d = Path(cmd[cmd.index("--out") + 1])
        m = json.loads((d / "frames.json").read_text())
        m["frames"][1]["file"] = m["frames"][0]["file"]
        (d / "frames.json").write_text(json.dumps(m))
        return r
    monkeypatch.setattr(RC.subprocess, "run", run)
    with pytest.raises(RuntimeError, match="not its own file"):
        RC.render_every(tmp_path / "p", COUNT, [], {}, tmp_path / "s")


def test_a_short_buffer_is_refused(monkeypatch, tmp_path):
    _fake_engine(monkeypatch, RC, "metal Apple M2 Pro")
    real = RC.subprocess.run

    def run(cmd, **kw):
        r = real(cmd, **kw)
        (Path(cmd[cmd.index("--out") + 1]) / "frames" / "000005.entity").write_bytes(b"")
        return r
    monkeypatch.setattr(RC.subprocess, "run", run)
    with pytest.raises(RuntimeError, match="000005.entity"):
        RC.render_every(tmp_path / "p", COUNT, [], {}, tmp_path / "s")


def test_a_payload_span_shared_by_two_frames_fails_uncompared(monkeypatch, tmp_path):
    def share(m):  # the last frame's colour payload dropped and pointed at the one before it
        last, prev = m["frames"][-1], m["frames"][-2]
        assert "entity" not in last  # the last frame is 2D-only, so its colour payload ends frames.bin
        cut = last["rgba"][0]
        last["rgba"] = list(prev["rgba"])
        return cut
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    m = json.loads((mac / "s" / "xbackend" / "frames.json").read_text())
    cut = share(m)
    (mac / "s" / "xbackend" / "frames.json").write_text(json.dumps(m))
    with open(mac / "s" / "xbackend" / "frames.bin", "r+b") as f:
        f.truncate(cut)  # the file now ends where the shared span's tiling would reach
    status, compares, results = _cross(monkeypatch, tmp_path, mac, ["s"])
    assert status == 1 and compares == [] and "tile" in results[0]["why"]


def test_the_carrier_alone_refuses_an_input_linked_to_its_output(monkeypatch, tmp_path):
    # in/s is a link to out/s, a directory the check made (its marker present), so claiming out/s would empty the
    # replay the carrier reads: refused before anything is claimed.
    monkeypatch.setattr(RC, "supported", lambda: [("s", [])])
    monkeypatch.setattr(RC, "scene_name", lambda s: s)
    (tmp_path / "out" / "s" / "run").mkdir(parents=True)
    (tmp_path / "out" / "s" / RC.MARKER).write_text("x")
    (tmp_path / "out" / "s" / "run" / "keep").write_text("x")
    (tmp_path / "in").mkdir()
    (tmp_path / "in" / "s").symlink_to(tmp_path / "out" / "s")
    monkeypatch.setattr(sys, "argv", ["x", "--out", str(tmp_path / "out"), "--xbackend-only", str(tmp_path / "in")])
    with pytest.raises(SystemExit):
        RC.main()
    assert (tmp_path / "out" / "s" / "run" / "keep").is_file()


def test_the_carrier_alone_refuses_an_output_over_its_input(monkeypatch, tmp_path):
    monkeypatch.setattr(RC, "supported", lambda: [("s", [])])
    monkeypatch.setattr(RC, "scene_name", lambda s: s)
    (tmp_path / "r" / "s" / "run").mkdir(parents=True)
    (tmp_path / "r" / "s" / "run" / "keep").write_text("x")
    monkeypatch.setattr(sys, "argv", ["x", "--out", str(tmp_path / "r"), "--xbackend-only", str(tmp_path / "r")])
    with pytest.raises(SystemExit):
        RC.main()
    assert (tmp_path / "r" / "s" / "run" / "keep").is_file()


def test_reports_kept_stay_within_their_byte_budget(monkeypatch, tmp_path):
    xb = _load("examples_xbackend")
    monkeypatch.setattr(xb, "REPORT_BYTES", 10)
    monkeypatch.setattr(xb, "_kept", [0])
    assert xb.keep_report("x" * 6) and not xb.keep_report("x" * 6) and xb.keep_report("x" * 4)


def test_each_rows_excepted_pixels_are_listed_and_survive_the_report_budget(monkeypatch, tmp_path):
    def report(cmd):
        f = int(Path(cmd[2]).stem)
        iso = [{"at": [f, 1], "code": 40 + f, "ref": [0, 0, 0, 255], "cand": [9, 9, 9, 255]}] if f in TIER1 else []
        return {"size": [W, H], "max_abs_code": 40 + f if iso else 1, "pixels_over": {"0": 8, "1": len(iso), "3": len(iso),
                "8": len(iso)}, "entity": {"pixels": W * H, "differing": 0, "fraction": 0.0},
                "isolated_pixels": iso, "clustered_pixels": [],
                "checks": [{"check": "none beyond 8 codes except an isolated pixel", "pass": True, "value": "ok"}]}
    xb = _load("examples_xbackend")
    monkeypatch.setattr(xb, "REPORT_BYTES", 0)  # no per-frame file fits: the rows must still list the pixels
    monkeypatch.setattr(xb, "_kept", [0])
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    _fake_engine(monkeypatch, xb.replay_check, "vulkan NVIDIA L4", report=report)
    monkeypatch.setattr(xb.replay_check, "daemon", lambda env, *a: None)
    monkeypatch.setattr(xb.replay_check, "supported", lambda: [("s", [])])
    monkeypatch.setattr(xb.replay_check, "scene_name", lambda s: s)
    monkeypatch.setattr(sys, "argv", ["x", str(mac), "--out", str(tmp_path / "out"), "--workers", "2"])
    assert xb.main() == 0
    doc = json.loads((tmp_path / "out" / "examples-xbackend.json").read_text())
    for r in doc["rows"]:
        want = [[r["frame"], 1, 40 + r["frame"]]] if r["frame"] in TIER1 else []
        assert r["isolated"] == want and r["excepted"] == len(want) and "report" not in r
    assert doc["scenes"][0]["excepted"] == len(TIER1)
    assert not list((tmp_path / "out").glob("s-*.json"))


def test_a_frame_with_more_excepted_pixels_than_the_first_clause_allows_gives_its_count_alone(monkeypatch, tmp_path):
    def report(cmd):
        iso = [{"at": [x % W, 0], "code": 20} for x in range(65)]  # past the floor of 64 and far over 1e-4
        return {"size": [W, H], "max_abs_code": 20, "pixels_over": {"0": W, "1": W, "3": W, "8": W},
                "entity": {"pixels": W * H, "differing": 0, "fraction": 0.0}, "isolated_pixels": iso,
                "clustered_pixels": [], "checks": [{"check": "fraction of pixels beyond 1 code <= 0.0001", "pass": False,
                                                    "value": "0.5"}]}
    xb = _load("examples_xbackend")
    mac = _mac(tmp_path / "mac", ["s"], monkeypatch)
    _fake_engine(monkeypatch, xb.replay_check, "vulkan NVIDIA L4", report=report)
    monkeypatch.setattr(xb.replay_check, "daemon", lambda env, *a: None)
    monkeypatch.setattr(xb.replay_check, "supported", lambda: [("s", [])])
    monkeypatch.setattr(xb.replay_check, "scene_name", lambda s: s)
    monkeypatch.setattr(sys, "argv", ["x", str(mac), "--out", str(tmp_path / "out"), "--workers", "2"])
    assert xb.main() == 1
    rows = json.loads((tmp_path / "out" / "examples-xbackend.json").read_text())["rows"]
    assert all(r["excepted"] == 65 and r["isolated"] is None and r["isolated_over_bound"] and not r["pass"] for r in rows)


def test_a_kept_run_the_carrier_cannot_read_fails_that_scene_alone(monkeypatch, tmp_path, capsys):
    replay = tmp_path / "replay"
    (_kept(replay, "s") / "report.json").write_text(json.dumps({"size": [W, H]}))  # no preset
    assert _carrier(monkeypatch, tmp_path, ["s", "t"], kept=["t"]) == 1
    text = capsys.readouterr().out
    assert "s: FAIL" in text and "raised KeyError" in text and "t: carried" in text and "the node holds" in text
