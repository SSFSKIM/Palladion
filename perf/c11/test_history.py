"""Reproduce the published C1 record from actual producer files, not a copy of the table."""
import pytest

from perf.c11 import history


def test_baseline():
    old = history.baseline()
    assert len(old["frame_replay"]) == 27
    rows = [r for r in old["frame_replay"] if r["host"] == "palladion-l4" and r["slots"] == 3
            and r["width"] == 3840 and r["steps"] == 8]
    assert len(rows) == 1
    assert rows[0]["ms_per_frame"] == [105.515, 101.783]
    assert rows[0]["frames"] == 60
    assert len(old["edit_to_sheet"]) == 12
    affected = next(r for r in old["edit_to_sheet"] if r["host"] == "palladion-l4"
                    and r["case"] == "expr_surface-exprir")
    assert affected["reported_take"] == 4 and affected["disturbed"]
    assert affected["reported_s"] == pytest.approx(0.447, abs=0.0005)
    assert len(old["frame_cache"]) == 4
    assert len(old["expressions"]) == 2
    assert all(r["host"] == "mini" and r["reps"] == 3 for r in old["synthetic_sink"])
    assert any(r["size"] == "4k" and r["path"] == "hardware" and
               round(r["fps_end_to_end"][-1]) == 98 for r in old["synthetic_sink"])


def test_replay_audit_refuses_partial_gpu_timestamps(monkeypatch):
    original = history.checked

    def missing_clock(take, name):
        data = original(take, name)
        if name == "replay.jsonl" and take.name == "w3d-take2":
            data[0].update(gpu_measured=59, gpu_missing=1)
        return data

    monkeypatch.setattr(history, "checked", missing_clock)
    with pytest.raises(ValueError, match="timestamp"):
        history.replay_audit()


def test_bad_digest(tmp_path):
    (tmp_path / "SHA256SUMS").write_text("0" * 64 + "  replay.jsonl\n")
    (tmp_path / "replay.jsonl").write_text("{}\n")
    with pytest.raises(ValueError, match="checksum"):
        history.checked(tmp_path, "replay.jsonl")
