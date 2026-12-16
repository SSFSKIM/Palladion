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


def test_replay_audit_prices_gpu_choice_on_other_take_and_matches_resolution():
    result = command("replay-audit")
    choices = result["in_flight"]
    assert len(choices) == 9
    assert sum(r["extra_ms"] > 0 for r in choices) == 6
    assert all(r["wall_choice"] == [3, 3] for r in choices)
    l4, = (r for r in choices if r["host"] == "palladion-l4" and r["workload"] == "W-3d"
           and r["width"] == 1920)
    assert l4["gpu_choice"] == [1, 1]
    assert l4["extra_ms"] == (34.357 - 29.083) * 60
    assert l4["wall_ms_1"] == [33.717, 34.357]
    assert l4["gpu_median_ms_3"] == [28.7867, 28.8911]
    scaled = result["area_projection"]
    assert len(scaled) == 9
    tile, = (r for r in scaled if r["transparency"] == "tile" and r["slots"] == 1 and r["sync"] == "oracle")
    assert tile["predicted_ms"] == 4 * 74.908
    assert tile["actual_ms"] == 202.765
    assert tile["repeat_ms"] == 202.72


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
    checked.write_text(json.dumps(ref))
    # The validator can write its artifact before the enclosing gate is
    # marked lost. A file alone must not certify the next timed run.
    command(*args, expect=2)
    assert not out.exists()
    receipt = tmp_path / "validation-summary.json"
    args += ["--check-summary", receipt]
    node = dict(job="c11-revision-check", machine="mini", status="pass")
    control = dict(timed, run_id="b", nodes=[node], lost={})
    for bad in (dict(control, dirty=True), dict(control, changed_during_run=True),
                dict(control, run_id="other"), dict(control, commit="f"*40),
                dict(control, nodes=[dict(node, status="lost")]),
                dict(control, lost={"mini": "lost at cleanup"}), dict(control, nodes=[]),
                dict(control, nodes=[dict(node, machine="palladion-l4")])):
        receipt.write_text(json.dumps(bad))
        command(*args, expect=2)
        assert not out.exists()
    receipt.write_text(json.dumps(control))
    for field in ("host", "plan_sha256", "binary", "driver", "commit", "parity", "validation", "parity_ref"):
        checked.write_text(json.dumps(dict(ref, **{field: None})))
        command(*args, expect=2)
        assert not out.exists()
    checked.write_text(json.dumps(ref))
    command(*args)
    assert command("report", out, "--strict")["comparisons"][0]["speedup"] == 1.25


def test_gate_coverage_distinguishes_render_from_warmed_encode(tmp_path):
    node = dict(job="examples", machine="mini", host="mac", status="pass")
    gate = dict(dirty=False, changed_during_run=False, gate_errors=[], nodes=[node], commit="a"*40)
    (tmp_path / "summary.json").write_text(json.dumps(gate))
    size = [640, 360]
    render = dict(job="render", ok=True, device="metal test", size=size, backend_errors=0, frames=24,
                  rendered=10, cached=12, reused=2)
    encode = dict(render, job="encode", rendered=0, cached=22, sink="hardware", rate=[60, 1])
    sheet = dict(job="sheet", ok=True, backend_errors=0, frames=list(range(12)), rendered=12, cached=0)
    jobs = [dict(job="build", ok=True, frames=24, rate=[60, 1]), dict(job="lint", ok=True),
            dict(job="dump", ok=True), sheet, render, encode]
    report = dict(format="palladion.run-report/0", status=0, preset="preview", size=size, cache=True, jobs=jobs)
    args = ["coverage", tmp_path, "--host", "mac"]
    for name in ("vertex_form", "expr_surface", "foundation_seams", "circle_area", "camera_pixels"):
        folder = tmp_path / "mac/examples/artifacts" / name
        folder.mkdir(parents=True)
        path = folder / "report.json"
        path.write_text(json.dumps(report))
    out = command(*args)
    assert out["render"] == dict(rendered=50, cached=60, reused=10)
    assert out["encode"] == dict(rendered=0, cached=110, reused=10)
    assert out["positions"] == 120
    assert "fps" not in json.dumps(out)
    encode.update(rendered=1, cached=21)
    path.write_text(json.dumps(report))
    assert command(*args)["encode"]["rendered"] == 1
    encode.update(cached=20)
    path.write_text(json.dumps(report))
    command(*args, expect=2)
    path.unlink()
    command(*args, expect=2)
