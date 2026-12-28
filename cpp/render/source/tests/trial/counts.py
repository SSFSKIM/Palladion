#!/usr/bin/env python3
"""How many of the overlay's tiles are empty, of one value, or stored, over whole films, and what of memory a frame then writes and
reads for them; no time is measured. counts.py BIN OUT FILM.pldn:FRAMES... [--check | --only-check-4k]: with --check every arm of
rows.py makes a file of the film's first 90 frames first, with the API's validation on; the other does so at 4K, and counts nothing."""
import json
import os
from pathlib import Path
from statistics import mean, median
import subprocess
import sys

import rows

large = "--only-check-4k" in sys.argv
args = [x for x in sys.argv[1:] if not x.startswith("--")]
where, out = Path(args[0]), Path(args[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
(out / "rt").mkdir(exist_ok=True, mode=0o700)
base = {k: v for k, v in os.environ.items() if not k.startswith(("PALLADION_GPU_", "PLD_"))}
base.update(PALLADION_RUNTIME_DIR=str(out / "rt"), PALLADION_SELF_CHECK="0", PLD_LAYERS="1", PLD_CONSUME="in-place")


def run(film, count, size, mode, how, env, tag):
    path = out / f"{tag}.json"
    path.unlink(missing_ok=True)
    r = subprocess.run([where / "pld-source-2d", film, path, *map(str, (count, *size)), mode, "hardware", "4", "16", "4", "1", "coverage2d", how], env={**base, **env},
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=1700)
    for movie in out.glob("*.mp4"):
        movie.unlink()
    if r.returncode:
        raise RuntimeError(f"{tag}: {r.stdout[-1500:]}")
    got = json.loads(path.read_text())
    path.unlink()
    return got


report, failed = {}, 0
for item in args[2:]:
    film, frames = item.rsplit(":", 1)
    name = Path(film).stem
    if large or "--check" in sys.argv:
        for arm, env in rows.ARMS.items():
            try:
                run(film, 90, (3840, 2160) if large else (1920, 1080), "encode-verify", "runs-10", env, f"{name}-check")
                print(f"{name}: {arm}: 90 frames{' at 4K' if large else ''} with validation, clean", flush=True)
            except Exception as e:
                failed += 1
                print(f"{name}: {arm}: FAILED: {e}", flush=True)
    for size in () if large else ((1920, 1080), (3840, 2160)):
        try:
            told = out / "cells.txt"
            told.unlink(missing_ok=True)
            got = run(film, frames, size, "rate", "runs", {"PLD_SURFACE": "10", "PLD_TRIAL_OUT": "count", "PLD_TRIAL_CELLS": str(told), "VK_LOADER_LAYERS_DISABLE": "~implicit~"}, f"{name}-{size[1]}")
            lines = [list(map(int, x.split()[1:])) for x in told.read_text().splitlines()][-got["drawn"]:]
            every = ((size[0] + 15) // 16) * ((size[1] + 15) // 16)
            lines = [x if sum(x) else [every, 0, 0, 0] for x in lines]
            if any(sum(x) != every for x in lines):
                raise ValueError("tiles do not add up (another form made the output, or a view shows)")
        except Exception as e:
            failed += 1
            print(f"{name} {size[1]}: FAILED: {e}", flush=True)
            continue
        kinds = {k: [x[i] / every for x in lines] for i, k in enumerate(("empty", "one value", "opaque pixels", "other pixels"))}
        stored = [(x[2] * 2048 + x[3] * 4096) / 1e6 for x in lines]
        row = dict(frames=int(frames), new=got["drawn"], tiles=every, stored_mb=dict(mean=mean(stored), median=median(stored), p90=rows.quantile(stored, .9), most=max(stored)),
                   records_mb=every * 16 / 1e6, surface_mb=size[0] * size[1] * 3 / 1e6,
                   **{k: dict(mean=mean(v), median=median(v), p90=rows.quantile(v, .9), most=max(v)) for k, v in kinds.items()})
        report[f"{name}-{size[1]}"] = row
        print(f"{name:18} {size[1]:4} {row['new']:5} new of {frames:>5}  " + "  ".join(f"{k} {100 * row[k]['median']:.1f}/{100 * row[k]['p90']:.1f}/{100 * row[k]['most']:.1f}%" for k in kinds)
              + f"  stored MB {row['stored_mb']['median']:.2f}/{row['stored_mb']['p90']:.2f}/{row['stored_mb']['most']:.2f} (mean {row['stored_mb']['mean']:.2f})  records {row['records_mb']:.2f}  surface {row['surface_mb']:.1f}", flush=True)
        (out / "counts.json").write_text(json.dumps(report, indent=1) + "\n")
sys.exit(bool(failed))
