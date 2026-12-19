"""N1's per-lane warm cost per frame from batch.sh's threads rows (C12's writer, 2026-12-16), untimed reading:
lanes.py <runs dir>... -- per package, steps and arm (the run directory's name with its seed suffix -s<n> dropped),
each lane's cost per frame over its laps after the first, the median over lanes and seeds at each thread count, in us,
and against 1 thread. Rows from laps-1 runs (no warm laps) are skipped.
"""
import json
import re
import statistics
import sys
from collections import defaultdict
from pathlib import Path

cost = defaultdict(lambda: defaultdict(list))  # (package, steps, arm) -> threads -> [us a frame]
for d in map(Path, sys.argv[1:]):
    arm = re.sub(r"-s\d+$", "", d.name)
    for f in sorted(d.glob("threads-*.json")):
        m = re.match(r"threads-(.+)-s(\d+)-seed\d+", f.name)
        text, dec, at, laps = f.read_text(), json.JSONDecoder(), 0, 1
        while (at := text.find("{", at)) >= 0:
            try:
                o, end = dec.raw_decode(text, at)
            except json.JSONDecodeError:
                at += 1
                continue
            if "deal" in o:
                laps = o.get("laps", 1)
            elif "workers" in o and laps > 1:
                for w in o["workers"]:
                    cost[(m.group(1), int(m.group(2)), arm)][o["threads"]].append(
                        (w["us"]["end"] - w["us"]["lap1"]) / (w["frames"] * (laps - 1) / laps))
            at = end
print("| package | steps | arm | " + " | ".join(f"{t}" for t in (1, 2, 4, 8, 16, 32, 64)) + " |")
print("|---|---|---|" + "---|" * 7)
for (p, s, arm), by in sorted(cost.items()):
    one = statistics.median(by[1]) if 1 in by else None
    cells = []
    for t in (1, 2, 4, 8, 16, 32, 64):
        if t not in by:
            cells.append("-")
            continue
        v = statistics.median(by[t])
        cells.append(f"{v:.3f} us" + (f" ({v / one:.2f}x)" if one and t > 1 else ""))
    print(f"| {p} | {s} | {arm} | " + " | ".join(cells) + " |")
