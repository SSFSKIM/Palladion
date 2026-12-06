#!/usr/bin/env python3
"""Summarise eval_fixtures.py results.jsonl: per (fixture, scale, k, lib) over the frames: worst
(min) and median PSNR against the 256-sample reference and the exact-area image, max bleed (code
values, eroded interior, worst channel and frame), and for F-mask the MSAA-position alpha error.
usage: fx_summary.py results.jsonl [--md]"""
import json, statistics, sys
from collections import defaultdict

rows = [json.loads(l) for l in open(sys.argv[1])]
md = '--md' in sys.argv
g = defaultdict(list)
for r in rows:
    if r.get('ref'):
        g[(r['fixture'], r['scale'], r['k'], r['lib'])].append(r)
hdr = ['fixture', 'res', 'k', 'lib', 'frames', 'PSNR ref min/med', 'PSNR exact min/med', 'max code diff', 'bleed max', 'MSAA-pos alpha: |err|max, mean, n>0.5 / n']
if md:
    print('| ' + ' | '.join(hdr) + ' |'); print('|' + '---|' * len(hdr))
for key in sorted(g, key=lambda k: (k[0], k[1], k[2], k[3])):
    fx, s, k, lib = key
    rs = g[key]
    ps = [r['psnr_db'] for r in rs if r.get('psnr_db') is not None]
    pe = [r['psnr_db_vs_exact'] for r in rs if r.get('psnr_db_vs_exact') is not None]
    bl = [max(r['bleed_code']) for r in rs if r.get('bleed_code')]
    mx = max(r.get('max_abs_code') or 0 for r in rs)
    b4 = ''
    if any('b4_max_abs' in r for r in rs):
        b4 = '%.3f, %.4f, %d / %d' % (max(r['b4_max_abs'] for r in rs), statistics.mean(r['b4_mean_abs_nonzero'] for r in rs),
                                      sum(r['b4_samples_off_gt_half'] for r in rs), sum(r['b4_samples_nonzero'] for r in rs))
    cells = [fx, '1080p' if s == 1 else '4K', str(k), 'Blend2D' if lib == 'b2d' else 'vello_cpu', str(len(rs)),
             '%.2f / %.2f' % (min(ps), statistics.median(ps)) if ps else '-',
             '%.2f / %.2f' % (min(pe), statistics.median(pe)) if pe else '-', str(mx),
             str(int(max(bl))) if bl else '-', b4 or '-']
    print(('| ' + ' | '.join(cells) + ' |') if md else '  '.join(cells))
