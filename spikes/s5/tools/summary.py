#!/usr/bin/env python3
"""Headline cross-machine table. Usage: summary.py label=dir [label=dir ...]"""
import json, os, statistics, sys
def load(d, n, ev):
    p = os.path.join(d, n)
    return [j for j in map(json.loads, open(p)) if j.get('event') == ev] if os.path.exists(p) else []
def rows(d, kind):
    ev = 'frame' if kind == 'frame' else 'edit'
    r = load(d, kind + '.jsonl', ev)
    v2 = load(d, kind + '-interp-v2.jsonl', ev)
    if v2: r = [x for x in r if x['path'] != 'interp'] + v2
    return r
def med(x): return statistics.median(x) if x else float('nan')
machines = [a.split('=', 1) for a in sys.argv[1:]]
paths = ['slang', 'direct', 'interp', 'hoist', 'hoist-constedit']
print("| path | " + " | ".join(f"{m} cold | {m} warm | {m} frame" for m, _ in machines) + " |")
print("|---|" + "---|---|---|" * len(machines))
for p in paths:
    cells = []
    for m, d in machines:
        c = [r['timing']['total'] for r in rows(d, 'cold') if r['path'] == p and r['ok']]
        w = [r['timing']['total'] for r in rows(d, 'warm') if r['path'] == p and r['ok']]
        f = [r['median_ms'] for r in rows(d, 'frame') if r['path'] == p and r['ok']]
        cells += [f"{med(c):.1f}" if c else "—", f"{med(w):.2f}" if w else "—", f"{med(f):.3f}" if f else "—"]
    print(f"| {p} | " + " | ".join(cells) + " |")
