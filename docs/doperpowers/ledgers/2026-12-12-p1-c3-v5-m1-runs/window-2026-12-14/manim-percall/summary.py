"""percall.jsonl -> per scene: the median of 5 runs of (1) the updater's own µs per call (each run's mean) and
(2) the update pass's µs per call (each pass-mode run's pass total over the calls the fn-mode runs count in passes)."""
import collections
import json
import statistics
import sys

R = collections.defaultdict(lambda: collections.defaultdict(list))
for line in open(sys.argv[1]):
    d = json.loads(line)
    R[d["scene"]][d["mode"]].append(d)
loads = [float(l.split()[-1]) for l in open(sys.argv[2])] if len(sys.argv) > 2 else []
print(f"{'scene':28} {'fps':>3} {'passes':>6} {'calls':>6} {'(1) fn µs/call':>15} {'fn median':>10} "
      f"{'(2) pass µs/call':>17} {'pass µs/frame':>14} runs")
for s, m in R.items():
    fn, ps = m["fn"], m["pass"]
    calls = fn[0]["calls_in_passes"] if fn else 0
    f1 = statistics.median(r["fn_mean_us"] for r in fn) if fn and fn[0]["fn_mean_us"] is not None else None
    fmed = statistics.median(r["fn_median_us"] for r in fn) if f1 is not None else None
    f2 = statistics.median(r["pass_total_ms"] * 1e3 / calls for r in ps) if ps and calls else None
    pf = statistics.median(r["pass_total_ms"] * 1e3 / r["passes"] for r in ps) if ps and ps[0]["passes"] else None
    fmt = lambda x: f"{x:.1f}" if x is not None else "-"
    print(f"{s:28} {fn[0]['fps'] if fn else '-':>3} {ps[0]['passes'] if ps else '-':>6} {calls:>6} {fmt(f1):>15} "
          f"{fmt(fmed):>10} {fmt(f2):>17} {fmt(pf):>14} {len(fn)}+{len(ps)}")
if loads:
    print(f"one-minute load at each run's start: median {statistics.median(loads):.1f}, range {min(loads):.1f}-{max(loads):.1f}")
