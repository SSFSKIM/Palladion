"""Gate-only shot and edit pilot. No file or unchecked raw log leaves the host."""
import argparse
import json
import os
import re
import subprocess
from pathlib import Path
import tempfile

if __package__:
    from . import evidence, revision
else:
    import evidence
    import revision


def _refusal(cause):
    if not (isinstance(cause, subprocess.CalledProcessError) and cause.returncode == 76
            and isinstance(cause.cmd, list) and len(cause.cmd) == 2
            and Path(cause.cmd[0]).name == "mark.sh" and cause.cmd[1] == "--edge"):
        return None
    line = cause.output or ""
    if " pld ? " in line:
        return "process-probe"
    if " pld none " not in line:
        return "pld-process" if " pld " in line else "edge-probe"
    if " apps " in line and not line.rstrip().endswith((" apps ?", " apps none")):
        return "gpu-client"
    return "gpu-probe"


def failure(folder, jobs, cause=None):
    """Keep the failing position and a public error category, not raw process output."""
    matched = [j for j in jobs if (folder / str(j["index"])).exists()]
    if not matched:
        return dict(phase="setup", error="refused")
    job = matched[-1]
    root = folder / str(job["index"])
    phase = "edit" if (root / "edit.log").exists() else "first"
    refusal = _refusal(cause)
    if (folder / "complete").exists():
        stage = folder / "checking.json"
        error = "metal-timeout-341" if (folder/"quality-timeout").exists() else refusal or "verification"
        return dict(error=error, **(json.loads(stage.read_text()) if stage.exists() else {}))
    if (folder / "ready").exists():
        root = folder / "ready"
        job = dict(index=len(jobs), arm="redraw")
        phase = "verified-original"
    if refusal:
        edge = "after" if (root/"first.log").exists() or (root/"edit.log").exists() else "before"
        return dict(index=job["index"], arm=job["arm"], phase=edge, error=refusal)
    if isinstance(cause, revision.HostLoad):
        return dict(index=job["index"], arm=job["arm"], phase=phase, error="host-load")
    if isinstance(cause, revision.CpuSampleError):
        return dict(index=job["index"], arm=job["arm"], phase=phase, error="cpu-sample")
    logs = "\n".join(p.read_text(errors="replace") for p in root.glob("*.log"))
    error = "verification" if (root/"verification-failed").exists() else "process"
    if re.search(r"MTL4CommandQueueErrorDomain[^\n]*?(?:Code=|error )1\b", logs):
        error = "metal-timeout-341"
    elif "backend error" in logs or "MTL4CommandQueueErrorDomain" in logs:
        error = "backend"
    return dict(index=job["index"], arm=job["arm"], phase=phase, error=error)


def main(argv=()):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--workload", choices=revision.EDITS, default="vertex_form")
    parser.add_argument("--preset", choices=revision.PRESETS, default="master-1080p")
    parser.add_argument("--height", type=int, choices=revision.suite.HEIGHTS)
    parser.add_argument("--isolate-cache", action="store_true")
    parser.add_argument("--decode-quality", action="store_true")
    parser.add_argument("--store-pair", action="store_true")
    args = parser.parse_args(argv)
    job = os.environ["PALLADION_GATE_JOB"]
    validate = job == "c11-revision-check"
    evidence.require(not validate or args.workload != "unroll" or args.decode_quality,
                     "cue validation requires decoded quality")
    evidence.require(not args.decode_quality or (validate and not args.isolate_cache),
                     "decode quality needs validation with a direct redraw")
    run_id = os.environ["PALLADION_GATE_RUN_ID"]
    host = os.environ["PALLADION_GATE_MACHINE"]
    out = Path(os.environ["PALLADION_ARTIFACTS"])
    if args.store_pair:
        evidence.require((args.workload, args.preset, args.height) == ("cube_shell", "master-1080p", 2160)
                         and not args.isolate_cache and (not validate or args.decode_quality), "wrong store trial")
        plan = evidence.make_plan(revision.store_spec(host))
    else:
        plan = evidence.make_plan(revision.spec(host, args.workload, args.preset, height=args.height,
                                               verified=not args.isolate_cache, isolate_cache=args.isolate_cache))
    (out / "plan.json").write_text(json.dumps(plan, indent=2) + "\n")
    with tempfile.TemporaryDirectory(prefix="c11-revision-", dir="/tmp") as tmp:
        folder = Path(tmp) / "captures"
        try:
            revision.run(plan, folder, run_id, 8 if validate else 4, validate=validate)
            rows = revision.collect(plan, folder, validate=validate)
            if args.decode_quality:
                if __package__:
                    from . import paired_clip
                else:
                    import paired_clip
                destination = out/"decode-quality"
                destination.mkdir()
                paired_clip.capture(folder, rows, destination)
                if args.store_pair:
                    path = destination/"pair.json"
                    pair = json.loads(path.read_bytes())
                    pair["cache_replays"] = {r["arm"]: r["cache_replay"] for r in rows if r["arm"] != "redraw"}
                    revision.store_pair.match_replays(pair, pair["cache_replays"])
                    pair["store_stats"] = {r["arm"]: r["store_stats"] for r in rows}
                    path.write_text(json.dumps(pair, indent=2)+"\n")
        except (Exception, SystemExit) as exc:
            record = failure(folder, plan["jobs"], exc)
            (out / "failure.json").write_text(json.dumps(record) + "\n")
            print("C11 failed:", record, flush=True)
            raise
    if validate:
        ref = {k: rows[0][k] for k in ("plan_sha256", "binary", "host", "commit", "driver",
                                       "validation", "parity", "parity_ref", "boot")}
        (out / "checked.json").write_text(json.dumps(dict(ref, run_id=run_id)) + "\n")
        print("C11: validated original and revised files on all planned routes; no rate")
    else:
        (out / "pending.json").write_text(json.dumps(rows, indent=2) + "\n")
        print("C11: checked decoded timelines; pending same-pin validation and isolation check")


if __name__ == "__main__":
    main(None)
