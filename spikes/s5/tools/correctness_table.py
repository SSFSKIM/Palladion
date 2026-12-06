#!/usr/bin/env python3
"""Per-path eligibility summary from correctness JSON lines (harness edits, or tool_emit --check lines).
Usage: correctness_table.py label=file [label=file ...]   (a file may hold several paths)"""
import json, sys
print("| backend | path | expressions passing | samples compared (pos / dir) | largest error, unwidened samples (pos, dir rad) | largest error, all samples | widened samples (pos / dir) | resolved at a decision | excluded: singular dir / non-finite deriv / off-screen dir |")
print("|---|---|---|---|---|---|---|---|---|")
for arg in sys.argv[1:]:
    label, f = arg.split('=', 1)
    rows = {}
    for l in open(f):
        if not l.startswith('{'): continue
        j = json.loads(l)
        if 'check' not in j or not j['check'] or j['check'] == 'null': continue
        p = j.get('path', label.split('/')[-1]); rows.setdefault(p, []).append(j['check'])
    for p, cs in rows.items():
        n_ok = sum(c['ok'] for c in cs)
        g = lambda k: sum(c.get(k, 0) for c in cs)
        m = lambda k: max(c.get(k, 0) for c in cs)
        print(f"| {label.split('/')[0]} | {p} | {n_ok}/{len(cs)} | {g('pos_checked')} / {g('dir_checked')} | {m('max_pos_err_strict'):.2g}, {m('max_dir_err_strict'):.2g} | {m('max_pos_err'):.2g}, {m('max_dir_err'):.2g} | {g('widened_pos')} / {g('widened_dir')} | {g('resolved_by_branch')} | {g('excl_degenerate_dir')} / {g('excl_nonfinite_deriv')} / {g('excl_offscreen_dir')} |")
