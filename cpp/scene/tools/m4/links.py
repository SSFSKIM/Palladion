"""N1's M4 (C12): what the link seeds do across a batch's rows, read from its own logs (nothing run here).
links.py <run dir>...  (the runs table.py reads; only verdict, random and floor rows at one repeat or more)

For each row (block, package, steps) with at least 4 seeds, and each figure (N1's later frames, `n1_after_first`;
production, `snapshot_and_frame_key`), the seeds ranked by the figure (a seed's figure the median over its repeats).
  1. Does the order recur? Spearman's rank correlation between every two rows, per figure: the median and range of
     the pairwise values, and each row's mean correlation with the others.
  2. Which links are slow and fast? Each seed's mean rank over the rows, per figure: the fastest and slowest seed.
  3. Where do they differ? For N1, per row, the judged describe's phases (n1_frame_split_ms: advance, varies,
     sections, walk, list_hash, rest) of the slowest seed against the fastest: each phase's share of the gap.
Ties take their average rank. The logs print 0.1 us, so a row whose seeds' figures take fewer than RESOLVED distinct
values (some N1 rows sit at 1.2-1.3 us) is listed but kept out of the correlations, the mean ranks and the phase gap.
"""
import itertools
import json
import re
import statistics
import sys
from collections import defaultdict
from pathlib import Path

NAME = re.compile(r"(verdict|random|floor)(\.tun)?-(.+?)-s(\d+)-seed(\d+)(?:-r(\d+))?\.json$")
PHASES = ("advance", "varies", "sections", "walk", "list_hash", "rest")


def cost_line(text):
    dec, at = json.JSONDecoder(), 0
    split = None
    main = None
    while (at := text.find("{", at)) >= 0:
        try:
            o, end = dec.raw_decode(text, at)
        except json.JSONDecodeError:
            at += 1
            continue
        if "n1_frame_split_ms" in o:
            split = o["n1_frame_split_ms"]
        if "ms_per_frame" in o:
            main = o
        at = end
    return main, split


rows = defaultdict(lambda: defaultdict(list))  # row -> seed -> [(main, split)]
for d in sys.argv[1:]:
    done = Path(d) / "done"
    if not done.exists() or "stamps same" not in done.read_text():
        print(f"skipped {d}: no done-marker with unmoved stamps", file=sys.stderr)
        continue
    for f in sorted(Path(d).glob("*.json")):
        m = NAME.match(f.name)
        if not m:
            continue
        main, split = cost_line(f.read_text())
        if not main or main.get("complete") is not True:
            continue
        row = (m.group(1) + (m.group(2) or ""), m.group(3), int(m.group(4)))
        rows[row][int(m.group(5))].append((main, split))


def figure(row, which):
    out = {}
    for seed, reps in rows[row].items():
        key = "n1_after_first" if which == "n1" else "snapshot_and_frame_key"
        out[seed] = statistics.median(r[0]["ms_per_frame"][key] for r in reps)
    return out


RESOLVED = 10  # of 12 seeds: distinct figures a row needs to enter the aggregates


def ranks(values):
    order = sorted(values, key=values.get)
    out, i = {}, 0
    while i < len(order):
        j = i
        while j + 1 < len(order) and values[order[j + 1]] == values[order[i]]:
            j += 1
        for s in order[i:j + 1]:
            out[s] = (i + j) / 2 + 1
        i = j + 1
    return out


def spearman(a, b):
    common = sorted(set(a) & set(b))
    if len(common) < 4:
        return None
    ra, rb = ranks({s: a[s] for s in common}), ranks({s: b[s] for s in common})
    ma, mb = statistics.mean(ra.values()), statistics.mean(rb.values())
    num = sum((ra[s] - ma) * (rb[s] - mb) for s in common)
    den = (sum((ra[s] - ma) ** 2 for s in common) * sum((rb[s] - mb) ** 2 for s in common)) ** 0.5
    return num / den if den else None


all_keys = sorted(r for r in rows if len(rows[r]) >= 4)
for which in ("n1", "production"):
    print(f"\n### {which}: {'N1 later frames' if which == 'n1' else 'production (snapshot with frame_key)'}\n")
    figs = {r: figure(r, which) for r in all_keys}
    keys = [r for r in all_keys if len(set(figs[r].values())) >= min(RESOLVED, len(figs[r]))]
    unresolved = [r for r in all_keys if r not in keys]
    if unresolved:
        print(f"Unresolved at the logs' 0.1 us (fewer than {RESOLVED} distinct figures), kept out: "
              + ", ".join(f"{r[0]} {r[1]} s{r[2]} ({len(set(figs[r].values()))})" for r in unresolved) + "\n")
    pairs = [(a, b, spearman(figs[a], figs[b])) for a, b in itertools.combinations(keys, 2)]
    vals = [p for _, _, p in pairs if p is not None]
    if vals:
        print(f"Pairwise rank correlation over {len(vals)} row pairs: median {statistics.median(vals):+.2f}, "
              f"range {min(vals):+.2f} to {max(vals):+.2f}\n")
    print("| row | seeds | mean correlation with the other rows | fastest seed | slowest seed | slowest / fastest |")
    print("|---|---|---|---|---|---|")
    for r in keys:
        mine = [p for a, b, p in pairs if p is not None and r in (a, b)]
        f = figs[r]
        lo, hi = min(f, key=f.get), max(f, key=f.get)
        print(f"| {r[0]} {r[1]} s{r[2]} | {len(f)} | {statistics.mean(mine) if mine else float('nan'):+.2f} | s{lo} | s{hi} "
              f"| {f[hi] / f[lo]:.3f} |")
    mean_rank = defaultdict(list)
    for r in keys:
        for s, k in ranks(figs[r]).items():
            mean_rank[s].append(k)
    order = sorted(mean_rank, key=lambda s: statistics.mean(mean_rank[s]))
    print("\nMean rank over the rows (1 fastest): " + ", ".join(f"s{s} {statistics.mean(mean_rank[s]):.1f}" for s in order))
    print(f"Fastest link: s{order[0]}; slowest: s{order[-1]}")
    if which == "n1":
        fast, slow = order[0], order[-1]
        print(f"\n### N1's phases, s{slow} (slowest over the rows) against s{fast} (fastest), ms a frame\n")
        print("| row | " + " | ".join(PHASES) + " | total gap | largest phase's share |")
        print("|---|" + "---|" * (len(PHASES) + 2))
        for r in keys:
            if fast not in rows[r] or slow not in rows[r]:
                continue
            sf = {p: statistics.median(x[1][p] for x in rows[r][fast] if x[1]) for p in PHASES}
            ss = {p: statistics.median(x[1][p] for x in rows[r][slow] if x[1]) for p in PHASES}
            gap = {p: ss[p] - sf[p] for p in PHASES}
            total = sum(gap.values())
            big = max(PHASES, key=lambda p: abs(gap[p]))
            share = gap[big] / total if total else float("nan")
            print(f"| {r[0]} {r[1]} s{r[2]} | " + " | ".join(f"{gap[p]:+.4f}" for p in PHASES)
                  + f" | {total:+.4f} | {big} {100 * share:.0f}% |")
