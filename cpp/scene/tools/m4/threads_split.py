"""N1's thread-scaling split (C12's writer, 2026-12-16; untimed): threads_split.py <runs dir>, over threads_split.sh's
rows. Per package and arm (counters, laps, open): frames a second and scaling from 1 thread, production beside; each
lane's start after the release, its first frame, its first lap's end; the latest lane's end over the median; with laps,
the warm frames a second; then each lane's warm cost per frame by thread count.
"""
import glob
import json
import os
import re
import statistics
import sys
from collections import defaultdict
d = sys.argv[1]
res = defaultdict(lambda: defaultdict(list))  # (pk, arm) -> threads -> [rows]
for f in sorted(glob.glob(os.path.join(d, "*.json"))):
    m = re.match(r"(.+)-c(\w+)-l(\d+)-o([\w-]+)-r(\d+)\.json", os.path.basename(f))
    pk, c, l, o, r = m.groups()
    t = open(f).read(); dec = json.JSONDecoder(); at = 0
    while (at := t.find("{", at)) >= 0:
        try: obj, end = dec.raw_decode(t, at)
        except Exception: at += 1; continue
        if "workers" in obj: res[(pk, f"{c}/laps{l}/{o}")][obj["threads"]].append(obj)
        at = end
for (pk, arm), by_t in sorted(res.items()):
    base = statistics.median(o["frames_per_s"]["n1"] for o in by_t[1])
    pbase = statistics.median(o["frames_per_s"]["production"] for o in by_t[1])
    print(f"\n{pk} {arm}")
    for th in sorted(by_t):
        rows = by_t[th]
        fps = statistics.median(o["frames_per_s"]["n1"] for o in rows)
        pf = statistics.median(o["frames_per_s"]["production"] for o in rows)
        W = [w for o in rows for w in o["workers"]]
        st = statistics.median(max(w["us"]["start"] for w in o["workers"]) for o in rows)
        fi = statistics.median(statistics.median(w["us"]["first"] - w["us"]["start"] for w in o["workers"]) for o in rows)
        l1 = statistics.median(max(w["us"]["lap1"] for w in o["workers"]) for o in rows)
        # warm laps: per lane, (end - lap1); wall of warm part = max over lanes of end - max lap1? use per-lane warm rate
        laps = int(arm.split("laps")[1].split("/")[0])
        warm = None
        if laps > 1:
            frames_lane = [w["frames"] / laps for o in rows for w in o["workers"]]
            # warm throughput: total warm frames / max over lanes of (end - lap1)
            wr = []
            for o in rows:
                fr = sum(w["frames"] for w in o["workers"]) * (laps - 1) / laps
                span = max(w["us"]["end"] for w in o["workers"]) - min(w["us"]["lap1"] for w in o["workers"])
                wr.append(fr / span * 1e6)
            warm = statistics.median(wr)
        imb = statistics.median((max(w["us"]["end"] for w in o["workers"]) / max(1e-9, statistics.median(w["us"]["end"] for w in o["workers"]))) for o in rows)
        print(f"  t={th:2d} n1 {fps:10.0f} f/s x{fps/base:5.2f} | prod x{pf/pbase:5.2f} | last start {st:7.1f}us first {fi:7.1f}us lap1 end {l1:8.1f}us | end max/med {imb:4.2f}"
              + (f" | warm {warm:10.0f} f/s" if warm else ""))

print("\nwarm ns per frame per lane (median over lanes and repeats; p90 in brackets)")
lane = defaultdict(lambda: defaultdict(list))
for (pk, arm), by_t in res.items():
    laps = int(arm.split("laps")[1].split("/")[0])
    if laps < 2:
        continue
    for th, rows in by_t.items():
        for o in rows:
            for w in o["workers"]:
                lane[(pk, arm)][th].append((w["us"]["end"] - w["us"]["lap1"]) * 1e3 / (w["frames"] * (laps - 1) / laps))
for (pk, arm), by in sorted(lane.items()):
    b = statistics.median(by[1])
    print(pk, arm, "  ".join(f"t{t}: {statistics.median(v):.0f} [{sorted(v)[int(.9 * len(v))]:.0f}] x{statistics.median(v) / b:.2f}"
                             for t, v in sorted(by.items())))
