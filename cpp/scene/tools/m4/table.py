"""N1's M4 (C12): the timed batch read back (nothing timed here). table.py <run dir>... (batch.sh's .m4/runs/<run>;
several runs, the slices of one batch, read as one).

A row that is not complete is rejected and named on stderr, as m3d/table3.py rejects them: a cost or threads row
whose "complete" is not true or that counts a refused frame on either side, a sheet whose "ok" is not true or whose
production refused a frame, an open row with a refused frame, a rerun row not complete, a row whose process failed
or printed nothing. Each figure is over the rows left. Per row of a block and head:
  Repeats of one link (batch.sh's M4_REPS) are grouped within their seed first: a seed's figure is the median over its
  repeats, and every median over seeds is taken over those.
  verdict, random, floor  per seed the ratio production / N1 (snapshot with frame_key against describe), and N1's
                          later frames and first frame; the medians over seeds and the ratio's interquartile range.
                          Ratios are taken per seed (one link runs both sides), then their median.
  threads                 per thread count, per seed: N1 / production in frames a second, and each side's scaling
                          from one thread; then the medians of those ratios over seeds (never of absolute times
                          across seeds); with the workers' memo hits and misses summed.
  open                    per package, the median over seeds of each stage, production's and N1's, and the cold
                          sheet's whole time, N1's against production's.
  reruns                  the frames with a generator run, base and edited, and their difference.
"""
import json
import re
import statistics
import sys
from collections import defaultdict
from pathlib import Path


def objects(text):
    """The JSON objects a pld-scene run printed, one after another (some span lines)."""
    dec, at, out = json.JSONDecoder(), 0, []
    while True:
        at = text.find("{", at)
        if at < 0:
            return out
        try:
            obj, end = dec.raw_decode(text, at)
        except json.JSONDecodeError:
            at += 1
            continue
        out.append(obj)
        at = end


def med(v):
    return statistics.median(v) if v else float("nan")


def iqr(v):
    if len(v) < 2:
        return (v[0], v[0]) if v else (float("nan"), float("nan"))
    q = statistics.quantiles(v, n=4)
    return q[0], q[2]


rejected = []
rows = defaultdict(lambda: defaultdict(list))  # (block, package, steps) -> {seed: [objects of each repeat]}
NAME = re.compile(r"(verdict|random|floor|threads|open|sheet|reruns)(\.tun)?-(.+?)(?:-s(\d+))?-seed(\d+)(?:-r(\d+))?\.json$")
states = defaultdict(set)  # (block, package, steps) -> the allocator states its rows ran under
for d in sys.argv[1:]:
    # A run counts only when batch.sh finished it (its done-marker) with its stamps unmoved; a slice stopped at its end,
    # the load gate or the lock keeps the rows it finished.
    done = Path(d) / "done"
    status = done.read_text().split() if done.exists() else []
    if "stamps" not in status or status[status.index("stamps") + 1] != "same":
        rejected.append(f"{d}: the whole run ({'no done-marker' if not status else ' '.join(status)})")
        continue
    rcs, tuns = {}, {}
    tsv = Path(d) / "rows.tsv"
    if tsv.exists():
        for line in tsv.read_text().splitlines()[1:]:
            f = line.split("\t")
            rcs[f[0]] = int(f[4])
            tuns[f[0]] = f[7] if len(f) > 7 else "unrecorded"
    alloc = {}
    a = Path(d) / "allocator.txt"
    for line in (a.read_text().splitlines() if a.exists() else []):
        k, _, v = line.partition(" ")
        alloc[k] = v
    for f in sorted(Path(d).glob("*.json")):
        m = NAME.match(f.name)
        if not m:
            continue
        block, pkg, steps, seed = m.group(1), m.group(3), int(m.group(4) or 1), int(m.group(5))
        if m.group(2):
            pkg += " (tunables)"
        obj = objects(f.read_text())
        name = f.name[:-5]
        why = []
        if not obj:
            why.append("no output")
        if name not in rcs:
            why.append("no exit status recorded")
        elif rcs[name] != 0:
            why.append(f"rc {rcs[name]}")
        main = next((o for o in obj if "ms_per_frame" in o), None)
        if block in ("verdict", "random", "floor"):
            if not main:
                why.append("no cost line")
            else:
                pr = main.get("production_refused", {})
                why += [k for k in ("snapshot", "frame_key") if pr.get(k, 0)]
                if main.get("n1_refused", 0):
                    why.append("n1_refused")
                if main.get("complete") is not True:
                    why.append("complete is not true")
        elif block == "threads":
            last = next((o for o in reversed(obj) if "complete" in o and "threads" not in o), None)
            if not last or last.get("complete") is not True:
                why.append("complete is not true")
        elif block == "sheet":
            s = obj[0] if obj else {}
            if s.get("ok") is not True:
                why.append("ok is not true")
            if s.get("production_refused", 0):
                why.append("production refused a frame")
        elif block == "open":
            o = obj[0] if obj else {}
            if any(v.get("refused", 0) for k, v in o.items() if k.startswith("worker_s")):
                why.append("a refused frame")
        elif block == "reruns":
            if not obj or obj[-1].get("complete") is not True:
                why.append("complete is not true")
        if why:
            rejected.append(f"{d}/{f.name}: {', '.join(why)}")
            continue
        rows[(block, pkg, steps)][seed].append(obj)
        states[(block, pkg, steps)].add((alloc.get("thp_enabled", "unrecorded"), alloc.get("thp_defrag", "unrecorded"),
                                         alloc.get("glibc", "unrecorded"), tuns.get(name, "unrecorded")))
    for name in rcs:
        if not (Path(d) / f"{name}.json").exists():
            rejected.append(f"{d}/{name}: recorded, with no output")


def one_state(k):
    """Rows of one row are compared only under one allocator state (C12's writer, 2026-12-16)."""
    if len(states[k]) == 1:
        return True
    print(f"| {k[1]} | {k[2]} | refused: its rows ran under {len(states[k])} allocator states |")
    print(f"refused {k}: allocator states {sorted(states[k])}", file=sys.stderr)
    return False


def state_note(keys):
    seen = sorted({st for k in keys for st in states[k]})
    for thp, defrag, glibc, tun in seen:
        print(f"\nAllocator state: THP {thp}, defrag {defrag}; glibc {glibc}; GLIBC_TUNABLES {tun}")


def cost_table(block):
    keys = sorted(k for k in rows if k[0] == block)
    if not keys:
        return
    print(f"\n### {block}\n")
    print("| package | steps | seeds x rows | production ms | N1 ms (describe) | production / N1, median (IQR) "
          "| N1 later frames ms | N1 first frame ms | spread within a seed, production / N1 (median over seeds) "
          "| spread across seeds, production / N1 |")
    print("|---|---|---|---|---|---|---|---|---|---|")
    for k in keys:
        if not one_state(k):
            continue
        per = {}  # seed -> its figures: each field the median over the seed's repeats, the ratio per repeat then median
        spread = {"production": [], "n1": []}  # per seed with repeats: (max - min) / median over its repeats
        reps = 0
        for seed, objs in rows[k].items():
            cs = [next(o for o in obj if "ms_per_frame" in o)["ms_per_frame"] for obj in objs]
            reps = max(reps, len(cs))
            c = {f: med([x[f] for x in cs]) for f in ("snapshot_and_frame_key", "n1_describe", "n1_after_first", "n1_first_frame")}
            c["ratio"] = med([x["snapshot_and_frame_key"] / x["n1_describe"] for x in cs if x["n1_describe"] > 0])
            per[seed] = c
            if len(cs) > 1:
                for side, f in (("production", "snapshot_and_frame_key"), ("n1", "n1_describe")):
                    v = [x[f] for x in cs]
                    spread[side].append((max(v) - min(v)) / med(v) if med(v) else 0.0)
        prod = [c["snapshot_and_frame_key"] for c in per.values()]
        n1 = [c["n1_describe"] for c in per.values()]
        ratio = [c["ratio"] for c in per.values()]
        lo, hi = iqr(ratio)
        across = {side: ((max(v) - min(v)) / med(v) if v and med(v) else 0.0) for side, v in (("production", prod), ("n1", n1))}
        within = (f"{100 * med(spread['production']):.1f}% / {100 * med(spread['n1']):.1f}%" if spread["n1"] else "-")
        print(f"| {k[1]} | {k[2]} | {len(per)} x {reps} | {ms(med(prod))} | {ms(med(n1))} | {med(ratio):.2f}x ({lo:.2f}-{hi:.2f}) "
              f"| {ms(med([c['n1_after_first'] for c in per.values()]))} "
              f"| {ms(med([c['n1_first_frame'] for c in per.values()]))} "
              f"| {within} | {100 * across['production']:.1f}% / {100 * across['n1']:.1f}% |")
    state_note(keys)


def ms(x):
    """Milliseconds to the nanosecond below 1 ms (pld-scene prints 1 ns), to 0.1 us above."""
    return f"{x:.6f}" if x < 1 else f"{x:.4f}"


def threads_table():
    keys = sorted(k for k in rows if k[0] == "threads")
    if not keys:
        return
    print("\n### threads\n")
    print("N1's laps: 1 is the whole block, each worker's cold first frame and the release's skew included (M4's slices "
          "of 2026-12-16); more is warm describes, every lap counted (`pld-scene threads --laps`).\n")
    print("| package | steps | N1 laps | threads | seeds | N1 / production (frames a second), median of seeds (each seed) "
          "| scaling from 1 thread, production | scaling, N1 | N1 frames/s (median) | memo hits / misses, all workers |")
    print("|---|---|---|---|---|---|---|---|---|---|")
    for k in keys:
        if not one_state(k):
            continue
        per_t = defaultdict(dict)  # threads -> seed -> the seed's row: frames a second the median over its repeats
        laps = sorted({o.get("laps", 1) for objs in rows[k].values() for obj in objs for o in obj if "deal" in o})
        for seed, objs in rows[k].items():
            by_t = defaultdict(list)
            for obj in objs:
                for o in obj:
                    if "threads" in o and "frames_per_s" in o:
                        by_t[o["threads"]].append(o)
            for t, os_ in by_t.items():
                per_t[t][seed] = {"frames_per_s": {side: med([o["frames_per_s"][side] for o in os_]) for side in ("production", "n1")},
                                  "workers": [w for o in os_ for w in o["workers"]]}
        one = per_t.get(1, {})
        for t in sorted(per_t):
            r = per_t[t]
            ratio = {s: o["frames_per_s"]["n1"] / o["frames_per_s"]["production"] for s, o in r.items()
                     if o["frames_per_s"]["production"] > 0}
            sp = [o["frames_per_s"]["production"] / one[s]["frames_per_s"]["production"] for s, o in r.items() if s in one]
            sn = [o["frames_per_s"]["n1"] / one[s]["frames_per_s"]["n1"] for s, o in r.items() if s in one]
            hits = sum(w[m]["hits"] for o in r.values() for w in o["workers"] for m in ("geometry", "narrow", "cut", "lattice"))
            miss = sum(w[m]["misses"] for o in r.values() for w in o["workers"] for m in ("geometry", "narrow", "cut", "lattice"))
            each = ", ".join(f"{ratio[s]:.2f}" for s in sorted(ratio))
            print(f"| {k[1]} | {k[2]} | {'/'.join(map(str, laps))} | {t} | {len(r)} | {med(list(ratio.values())):.2f} ({each}) | {med(sp):.2f} "
                  f"| {med(sn):.2f} | {med([o['frames_per_s']['n1'] for o in r.values()]):.0f} | {hits} / {miss} |")
    state_note(keys)


def open_table():
    pk = sorted({k[1] for k in rows if k[0] in ("open", "sheet")})
    if not pk:
        return
    print("\n### opening (ms, medians over seeds)\n")
    print("| package | seeds | production read / verify / create | N1 read / verify / create / analysis / resident / records "
          "| cold sheet, production | cold sheet, N1 |")
    print("|---|---|---|---|---|---|")
    for p in pk:
        if not all(one_state(k) for k in (("open", p, 1), ("sheet", p, 1)) if k in rows):
            continue
        o = rows.get(("open", p, 1), {})
        s = rows.get(("sheet", p, 1), {})

        def m(path):
            v = []
            for objs in o.values():  # per seed, the median over its repeats
                w = []
                for obj in objs:
                    x = obj[0]
                    for key in path:
                        x = x[key]
                    w.append(x)
                v.append(med(w))
            return med(v)
        prod = " / ".join(f"{m(('production_ms', k)):.2f}" for k in ("read", "verify", "create")) if o else "missing"
        n1 = " / ".join(f"{m(('n1_ms', k)):.2f}" for k in ("read", "verify", "create", "analysis", "resident", "records")) if o else "missing"
        sp = med([med([obj[0]["sheet_ms"]["production"] for obj in objs]) for objs in s.values()])
        sn = med([med([obj[0]["sheet_ms"]["n1"] for obj in objs]) for objs in s.values()])
        print(f"| {p} | {len(o)}/{len(s)} | {prod} | {n1} | {sp:.1f} | {sn:.1f} |")


def reruns_table():
    keys = sorted(k for k in rows if k[0] == "reruns")
    if not keys:
        return
    print("\n### reruns (foundation_seams' read-driven plot)\n")
    print("| package | steps | frames | frames with a generator run | generator runs | ranges |")
    print("|---|---|---|---|---|---|")
    for k in keys:
        last = next(iter(rows[k].values()))[0][-1]
        print(f"| {k[1]} | {k[2]} | {last['frames']} | {last['frames_with_a_generator_run']} | {last['generator_runs']} "
              f"| {last['ranges']} |")


for b in ("verdict", "random", "floor"):
    cost_table(b)
threads_table()
open_table()
reruns_table()
if rejected:
    print(f"\n{len(rejected)} rows rejected (each head's figures are over the rows left):", file=sys.stderr)
    for r in rejected:
        print("  " + r, file=sys.stderr)
