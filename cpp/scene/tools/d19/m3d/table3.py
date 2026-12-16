# table3.py <qslice3 dir>: M3d's comparison read back (untouched rows; nothing timed here). Per block and head, each seed's
# row value, the median of the seed rows (a head's figure), the quartiles, and the seeds under the other head's median.
import json, re, statistics, sys
from pathlib import Path
out = Path(sys.argv[1])
rows = {}
rejected = 0
for f in sorted(out.glob("*.json")):
    m = re.match(r"s(\d+)-(m3d|base)-(w_math-s8-production|w_math-s8|w_math-s1|deep_7143-s8)\.json$", f.name)
    if not m: continue
    seed, head, block = int(m.group(1)), m.group(2), m.group(3)
    for line in f.read_text().splitlines():
        if '"ms_per_frame"' in line:
            j = json.loads(line)
            # A refused frame is counted, not timed, and the row still prints a ms_per_frame (over the frames that were
            # not refused, or 0): such a row is no timing. Production alone carries no "complete"; it is judged on its
            # refusals alone.
            pr = j.get("production_refused", {})
            bad = [k for k in ("snapshot", "frame_key") if pr.get(k, 0)] + (["n1_refused"] if j.get("n1_refused", 0) else [])
            if not j.get("production_alone") and j.get("complete") is not True: bad.append("complete is not true")
            if bad:
                print(f"rejected {f.name}: {', '.join(bad)}", file=sys.stderr); rejected += 1; continue
            rows.setdefault(block, {}).setdefault(head, {})[seed] = j
def q(v):
    v = sorted(v); n = len(v)
    return statistics.median(v), statistics.quantiles(v, n=4)[0] if n > 1 else v[0], statistics.quantiles(v, n=4)[2] if n > 1 else v[0]
def field(block, head, key):
    return {s: j["ms_per_frame"][key] for s, j in rows.get(block, {}).get(head, {}).items()}
def line(name, a, b):
    if not a or not b: print(f"| {name} | missing | | | |"); return
    ma, la, ua = q(a.values()); mb, lb, ub = q(b.values())
    under = sum(1 for x in a.values() if x < mb)
    print(f"| {name} | {ma:.4f} (IQR {la:.4f}-{ua:.4f}, {len(a)} seeds) | {mb:.4f} (IQR {lb:.4f}-{ub:.4f}, {len(b)} seeds) "
          f"| {100 * (ma / mb - 1):+.1f}% | {under} of {len(a)} M3d seeds under base's median; M3d worst {max(a.values()):.4f}, base best {min(b.values()):.4f} |")
print("| row | M3d | #421's head | M3d against base | seeds |\n|---|---|---|---|---|")
line("W-math 8 steps, first frame", field("w_math-s8", "m3d", "n1_first_frame"), field("w_math-s8", "base", "n1_first_frame"))
line("W-math 8 steps, later frames", field("w_math-s8", "m3d", "n1_after_first"), field("w_math-s8", "base", "n1_after_first"))
line("W-math 8 steps, production alone", field("w_math-s8-production", "m3d", "snapshot"), field("w_math-s8-production", "base", "snapshot"))
line("deep 7,143 8 steps, later frames", field("deep_7143-s8", "m3d", "n1_after_first"), field("deep_7143-s8", "base", "n1_after_first"))
line("W-math 1 step, later frames", field("w_math-s1", "m3d", "n1_after_first"), field("w_math-s1", "base", "n1_after_first"))
for head in ("m3d", "base"):
    ff, pa = field("w_math-s8", head, "n1_first_frame"), field("w_math-s8-production", head, "snapshot")
    if ff and pa:
        print(f"\n{head}: W-math 8 steps first frame {q(ff.values())[0]:.4f} against its own production alone {q(pa.values())[0]:.4f} "
              f"({100 * (q(ff.values())[0] / q(pa.values())[0] - 1):+.1f}%); seeds whose first frame is under the same link's production alone: "
              f"{sum(1 for s in ff if s in pa and ff[s] <= pa[s])} of {len(ff)}")
    w = rows.get("w_math-s8", {}).get(head, {})
    if w:
        j = next(iter(w.values()))
        print(f"{head}: W-math 8 steps n1_scene_copies {j.get('n1_scene_copies')}, n1_worker_state_bytes {j.get('n1_worker_state_bytes')}")
if rejected: print(f"\n{rejected} rows rejected (named on stderr): their heads' figures are over the rows left", file=sys.stderr)
