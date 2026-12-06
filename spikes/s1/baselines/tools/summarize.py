#!/usr/bin/env python3
"""Summarise bench.py output: per (machine, lib, workload, scale, k, threads) the median over all
frames of all runs of per-frame total time, its p10-p90 spread, the range of per-run medians, the
raster / filter / downsample medians and peak RSS. usage: summarize.py RESULTS_DIR [--md]"""
import glob, json, os, statistics, sys
from collections import defaultdict

root = sys.argv[1]
md = '--md' in sys.argv
groups = defaultdict(list)
for p in glob.glob(os.path.join(root, '*', '*.json')):
    d = json.load(open(p))
    machine = os.path.basename(os.path.dirname(p))
    base = os.path.basename(p)[:-5]
    tag = base.split('_r')[0]
    groups[(machine, tag)].append(d)


def pct(v, q):
    v = sorted(v)
    i = q * (len(v) - 1)
    lo, hi = int(i), min(int(i) + 1, len(v) - 1)
    return v[lo] + (v[hi] - v[lo]) * (i - lo)


rows = []
for (machine, tag), ds in sorted(groups.items()):
    d0 = ds[0]
    tot = [f[1] for d in ds for f in d['per_frame']]
    ras = [f[2] for d in ds for f in d['per_frame']]
    fil = [f[3] for d in ds for f in d['per_frame']]
    dsm = [f[4] for d in ds for f in d['per_frame']]
    run_meds = [d['total_ms']['median'] for d in ds]
    wl = os.path.basename(d0['input']).replace('.pdl', '')
    rows.append(dict(machine=machine, lib=d0['lib'], wl=wl, scale=d0['scale'], k=d0['k'], threads=d0['threads'],
                     vthreads=d0.get('vello_num_threads', ''), runs=len(ds), frames=len(tot),
                     med=pct(tot, .5), p10=pct(tot, .1), p90=pct(tot, .9), runmin=min(run_meds), runmax=max(run_meds),
                     raster=pct(ras, .5), filt=pct(fil, .5), down=pct(dsm, .5), rss=max(d['peak_rss_mb'] for d in ds),
                     tag=tag))
rows.sort(key=lambda r: (r['machine'], r['wl'], r['scale'], r['k'], -r['threads'] if r['threads'] else 0, r['lib']))
hdr = ['machine', 'workload', 'res', 'k', 'lib', 'thr', 'ms/frame med', 'p10-p90', 'run medians', 'raster', 'filter', 'downs', 'RSS MB', 'n']
if md:
    print('| ' + ' | '.join(hdr) + ' |')
    print('|' + '---|' * len(hdr))
for r in rows:
    res = '1080p' if r['scale'] == 1 else '4K' if r['scale'] == 2 else f"s{r['scale']}"
    thr = 'ST' if r['threads'] == 0 else str(r['threads'])
    lib = 'Blend2D' if r['lib'] == 'blend2d' else 'vello_cpu'
    cells = [r['machine'], r['wl'], res, str(r['k']), lib, thr, '%.1f' % r['med'], '%.1f-%.1f' % (r['p10'], r['p90']),
             '%.1f-%.1f' % (r['runmin'], r['runmax']), '%.1f' % r['raster'], '%.1f' % r['filt'], '%.1f' % r['down'],
             '%.0f' % r['rss'], f"{r['runs']}x{r['frames'] // max(1, r['runs'])}"]
    print(('| ' + ' | '.join(cells) + ' |') if md else '  '.join(cells))
