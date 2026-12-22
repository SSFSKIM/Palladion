"""Lint's false alarms, on every finished scene of the repository (C8; the job `lint-corpus`).

Builds each `scene.py` of examples/ and perf/c11/library with `--rehearse --lint` (no device, no
audio) and holds what lint says to corpus.toml, both ways: a finding not listed there fails, and so
does a listed one no scene gives, one entry to a finding. Any error-level finding fails, listed
or not, and on a full run so does an entry whose scene is gone.

    python3 cpp/daemon/lint/tests/corpus.py [--out DIR] [--jobs N] [SCENE_DIR ...]

--out keeps corpus.json: each scene's length, findings, and lint's and the build's seconds.
"""

from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import tempfile
import tomllib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
LISTED = Path(__file__).with_name("corpus.toml")


def run(scene: str, scratch: Path) -> dict:
    out = scratch / scene
    p = subprocess.run([sys.executable, f"{scene}/scene.py", "--rehearse", "--lint", "--out", str(out)], cwd=ROOT,
                       capture_output=True, text=True, timeout=600)
    row = {"scene": scene, "status": p.returncode}
    lint = out / "scene.lint.json"
    if p.returncode or not lint.is_file():
        return {**row, "failed": p.stderr[-2000:]}
    jobs = {j["job"]: j for j in json.loads((out / "report.json").read_text())["jobs"]}
    n, d = jobs["build"]["rate"]
    return {**row, "seconds": round(jobs["build"]["frames"] * d / n, 2), "build_s": jobs["build"]["job_seconds"],
            "lint_s": jobs["lint"]["job_seconds"],
            # Lint's own: what the builder warned of (`source`) is judged by its own tests.
            "findings": [f for f in json.loads(lint.read_text())["diagnostics"]
                         if "source" not in f or f["severity"] == "error"]}


def judge(rows: list[dict], listed: list[dict]) -> list[str]:
    """What is wrong with the scenes' `rows` beside the entries `listed`: each finding a script does
    not accept answers for one entry, and each entry for one finding."""
    bad: list[str] = []
    left = list(listed)
    for r in rows:
        if "failed" in r:
            bad.append(f"{r['scene']}: exit {r['status']}\n{r['failed']}")
        for f in r.get("findings", ()):
            if "accepted" in f:
                continue
            hit = next((k for k in left if (k["scene"], k["code"]) == (r["scene"], f["code"]) and k["says"] in f["message"]), None)
            if hit:
                left.remove(hit)
            if f["severity"] == "error" or not hit:
                bad.append(f"{r['scene']}: not listed: {f['severity']} {f['code']} {f.get('file')}:{f.get('line')}: {f['message']}")
    return bad + [f"{k['scene']}: listed and not given: {k['code']} {k['says']!r}" for k in left]


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--out", type=Path)
    p.add_argument("--jobs", type=int, default=max(1, min(8, (os.cpu_count() or 2) // 2)))
    p.add_argument("scenes", nargs="*", help="scene directories (default: all of them)")
    a = p.parse_args()
    found = sorted(str(s.parent.relative_to(ROOT)) for d in ("examples", "perf/c11/library")
                   for s in (ROOT / d).glob("*/scene.py"))
    scenes = [str(Path(s)) for s in a.scenes] or found
    # A run over all of them holds the whole list, an entry whose scene is gone included.
    listed = [f for f in tomllib.loads(LISTED.read_text())["finding"] if not a.scenes or f["scene"] in scenes]
    with tempfile.TemporaryDirectory(prefix="lint-corpus-") as scratch, ThreadPoolExecutor(a.jobs) as pool:
        rows = list(pool.map(lambda s: run(s, Path(scratch)), scenes))
    bad = judge(rows, listed)
    ran = [r for r in rows if "failed" not in r]
    print(f"{len(ran)} of {len(rows)} scenes, {sum(r['seconds'] for r in ran):.0f} s of film: "
          f"{sum(len(r['findings']) for r in ran)} findings, {len(listed)} listed; lint took "
          f"{sum(r['lint_s'] for r in ran):.2f} s, at most {max((r['lint_s'] for r in ran), default=0):.2f} s")
    for line in bad:
        print(line)
    if a.out:
        a.out.mkdir(parents=True, exist_ok=True)
        (a.out / "corpus.json").write_text(json.dumps(rows, indent=1) + "\n")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
