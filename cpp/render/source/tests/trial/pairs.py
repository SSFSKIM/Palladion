#!/usr/bin/env python3
"""What each arm of the pass runs saves, frame by frame against today's run: pairs.py [DIRECTORY], one that holds FILM/held/ as
rows.py wrote it (default: results/passes.tar.gz beside this). In ms of a new frame; "quiet" is the lower of the two laps
without the graph's stamps, by the median of a frame's GPU time."""
import gzip
import json
from pathlib import Path
from statistics import mean, median
import sys
import tarfile
import tempfile

with tempfile.TemporaryDirectory() as made:
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(made)
    if len(sys.argv) < 2:
        with tarfile.open(Path(__file__).resolve().parent / "results/passes.tar.gz") as t:
            t.extractall(made, filter="data")
    read = lambda p: json.loads(gzip.decompress(p.read_bytes()))
    arm_of = lambda p: p.name[:-len(".json.gz")].split("-e-")[1]
    for film in sorted(p.parent for p in root.glob("*/held")):
        runs = {arm_of(p): read(p)["pass_ns"] for p in sorted(film.glob("held/*passes-e-*"))}
        quiet = {}
        for p in film.glob("held/*profile-e-*"):
            quiet[arm_of(p)] = min(quiet.get(arm_of(p), 1e9), read(p)["frame_gpu_ns"] / 1e6)
        frames = range(len(next(iter(runs["today"].values()))))
        out, = (x for x in runs["today"] if x.startswith("engine.out"))
        whole = {a: [sum(v[i] for v in r.values()) / 1e6 for i in frames] for a, r in runs.items()}
        print(f"{film.name}: {len(frames)} new frames; median {median(whole['today']):.3f}, mean {mean(whole['today']):.3f}, its dearest {max(whole['today']):.1f}")
        for a, r in runs.items():
            saved = median(whole["today"][i] - whole[a][i] for i in frames)
            print(f"  {a:14} a frame {median(whole[a]):.3f} (lower quarter {sorted(whole[a])[len(frames) // 4]:.3f}), output pass {median(r[out]) / 1e6:.3f}; "
                  f"saves {saved:+.3f} of today's by frame; quiet lap {quiet[a]:.3f}, saves {quiet['today'] - quiet[a]:+.3f} ({100 - 100 * quiet[a] / quiet['today']:+.0f}%)")
