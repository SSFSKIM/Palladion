#!/usr/bin/env python3
"""Paired comparison of one phase between two tags of `s3 render --stats` output (same frames, same technique):
the per-frame difference, first repeat of every run discarded. Runs are counted in file order per (technique, tag).
  paired.py <stats.jsonl> <phase> <tagA> <tagB>"""
import json, statistics, sys
from collections import defaultdict
path, phase, ta, tb = sys.argv[1:5]
runs = defaultdict(list)          # (technique, tag) -> list of runs, each {frame: [ms...]}
for line in open(path):
    r = json.loads(line)
    key = (r['technique'], r['tag'])
    if r['rep'] == 0 and r['frame'] == 0:
        runs[key].append(defaultdict(list))
    if r['rep'] > 0:
        runs[key][-1][r['frame']].append(r['phases'].get(phase, 0.0))
for tech in sorted({k[0] for k in runs}):
    A, B = runs.get((tech, ta), []), runs.get((tech, tb), [])
    for i, (a, b) in enumerate(zip(A, B)):
        d = [statistics.mean(b[f]) - statistics.mean(a[f]) for f in a if f in b]
        ma = statistics.mean(x for f in a for x in a[f]); mb = statistics.mean(x for f in b for x in b[f])
        n = sum(len(v) for v in a.values())
        print(f"{tech} run {i+1}: {phase} {ta} {ma:.3f} ms, {tb} {mb:.3f} ms ({n} frames each); per-frame {tb}-{ta}: mean {statistics.mean(d):+.3f} ms "
              f"[{min(d):+.3f} .. {max(d):+.3f}] = {100*statistics.mean(d)/ma:+.1f}%")
