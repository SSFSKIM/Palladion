"""Decode quality follows the actual pair, including held positions across chunks."""
import json
from fractions import Fraction
from pathlib import Path
import subprocess

import pytest

from perf.c11 import evidence


def test_only_validation_can_request_extra_renders(monkeypatch):
    from perf.c11 import pilot
    monkeypatch.setenv("PALLADION_GATE_JOB", "c11-revision-time")
    with pytest.raises(ValueError, match="validation"):
        pilot.main(["--decode-quality"])


def test_timeout_in_reference_replay_survives_private_daemon_cleanup(tmp_path, monkeypatch):
    from perf.c11 import executor, pilot, revision

    run_root = tmp_path/"gate-runtime"
    run_root.mkdir()
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(run_root))
    for k, v in dict(PALLADION_GATE_JOB="c11-revision-check", PALLADION_GATE_MACHINE="mini",
                     PALLADION_GATE_RUN_ID="hold", PALLADION_ARTIFACTS=str(tmp_path)).items():
        monkeypatch.setenv(k, v)
    pin = dict(commit="a"*40, binary="b"*64, dirty=False)
    video = dict(package_hash="original", extent=[8, 4], committed=2, preset="preview")
    row = dict(pin, index=0, arm="redraw", validation=True, host="mini", hold="hold", boot="boot",
               device="d", driver="v", validation_level="api+shader", plan_sha256="plan",
               parity_ref="clips", files=[video, video])
    def finished(plan, folder, *args, **kwargs):
        (folder/"0").mkdir(parents=True)
        (folder/"complete").touch()

    calls = []
    def fail(cmd, *, env, **kwargs):
        calls.append(cmd[1])
        # SIGKILL bypasses Python cleanup. The gate removes only its own tree.
        assert Path(cmd[cmd.index("--out")+1]).is_relative_to(run_root)
        rt = Path(env["PALLADION_RUNTIME_DIR"])
        (rt/"palladiond-private.sock.log").write_text("private MTL4CommandQueueErrorDomain Code=1")
        return subprocess.CompletedProcess(cmd, 1, "", "")

    monkeypatch.setattr(revision, "run", finished)
    monkeypatch.setattr(revision, "collect", lambda *a, **kw: [row])
    monkeypatch.setattr(executor, "pin", lambda root: pin)
    monkeypatch.setattr(executor, "marker", lambda host: None)
    monkeypatch.setattr(subprocess, "check_output", lambda *a, **kw: b'{"package_hash":"original"}')
    monkeypatch.setattr(subprocess, "run", fail)
    with pytest.raises(RuntimeError, match="metal-timeout-341"):
        pilot.main(["--decode-quality"])
    assert calls == ["master"]
    failure = json.loads((tmp_path/"failure.json").read_text())
    assert failure["error"] == "metal-timeout-341" and failure["phase"] == "quality-first"
    assert "private" not in str(failure)
    assert not (tmp_path/"checked.json").exists()


def test_reference_must_match_every_position_and_setting():
    from perf.c11 import paired_clip
    keys = ["a"*64, "a"*64, "b"*64]
    video = dict(extent=[8, 4], rate=[60, 1], preset_key="p", render_epoch="e",
                 committed=3, keys_sha256=evidence.digest(keys))
    frames = [dict(frame=i, render_key=k, source="reused" if i == 1 else "rendered")
              for i, k in enumerate(keys)]
    delivered = dict(frames=frames)
    source = dict(format="palladion.encode/0", sink="readback", width=8, height=4,
                  rate="60/1", preset_key="p", render_epoch="e", frames=frames)
    assert paired_clip.match_source(source, video, delivered) == [1]
    drawn = [dict(f, source="rendered") for f in frames]  # frame 1 begins a chunk: drawn again, and held all the same
    assert paired_clip.match_source(dict(source, frames=drawn), video, delivered) == [1]
    for change in [dict(rate="30/1"), dict(render_epoch="z"), dict(preset_key="q"),
                   dict(sink="hardware"), dict(height=8), dict(frames=frames[:2]),
                   dict(frames=[frames[0], dict(frames[1], source="cached"), frames[2]]),
                   dict(frames=[frames[0], frames[1], dict(frames[2], render_key=frames[0]["render_key"])])]:
        with pytest.raises(ValueError):
            paired_clip.match_source(dict(source, **change), video, delivered)
    with pytest.raises(ValueError):
        paired_clip.match_source(source, video, dict(frames=delivered["frames"][::-1]))


def test_chunk_boundary_is_not_a_temporal_reset(tmp_path):
    from perf.c11 import paired_clip, suite
    if not (suite.BIN/"pld-compare").exists():
        pytest.skip("needs release pld-compare with --quality-detail")
    a, b = tmp_path/"a", tmp_path/"b"
    # The only difference is the first new position of the second window.
    a.write_bytes(bytes(5*12))
    b.write_bytes(bytes(3*12) + bytes([7]) + bytes(2*12-1))
    pts = [Fraction(i, 60) for i in range(5)]
    def compare(capacity, folder):
        return paired_clip.compare(a, b, [4, 2], [60, 1], pts, [1, 2, 3, 4],
                                   tmp_path/folder, budget=capacity*12)
    whole = compare(5, "whole")
    parts = compare(3, "parts")
    assert parts["metrics"] == whole["metrics"]
    assert parts["metrics"]["temporal"]["held_drift_positions"] == [3, 4]
    assert parts["metrics"]["planes"]["Y"]["peak_position"] == 3
    assert [p["start"] for p in parts["windows"]] == [0, 2]
    assert parts["all_windows_pass"]
    b.write_bytes(bytes(3*12) + bytes([255]) + bytes(2*12-1))
    assert not compare(3, "low")["all_windows_pass"]  # retain a bad comparison
    pts[3] = pts[2]
    with pytest.raises(ValueError):
        compare(3, "duplicate")
    pts[3] = Fraction(3, 60)
    b.write_bytes(bytes(4*12))
    with pytest.raises(ValueError):
        compare(3, "short")
