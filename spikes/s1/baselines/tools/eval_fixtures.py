#!/usr/bin/env python3
"""Render the S1 fixtures with both baselines at every (scale, k) and compare each frame with the
2D coverage reference (reference/compare.py). Correctness runs: no measurement lock.

usage: eval_fixtures.py [--fixtures F-abut-white,...] [--libs b2d,vel] [--scales 1,2] [--ks 1,2,4]
                        [--frames 0:4] [--out DIR] [--keep-f32] [--ref DIR]
Writes DIR/<lib>/<fixture>_s<s>_k<k>_f<f>.cmp.json (+ PNG and heatmap of every frame) and appends
one line per comparison to DIR/results.jsonl. F-mask is rendered as the isolated layer (--layer 0)
and its full-pixel RGBA and 4 MSAA-position alphas are compared with the reference's --layer output
when present (<fixture>_f<f>_s<s>_layer0.f32 / .b4.f32). Frames without a reference are rendered
(PNG kept) and recorded with ref = null; rerun once the reference exists. .f32 files are deleted
after comparison unless --keep-f32 (4K frames are 133 MB each).
"""
import argparse, glob, json, os, subprocess, sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
S1 = os.path.abspath(os.path.join(HERE, '..', '..'))
BIN = {'b2d': os.path.join(S1, 'baselines/blend2d/build/pdl_blend2d'),
       'vel': os.path.join(S1, 'baselines/vello/target/release/pdl_vello')}

ap = argparse.ArgumentParser()
ap.add_argument('--fixtures', default='F-abut-white,F-abut-color,F-axis,F-coverage,F-mask')
ap.add_argument('--libs', default='b2d,vel')
ap.add_argument('--scales', default='1,2')
ap.add_argument('--ks', default='1,2,4')
ap.add_argument('--frames', default='0:4')
ap.add_argument('--out', default=os.path.expanduser('~/.local/share/palladion-spikes/s1-baselines/fx'))
ap.add_argument('--ref', default=os.path.expanduser('~/.local/share/palladion-spikes/s1-ref'))
ap.add_argument('--keep-f32', action='store_true')
ap.add_argument('--no-render', action='store_true', help='compare existing renders only')
a = ap.parse_args()
f0, f1 = map(int, a.frames.split(':'))
os.makedirs(a.out, exist_ok=True)
results = open(os.path.join(a.out, 'results.jsonl'), 'a')


def ref_for(fx, f, s, kind):
    base = os.path.join(a.ref, f'{fx}_f{f}_s{s}')
    cands = {'frame': [base + '.ref.f32'], 'exact': [base + '.exact.f32'],
             'layer': [base + '.ref.layer0.f32'], 'b4': [base + '.ref.layer0.b4.f32']}[kind]
    for c in cands:
        if os.path.exists(c):
            return c
    return None


def compare(ref, cand, w, h, fx, f, s, heat, js, mask=True):
    cmd = [sys.executable, os.path.join(S1, 'reference/compare.py'), ref, cand, str(w), str(h), '--json', js]
    if heat:
        cmd += ['--heatmap', heat]
    if fx.startswith('F-abut') and mask:
        cmd += ['--mask', os.path.join(S1, f'data/{fx}.pdl.json'), '--pdl', os.path.join(S1, f'data/{fx}.pdl'),
                '--frame', str(f), '--scale', str(s)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print('compare failed:', r.stderr[-500:])
        return None
    return json.load(open(js))


def b4_compare(ref, cand, w, h, layer_ref=None):
    A = np.fromfile(ref, '<f4').reshape(h, w, 4)
    B = np.fromfile(cand, '<f4').reshape(h, w, 4)
    d = np.abs(A - B)
    inside = (A > 0) | (B > 0)
    return {'b4_max_abs': float(d.max()), 'b4_mean_abs_nonzero': float(d[inside].mean()) if inside.any() else 0.0,
            'b4_samples_off_gt_half': int((d > 0.5).sum()), 'b4_samples_off_ge_1_255': int((d >= 1 / 255).sum()),
            'b4_samples_nonzero': int(inside.sum())}


for lib in a.libs.split(','):
    od = os.path.join(a.out, lib)
    os.makedirs(od, exist_ok=True)
    for fx in a.fixtures.split(','):
        pdlf = os.path.join(S1, f'data/{fx}.pdl')
        for s in map(int, a.scales.split(',')):
            w, h = 1920 * s, 1080 * s
            for k in map(int, a.ks.split(',')):
                pre = f'{fx}_s{s}_k{k}'
                cmd = [BIN[lib], pdlf, '--scale', str(s), '--k', str(k), '--frames', f'{f0}:{f1}', '--out', od,
                       '--prefix', pre, '--quiet', '--json', os.path.join(od, pre + '.time.json')]
                if fx == 'F-mask':
                    cmd += ['--layer', '0']
                if not a.no_render:
                    r = subprocess.run(cmd, capture_output=True, text=True)
                    if r.returncode != 0:
                        print(lib, pre, 'render failed', r.stderr[-800:]); continue
                for f in range(f0, f1):
                    cand = os.path.join(od, f'{pre}_{f:04d}.f32')
                    row = {'lib': lib, 'fixture': fx, 'scale': s, 'k': k, 'frame': f}
                    kind = 'layer' if fx == 'F-mask' else 'frame'
                    ref = ref_for(fx, f, s, kind)
                    if fx == 'F-axis' and ref_for(fx, f, s, 'exact'):
                        ref = ref_for(fx, f, s, 'exact'); row['ref_kind'] = 'exact'
                    ex = ref_for(fx, f, s, 'exact')
                    if ex and fx != 'F-mask' and ex != ref:
                        c = compare(ex, cand, w, h, fx, f, s, None, os.path.join(od, f'{pre}_{f:04d}.cmp_exact.json'), mask=False)
                        if c:
                            row['psnr_db_vs_exact'] = c.get('psnr_db'); row['max_abs_code_vs_exact'] = c.get('max_abs_code')
                    if ref:
                        c = compare(ref, cand, w, h, fx, f, s, os.path.join(od, f'{pre}_{f:04d}.heat.png'),
                                    os.path.join(od, f'{pre}_{f:04d}.cmp.json'))
                        if c:
                            row.update({kk: c.get(kk) for kk in ['psnr_db', 'max_abs_code', 'px_diff_ge1', 'px_diff_ge3', 'bleed_code',
                                                                  'bleed_code_uneroded', 'zero_bleed', 'interior_px_diff_ge1']})
                        row['ref'] = os.path.basename(ref)
                    else:
                        row['ref'] = None
                    if fx == 'F-mask':
                        rb4 = ref_for(fx, f, s, 'b4')
                        if rb4:
                            row.update(b4_compare(rb4, cand[:-4] + '.b4.f32', w, h))
                    results.write(json.dumps(row) + '\n'); results.flush()
                    print(json.dumps(row))
                    if not a.keep_f32:
                        for p in [cand, cand[:-4] + '.b4.f32']:
                            if os.path.exists(p):
                                os.remove(p)
