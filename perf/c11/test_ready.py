"""An extra original through verification, outside the paired file timings."""
import json
from types import SimpleNamespace

import pytest

from perf.c11 import delivery, evidence, revision


def video():
    return dict(device="metal test", sink="hardware", preset="master-1080p", extent=[1920, 1080],
                rate=[60, 1], cache=False, package_hash="a"*64, render_epoch="b"*64, preset_key="c"*64,
                readbacks=0, sources={"rendered": 522}, committed=522, drained=True,
                decoded_sha256="d"*64, review_clip_sha256="e"*64, codec="hevc",
                timeline=[[f"{n:064x}", "rendered"] for n in range(522)])


def test_one_file_verified_before_teardown_with_both_clocks(tmp_path, monkeypatch):
    job = evidence.make_plan(revision.spec("mini", "vertex_form", "master-1080p"))["jobs"][0]
    events = []
    def launch(cmd, **kwargs):
        assert "--no-cache" in cmd and "--encode" in cmd and cmd[-1].endswith("/first")
        events.append("launch")
        return SimpleNamespace(returncode=0)

    def verify(path):
        events.append("verify")
        return video()

    (tmp_path / "daemon.log").write_text("palladiond: device: backend=metal adapter=test driver=27 validation=off")
    report = dict(builder_seconds=.5, jobs=[dict(job_seconds=1, stages=[["solve", .1]], write_seconds=.2),
                                          dict(job_seconds=2, frame_bytes_read_on_cpu=0, host_barriers=0)])
    (tmp_path / "first").mkdir()
    (tmp_path / "first/report.json").write_text(json.dumps(report))
    monkeypatch.setattr(revision.subprocess, "run", launch)
    monkeypatch.setattr(delivery, "verify", verify)
    monkeypatch.setattr(delivery, "device", lambda *a, **k: dict(validation=False, device="metal test", driver="27"))
    readings = iter([10, 20, 80])
    def clock():
        events.append("clock")
        return next(readings)
    monkeypatch.setattr(revision, "time", SimpleNamespace(monotonic_ns=clock))
    receipt = revision._take(tmp_path, job, {}, False, ready=True)
    assert events == ["clock", "launch", "clock", "verify", "clock"]
    assert receipt["file_ns"] == 10 and receipt["verified_ns"] == 70
    assert receipt["video"]["review_clip_sha256"] == "e"*64
    assert "timeline" not in receipt["video"]
    assert receipt["stages"]["build_stages_s"] == [["solve", .1]]


def test_extra_decode_failure_not_confused_with_launch_failure(tmp_path):
    from perf.c11 import pilot
    plan = evidence.make_plan(revision.spec("mini", "vertex_form", "master-1080p", verified=True))
    (tmp_path/"0").mkdir()
    folder = tmp_path/"ready"
    folder.mkdir()
    assert pilot.failure(tmp_path, plan["jobs"])["error"] == "process"
    (folder/"verification-failed").touch()
    report = pilot.failure(tmp_path, plan["jobs"])
    assert report["phase"] == "verified-original" and report["error"] == "verification"


def test_single_verified_original_is_not_a_fifth_file_in_the_paired_rate():
    plan = evidence.make_plan(revision.spec("mini", "vertex_form", "master-1080p", verified=True))
    original = video()
    original["keys_sha256"] = evidence.digest([k for k, _ in original.pop("timeline")])
    rows = [dict(j, files=[original, {}], driver="27", device="metal test",
                 first_ns=100, commit="a"*40) for j in plan["jobs"] if j["arm"] == "redraw"]
    with pytest.raises(ValueError, match="verified"):
        evidence._direct_encode(rows)
    ready = dict(file_ns=110, verified_ns=150, device="metal test", driver="27",
                 validation=False, video=dict(original, review_clip_sha256="f"*64))
    rows[0]["verified_original"] = ready
    result = evidence._direct_encode(rows)
    assert result["takes"] == 4 and result["committed"] == 4*522
    assert result["fps"] == 522*1e9/100
    assert result["verified_original"]["verified_ns"] == 150
    for bad in [dict(ready, file_ns=151), dict(ready, validation=True), dict(ready, driver="other"),
                dict(ready, video=dict(original, decoded_sha256="9"*64)),
                dict(ready, video=dict(original, keys_sha256="a"*64)),
                dict(ready, video=dict(original, cache=True))]:
        rows[0]["verified_original"] = bad
        with pytest.raises(ValueError):
            evidence._direct_encode(rows)
