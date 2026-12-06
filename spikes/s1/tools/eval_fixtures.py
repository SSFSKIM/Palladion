#!/usr/bin/env python3
"""Correctness of the S1 prototype modes on the fixtures, against the sampling-free exact_render.

For every fixture x frame x scale x mode: PSNR, max code error, px >= 1/3 codes off, conflation
bleed on F-abut-* (interior = exact union coverage 1, eroded 1 px, reference compare.py), and the
coverage error on F-coverage (white on black, so the rendered value is the coverage) against
exact_coverage. Writes one JSON line per case to stdout.
usage: eval_fixtures.py <renderer: metal|cpu> [modes...]"""
import json, os, subprocess, sys, tempfile
import numpy as np

S1 = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.expanduser(os.environ.get('S1_REF', '~/.local/share/palladion-spikes/s1-ref'))
OUT = os.path.expanduser(os.environ.get('S1_EVAL_OUT', '~/.local/share/palladion-spikes/s1-proto/eval'))
LOCK = os.environ.get('S1_LOCK', '').split()  # e.g. "flock /home/ubuntu/locks/measure": serialise with timed runs
os.makedirs(OUT, exist_ok=True)
MODES = {
    'mask64': ['--mode', 'mask', '--samples', '64', '--kf', '6'],
    'mask256': ['--mode', 'mask', '--samples', '256', '--kf', '6'],
    'hybrid64': ['--mode', 'hybrid', '--samples', '64', '--kf', '6'],
    'hybrid256': ['--mode', 'hybrid', '--samples', '256', '--kf', '6'],
    'analytic': ['--mode', 'analytic'],
    # sampling error alone: flattening tolerance 0.005 px instead of 0.1
    'mask64-fine': ['--mode', 'mask', '--samples', '64', '--kf', '6', '--tol', '0.005'],
    'mask256-fine': ['--mode', 'mask', '--samples', '256', '--kf', '6', '--tol', '0.005'],
    'hybrid64-fine': ['--mode', 'hybrid', '--samples', '64', '--kf', '6', '--tol', '0.005'],
    'analytic-fine': ['--mode', 'analytic', '--tol', '0.005'],
}
FIX = ['F-abut-white', 'F-abut-color', 'F-axis', 'F-mask', 'F-coverage']
renderer = sys.argv[1] if len(sys.argv) > 1 else 'metal'
modes = sys.argv[2:] or list(MODES)
FIX = os.environ.get('S1_FIXTURES', ','.join(FIX)).split(',')
for fx in FIX:
    for s in (1, 2):
        w, h = 1920 * s, 1080 * s
        for m in modes:
            pre = f'{OUT}/{fx}_s{s}_{m}'
            if renderer == 'metal':
                cmd = [f'{S1}/proto/build/s1metal', f'{S1}/data/{fx}.pdl', '--shaders', f'{S1}/proto/build/sh-metal']
            else:
                cmd = [f'{S1}/proto/build/s1cpu', f'{S1}/data/{fx}.pdl']
            cmd += ['--frames', '0:4', '--scale', str(s), '--out', pre] + MODES[m]
            subprocess.run(LOCK + cmd, check=True, stdout=subprocess.DEVNULL)
            for f in range(4):
                base = f'{REF}/{fx}_f{f}_s{s}'
                cand = f'{pre}_f{f}.f32'
                args = ['python3', f'{S1}/reference/compare.py', f'{base}.exact.f32', cand, str(w), str(h)]
                if fx.startswith('F-abut'):
                    args += ['--interior-from', f'{base}.cov.f32']
                with tempfile.NamedTemporaryFile(suffix='.json') as t:
                    subprocess.run(args + ['--json', t.name], check=True, stdout=subprocess.DEVNULL)
                    r = json.load(open(t.name))
                rec = dict(fixture=fx, frame=f, scale=s, mode=m, psnr_db=r.get('psnr_db'), max_abs_code=r.get('max_abs_code'),
                           px_ge1=r.get('px_diff_ge1'), px_ge3=r.get('px_diff_ge3'))
                for k in ('zero_bleed', 'bleed_code', 'bleed_code_uneroded', 'interior_pixels', 'interior_max_abs_code', 'interior_px_diff_ge1'):
                    if k in r: rec[k] = r[k]
                if fx == 'F-coverage':
                    cov = np.fromfile(f'{base}.cov.f32', dtype=np.float32).reshape(h, w)
                    a = np.fromfile(cand, dtype=np.float32).reshape(h, w, 4)[..., 0]
                    edge = (cov > 0) & (cov < 1)
                    err = np.abs(a - cov)
                    rec.update(cov_err_max=float(err.max()), cov_err_rms_edge=float(np.sqrt((err[edge] ** 2).mean())),
                               cov_err_p999_edge=float(np.quantile(err[edge], 0.999)), edge_px=int(edge.sum()))
                print(json.dumps(rec), flush=True)
                for x in (cand, f'{pre}_f{f}.b4.f32'):
                    if os.path.exists(x): os.remove(x)
