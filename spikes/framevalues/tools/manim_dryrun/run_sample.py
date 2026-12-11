#!/usr/bin/env python3
"""Run dryrun.py over a range of the seeded sample, a few processes at a time.

    python3 run_sample.py <reference root> <scratch dir> <python with manim 0.20.1> \
        --from 0 --to 60 [--jobs 4] [--timeout 2400]

Each item's entry `source/` is copied to <scratch>/work/<idx>/ (videos and transcripts left out),
every Tex/ and texts/ cache found in it is merged into work/<idx>/media/{Tex,texts} so Manim
reuses the rendered SVGs, and dryrun.py runs there under `nice`. Output goes to
<scratch>/out/<idx>.json, logs to <scratch>/logs/<idx>.log; the work copy is deleted after.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent


def prepare(root: Path, scratch: Path, item) -> Path:
    src = root / item["entry"] / "source"
    work = scratch / "work" / str(item["idx"])
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    subprocess.run(["rsync", "-a", "--exclude", "*.mp4", "--exclude", "*.mov", "--exclude", "*.jsonl",
                    "--exclude", "partial_movie_files", "--exclude", "*.wav", "--exclude", "videos/", f"{src}/", f"{work}/src/"],
                   check=True)
    media = work / "media"
    for sub in ("Tex", "texts"):
        (media / sub).mkdir(parents=True, exist_ok=True)
        for d in (work / "src").glob(f"**/{sub}"):
            if d.is_dir():
                for f in d.iterdir():
                    if f.is_file() and not (media / sub / f.name).exists():
                        shutil.copy2(f, media / sub / f.name)
    return work


def run_one(root, scratch, py, item, timeout, max_load=None):
    idx = item["idx"]
    while max_load and os.getloadavg()[0] >= max_load:
        time.sleep(15)
    out = scratch / "out" / f"{idx}.json"
    log = scratch / "logs" / f"{idx}.log"
    if out.exists():
        return idx, "cached"
    work = prepare(root, scratch, item)
    script = work / "src" / Path(item["script"]).relative_to("source")
    res = f"{item['res'][0]}x{item['res'][1]}"
    cmd = ["nice", "-n", "10", py, "-B", str(HERE / "dryrun.py"), "--script", str(script),
           "--scene", item["scene"], "--fps", str(item["fps"]), "--res", res,
           "--media", str(work / "media"), "--out", str(out)]
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1", MPLBACKEND="Agg",
               PATH="/Library/TeX/texbin:" + os.environ.get("PATH", ""))
    t0 = time.time()
    with open(log, "w") as lf:
        try:
            p = subprocess.run(cmd, stdout=lf, stderr=subprocess.STDOUT, env=env, timeout=timeout,
                               cwd=script.parent)
            status = f"rc={p.returncode}"
        except subprocess.TimeoutExpired:
            status = "timeout"
    if not out.exists():
        out.write_text(json.dumps({"ok": False, "error_type": status, "frames": []}))
    shutil.rmtree(work, ignore_errors=True)
    return idx, f"{status} {time.time() - t0:.0f}s"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("root")
    ap.add_argument("scratch")
    ap.add_argument("python")
    ap.add_argument("--from", dest="lo", type=int, default=0)
    ap.add_argument("--to", dest="hi", type=int, default=60)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--timeout", type=int, default=2400)
    ap.add_argument("--max-load", type=float, default=None, help="start an item only below this 1-min load")
    ap.add_argument("--only", default=None, help="comma-separated idx list instead of a range")
    a = ap.parse_args()
    root, scratch = Path(a.root), Path(a.scratch)
    (scratch / "out").mkdir(parents=True, exist_ok=True)
    (scratch / "logs").mkdir(parents=True, exist_ok=True)
    order = json.loads((scratch / "sample.json").read_text())["order"]
    if a.only:
        want = {int(x) for x in a.only.split(",")}
        items = [it for it in order if it["idx"] in want]
    else:
        items = order[a.lo:a.hi]
    with ThreadPoolExecutor(a.jobs) as ex:
        for idx, st in ex.map(lambda it: run_one(root, scratch, a.python, it, a.timeout, a.max_load), items):
            print(idx, st, flush=True)


if __name__ == "__main__":
    main()
