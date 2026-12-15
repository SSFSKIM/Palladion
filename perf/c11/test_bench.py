"""Exercise the external plan/observation boundary, including CLI exit status."""
import json
from pathlib import Path
import subprocess
import sys

from perf.c11.test_evidence import spec, trial


def command(*args, expect=0):
    p = subprocess.run([sys.executable, str(Path(__file__).with_name("bench.py")), *args],
                       text=True, capture_output=True)
    assert p.returncode == expect, (p.stderr, p.stdout[:120])
    return json.loads(p.stdout) if p.stdout else {}


def test_frozen_directory(tmp_path):
    f = tmp_path / "spec.json"
    f.write_text(json.dumps(spec()))
    d = tmp_path / "run"
    command("plan", f, d)
    command("plan", f, d, expect=2)
    plan, rows = trial()
    assert json.loads((d / "plan.json").read_text()) == plan
    report = command("report", d, "--strict", expect=1)
    assert report["gaps"] and not report["comparisons"]
    assert len(report["section5"]) == 9
    assert len(report["baseline"]["frame_replay"]) == 27
    path = d / "observations.jsonl"
    path.write_text("".join(json.dumps(r) + "\n" for r in rows))
    result = command("report", d, "--strict")
    assert result["comparisons"][0]["speedup"] == 1.25
    rows[0]["validation"] = True
    path.write_text(json.dumps(rows[0]) + "\n")
    command("report", d, expect=2)
    path.write_text('{"index":1,"index":0}\n')
    command("report", d, expect=2)


def test_standby_plan_keeps_actual_machine_separate_from_reference_l4():
    from perf.c11 import executor
    for host in executor.pilot_hosts():
        plan = command("revision-spec", host, "vertex_form", "master-1080p")
        assert plan["host"] == host
        assert plan["cases"] == command("revision-spec", "palladion-l4", "vertex_form", "master-1080p")["cases"]
    command("revision-spec", "unlisted", "vertex_form", "master-1080p", expect=2)


def test_n1_refusals_are_not_speedups(tmp_path):
    for i in range(1, 13):
        for arm in ("new", "merged"):
            sample = {"steps": 8, "frames": 10, "complete": True,
                      "frames_timed": dict.fromkeys(["snapshot", "snapshot_and_frame_key", "n1_describe"], 10),
                      "ms_per_frame": {"n1_first_frame": 5, "n1_after_first": i, "snapshot": 1}}
            f = tmp_path / f"s{i}-{arm}-w_math-s8.json"
            f.write_text(json.dumps(sample))
    report = command("slice", tmp_path, "w_math", "8", "--arms", "new", "merged")
    assert report["arms"]["merged"]["n1_after_first"]["median_ms"] == 6.5
    assert report["common_seeds"] == list(range(1, 13))
    assert "speedup" not in report
    sample["complete"] = False
    f.write_text(json.dumps(sample))
    command("slice", tmp_path, "w_math", "8", "--arms", "new", "merged", expect=2)
    f.unlink()
    command("slice", tmp_path, "w_math", "8", "--arms", "new", "merged", expect=2)


def test_gate_import_requires_parity_check_on_same_pin(tmp_path):
    plan, rows = trial()
    folder = tmp_path / "gate"
    folder.mkdir()
    (folder / "plan.json").write_text(json.dumps(plan))
    for row in rows:
        row["alone"] = False
    (folder / "pending.json").write_text(json.dumps(rows))
    timed = dict(run_id="a", dirty=False, changed_during_run=False, gate_errors=[],
                 nodes=[dict(job="c11-revision-time", machine="mini", status="pass")], commit=rows[0]["commit"])
    summary = tmp_path / "summary.json"
    summary.write_text(json.dumps(timed))
    checked = tmp_path / "checked.json"
    ref = dict(run_id="b", plan_sha256=rows[0]["plan_sha256"], host="mini", driver="Metal test",
               commit=rows[0]["commit"], binary=rows[0]["binary"], validation=True, parity=True,
               parity_ref=rows[0]["parity_ref"])
    out = tmp_path / "result"
    args = ["revision-collect", folder, out, "--summary", summary, "--checked", checked, "--quiet-run", "a"]
    for field in ("host", "plan_sha256", "binary", "driver", "commit", "parity", "validation", "parity_ref"):
        checked.write_text(json.dumps(dict(ref, **{field: None})))
        command(*args, expect=2)
        assert not out.exists()
    checked.write_text(json.dumps(ref))
    command(*args)
    assert command("report", out, "--strict")["comparisons"][0]["speedup"] == 1.25
