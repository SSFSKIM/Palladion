"""A before/after pair's reading (pair.sh's runs), untimed: pair.py <runs dir>... -- each run directory named
<pair>-<before|after>-s<seed> and finished (its done-marker with unmoved stamps). Per row kind (block with its
tunables arm, package, steps) and figure (production: snapshot with frame_key, every frame of that pass a later one;
N1: its later frames, where the row has them): the median over seeds on each head, and after / before per seed (the
same seed's link layout on both heads) as a median with its range and the count of seeds where after is lower.
"""
import json
import re
import statistics
import sys
from collections import defaultdict
from pathlib import Path

NAME = re.compile(r"(\w+(?:\.tun)?)-(.+?)-s(\d+)-seed(\d+)(?:-r\d+)?\.json$")
fig = defaultdict(dict)  # (kind, package, steps, figure) -> {(arm, seed): ms}
for d in map(Path, sys.argv[1:]):
    m = re.match(r"(.+)-(before|after)-s(\d+)$", d.name)
    done = d / "done"
    if not m or not done.exists() or "failed 0 stamps same" not in done.read_text():
        print(f"skipped {d}: not a finished pair run", file=sys.stderr)
        continue
    arm = m.group(2)
    for f in sorted(d.glob("*.json")):
        n = NAME.match(f.name)
        if not n or n.group(1).startswith("threads"):
            continue
        text, dec, at = f.read_text(), json.JSONDecoder(), 0
        while (at := text.find("{", at)) >= 0:
            try:
                o, end = dec.raw_decode(text, at)
            except json.JSONDecodeError:
                at += 1
                continue
            ms = o.get("ms_per_frame")
            if isinstance(ms, dict):
                key = (n.group(1), n.group(2), int(n.group(3)))
                fig[key + ("production",)][(arm, int(n.group(4)))] = ms["snapshot_and_frame_key"]
                if "n1_after_first" in ms:
                    fig[key + ("N1 later frames",)][(arm, int(n.group(4)))] = ms["n1_after_first"]
            at = end
print("| row | steps | figure | seeds | before ms (median) | after ms (median) | after / before per seed, median (range) "
      "| seeds lower after |")
print("|---|---|---|---|---|---|---|---|")
for (kind, p, st, name), v in sorted(fig.items()):
    seeds = sorted({s for _, s in v if ("before", s) in v and ("after", s) in v})
    if not seeds:
        continue
    r = [v[("after", s)] / v[("before", s)] for s in seeds]
    b = statistics.median(v[("before", s)] for s in seeds)
    a = statistics.median(v[("after", s)] for s in seeds)
    print(f"| {kind} {p} | {st} | {name} | {len(seeds)} | {b:.4f} | {a:.4f} | {statistics.median(r):.4f} "
          f"({min(r):.4f}-{max(r):.4f}) | {sum(x < 1 for x in r)} of {len(r)} |")
