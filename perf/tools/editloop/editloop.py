"""Edit-loop time by phase (K9.c; C1 FD16's new row): a scene run again and again against one warm
daemon, the way an agent iterates, with each run's time split by the child that owns it.

    python3 perf/tools/editloop/editloop.py --scene foundation_seams [--runs 7] [--edit OLD=NEW]
        [--flags "--size 1920x1080"] [--no-cache] --out DIR

Each run is `scene.py --lint --sheet` (the build, lint and a twelve-cell contact sheet: what an
agent looks at after an edit) on a copy of the scene's directory, so the edit never touches the
checkout. The first run warms the daemon and is not counted. Phases, from report.json:

    builder     the script's own time building the scene (C3's SDK, K1's core), with the
                measurements it asks the daemon for while it does
    protocol    what the client measured of each job beyond the daemon's own time (K3's wire)
    stages      each build stage in the daemon (K1's, K3's typeset and layout, C3's glyphs, C6's blobs)
    write       writing the .pldn
    lint        the lint job (K9's swept checks)
    sheet       the twelve cells (render, through the frame cache unless --no-cache)
    total       the run's wall time, start to exit

With `--edit OLD=NEW`, each run first replaces the text OLD in the copy with NEW, where NEW holds
`{k}`, the run's number, so every run sees an expression it has never seen (an ExprIR edit: a new
kernel for the sheet's frames). Writes DIR/editloop.json with every run and the medians.
"""

from __future__ import annotations

import argparse
import json
import os
import shlex
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def phases(report: dict, wall: float) -> dict:
    jobs = {j["job"]: j for j in report["jobs"]}
    out = {"builder": report.get("builder_seconds", 0.0)}
    out["protocol"] = sum(max(0.0, j["seconds"] - j.get("job_seconds", j["seconds"])) for j in report["jobs"])
    for name, seconds in jobs["build"].get("stages", []):
        out[f"stage:{name}"] = seconds
    out["write"] = jobs["build"].get("write_seconds", 0.0)
    out["lint"] = jobs.get("lint", {}).get("job_seconds", 0.0)
    out["sheet"] = jobs.get("sheet", {}).get("job_seconds", 0.0)
    out["sheet_rendered"] = jobs.get("sheet", {}).get("rendered", 0)
    out["total"] = wall
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--scene", required=True)
    ap.add_argument("--runs", type=int, default=7)
    ap.add_argument("--edit", default=None)
    ap.add_argument("--flags", default="")
    ap.add_argument("--no-cache", action="store_true")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    src = ROOT / "examples" / a.scene
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    # The copy sits beside the original, so the scene's project (examples/palladion.json), its
    # lock directory and its import of the SDK resolve as they do for the original.
    work = Path(tempfile.mkdtemp(prefix=f".editloop-{a.scene}-", dir=src.parent))
    runs = []
    try:
        shutil.copytree(src, work, dirs_exist_ok=True, symlinks=True)
        script = work / "scene.py"
        text = script.read_text()
        old, new = a.edit.split("=", 1) if a.edit else (None, None)
        if old is not None and old not in text:
            ap.error(f"--edit: {old!r} is not in the scene")
        flags = shlex.split(a.flags) + (["--no-cache"] if a.no_cache else [])
        for k in range(a.runs + 1):
            if old is not None:
                script.write_text(text.replace(old, new.format(k=k + 1)))
            run_out = work / "out"
            t0 = time.perf_counter()
            p = subprocess.run([sys.executable, str(script), "--lint", "--sheet", *flags, "--out", str(run_out)],
                               cwd=ROOT, capture_output=True, text=True)
            wall = time.perf_counter() - t0
            if p.returncode != 0:
                print(p.stderr[-3000:], file=sys.stderr)
                return 1
            report = json.loads((run_out / "report.json").read_text())
            if k > 0:  # the first run warms the daemon
                runs.append(phases(report, wall))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    keys = list(runs[0])
    median = {key: statistics.median(r[key] for r in runs) for key in keys}
    result = {"format": "palladion.editloop/0", "scene": a.scene, "edit": a.edit, "flags": a.flags,
              "no_cache": a.no_cache, "load": os.getloadavg(), "runs": runs, "median": median}
    (out / "editloop.json").write_text(json.dumps(result, indent=2) + "\n")
    for key in keys:
        print(f"{key:16s} {median[key] * (1 if key == 'sheet_rendered' else 1000):10.2f}"
              f"{'' if key == 'sheet_rendered' else ' ms'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
