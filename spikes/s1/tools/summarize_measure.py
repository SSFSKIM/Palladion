#!/usr/bin/env python3
"""Markdown tables from a measure_mac.sh / measure_l4.sh results directory.
usage: summarize_measure.py <dir> [thread suffix for L4 files, e.g. _t28]"""
import glob, json, os, statistics as st, sys
D = sys.argv[1]; T = sys.argv[2] if len(sys.argv) > 2 else ''
MODES = ['analytic', 'hybrid64', 'mask64', 'mask256']
def rows(p):
    try: return [json.loads(l) for l in open(p) if l.startswith('{')]
    except FileNotFoundError: return []
def med(rs, k): v = [r[k] for r in rs if k in r]; return st.median(v) if v else None
f = lambda x, d=1: '—' if x is None else f'{x:.{d}f}'
print('| workload | res | mode | CPU strip ms (med) | GPU ms (med / max) | peak GPU MB | render fps (pipelined) | e2e fps (+HEVC) |')
print('|---|---|---|---|---|---|---|---|')
for w in ['W-math', 'W-illus', 'W-math-synthetic']:
    for s in (1, 2):
        for m in MODES:
            q = rows(f'{D}/seq_{w}_s{s}_{m}{T}.jsonl')
            if not q: continue
            p = rows(f'{D}/pipe_{w}_s{s}_{m}{T}.jsonl'); e = glob.glob(f'{D}/e2e_{w}_s{s}_{m}*hevc*.jsonl'); e = rows(e[0]) if e else []
            gk = 'gpu_ms_min'
            print(f"| {w} | {'1080p' if s == 1 else '4K'} | {m} | {f(med(q, 'strip_ms'))} | {f(med(q, gk), 2)} / {f(max(r[gk] for r in q), 2)} | "
                  f"{f(max(r.get('gpu_peak_mb', 0) for r in q), 0)} | {f(p[-1]['render_fps'] if p else None)} | {f(e[-1]['e2e_fps'] if e else None)} |")
print()
print('| encode-only | res | encoder | fps |'); print('|---|---|---|---|')
for p in sorted(glob.glob(f'{D}/enconly_*.jsonl')):
    for r in rows(p):
        b = os.path.basename(p); s4 = r.get('scale', 2 if '_s2_' in b else 1) == 2 or r.get('width') == 3840
        print(f"| {r.get('workload', b.split('_')[1])} | {'4K' if s4 else '1080p'} | {r.get('encoder', '')} | {f(r.get('fps', r.get('encode_fps')))} |")
