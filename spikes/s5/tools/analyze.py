#!/usr/bin/env python3
"""Aggregate S5 timing JSON lines into markdown tables.
Usage: analyze.py <results-dir> [<label>]   (reads cold.jsonl, warm.jsonl, frame.jsonl if present)"""
import json, os, statistics, sys

d = sys.argv[1]; label = sys.argv[2] if len(sys.argv) > 2 else d
def load(name):
    p = os.path.join(d, name)
    return [json.loads(l) for l in open(p) if l.startswith('{')] if os.path.exists(p) else []
def med(xs): return statistics.median(xs) if xs else float('nan')
def fmt(xs): return f"{med(xs):.1f} [{min(xs):.1f}–{max(xs):.1f}]" if xs else "—"
ORDER = ['slang', 'direct', 'direct-legacyapi', 'interp', 'hoist']
KIND = {**{f"E{i:02d}": 'plot' for i in range(1, 13)}, **{f"E{i:02d}": 'curve' for i in range(13, 17)}, **{f"E{i:02d}": 'surface' for i in range(17, 21)}}

print(f"### {label}\n")
cold, warm, frame = [r for r in load('cold.jsonl') if r.get('event') == 'edit'], [r for r in load('warm.jsonl') if r.get('event') == 'edit'], [r for r in load('frame.jsonl') if r.get('event') == 'frame']
bad = [r for r in cold + warm if not r['ok']]
if bad: print(f"**{len(bad)} failed edits** (first: {bad[0]['path']} {bad[0]['expr']}: {bad[0]['err']})\n")
paths = [p for p in ORDER if any(r['path'] == p for r in cold + warm)]
if paths:
    print("Edit → drawable pipeline + first result read back, ms: median [min–max] over 20 expressions × repetitions.\n")
    print("| path | cold total | warm total | warm emit | warm front end | warm back end | warm pipeline | warm first dispatch |")
    print("|---|---|---|---|---|---|---|---|")
    for p in paths:
        c = [r['timing']['total'] for r in cold if r['path'] == p and r['ok']]
        w = [r for r in warm if r['path'] == p and r['ok']]
        g = lambda k: [r['timing'][k] for r in w]
        print(f"| {p} | {fmt(c)} | {fmt(g('total'))} | {med(g('emit')):.2f} | {med(g('front')):.1f} | {med(g('back')):.1f} | {med(g('pipe')):.1f} | {med(g('dispatch')):.2f} |")
    gs = [r['timing']['global_session'] for r in cold if r['path'] == 'slang' and r['ok']]
    if gs: print(f"\nCold Slang global-session creation (inside cold total): {fmt(gs)} ms.")
    print()
    print("Warm total per expression, ms (median over repetitions):\n")
    print("| expr | " + " | ".join(paths) + " |"); print("|---|" + "---|" * len(paths))
    for i in range(1, 21):
        e = f"E{i:02d}"
        print(f"| {e} | " + " | ".join(f"{med([r['timing']['total'] for r in warm if r['path'] == p and r['expr'] == e and r['ok']]):.1f}" for p in paths) + " |")
    print()
if frame:
    fp = [p for p in ORDER if any(r['path'] == p for r in frame)]
    print("Steady-state GPU time per dispatch of 2^20 samples (position + normal written), ms: median over 30 dispatches.\n")
    print("| expr | kind | " + " | ".join(fp) + " | interp / direct |"); print("|---|---|" + "---|" * (len(fp) + 1))
    ratios = {}
    for i in range(1, 21):
        e = f"E{i:02d}"; row = {p: next((r['median_ms'] for r in frame if r['path'] == p and r['expr'] == e and r['ok']), float('nan')) for p in fp}
        ratio = row.get('interp', float('nan')) / row.get('direct', float('nan')) if 'direct' in row else float('nan')
        ratios[e] = ratio
        print(f"| {e} | {KIND[e]} | " + " | ".join(f"{row[p]:.3f}" for p in fp) + f" | {ratio:.1f}× |")
    print("\nMedian over expressions: " + ", ".join(f"{p} {med([r['median_ms'] for r in frame if r['path'] == p and r['ok']]):.3f} ms" for p in fp)
          + f"; interp/direct ratio median {med([x for x in ratios.values() if x == x]):.1f}× (range {min(ratios.values()):.1f}–{max(ratios.values()):.1f}×).\n")
