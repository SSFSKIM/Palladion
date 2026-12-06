#!/usr/bin/env python3
"""Render every S1 fixture/workload with the reference tools and write a manifest.

run_all.py [--out DIR] [--only NAME ...] [--illus-crops]
  Fixtures (F-*): ref_render and exact_render on all frames at scale 1 and 2; exact_coverage on
  F-coverage and F-abut-*; ref_render --layer on F-mask's layer; ref-vs-exact comparisons.
  Workloads (W-math, W-illus): frame 0 at 1080p (ref_render and exact_render; W-illus also as crops
  with --illus-crops).
Outputs go to DIR (default ~/.local/share/palladion-spikes/s1-ref); the manifest is written there
and copied to reference/manifest.json.
"""
import argparse
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.normpath(os.path.join(HERE, '..', 'data'))
BIN = os.path.join(HERE, 'build')
FIXTURES = ['F-abut-white', 'F-abut-color', 'F-axis', 'F-mask', 'F-coverage']
WORKLOADS = ['W-math', 'W-illus']


def run(cmd):
    t = time.time()
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode:
        print('FAILED:', ' '.join(cmd), p.stderr, file=sys.stderr)
        return None
    return time.time() - t


def jload(p):
    try:
        return json.load(open(p))
    except Exception:
        return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=os.path.expanduser('~/.local/share/palladion-spikes/s1-ref'))
    ap.add_argument('--only', nargs='*')
    ap.add_argument('--illus-crops', action='store_true')
    o = ap.parse_args()
    os.makedirs(o.out, exist_ok=True)
    mpath = os.path.join(o.out, 'manifest.json')
    man = jload(mpath) or {'entries': {}}
    git = subprocess.run(['git', '-C', HERE, 'rev-parse', '--short', 'HEAD'], capture_output=True, text=True).stdout.strip()
    man['reference_commit'] = git
    man['tools'] = {'ref_render': '256 samples/pixel, S1_SX_R256/S1_SY_R256, flatten tolerance 0.001 px',
                    'exact_render': 'sampling-free exact trapezoid compositing, flatten tolerance 0.001 px',
                    'exact_coverage': 'exact per-pixel area of each draw, flatten tolerance 0.001 px'}
    man['output_dir'] = o.out
    ent = man['entries']

    def rec(key, d):
        ent[key] = d
        json.dump(man, open(mpath, 'w'), indent=1, sort_keys=True)

    names = o.only or (FIXTURES + WORKLOADS)
    for name in names:
        pdl = os.path.join(DATA, name + '.pdl')
        if not os.path.exists(pdl):
            print('missing', pdl, file=sys.stderr)
            continue
        side = jload(pdl + '.json') or {}
        nframes = side.get('frames', {}).get('count', 1)
        fixture = name.startswith('F-')
        jobs = [(f, s) for f in range(nframes) for s in (1, 2)] if fixture else [(0, 1)]
        for f, s in jobs:
            stem = f'{name}_f{f}_s{s}'
            P = lambda suffix='': os.path.join(o.out, stem + suffix)
            w, h = int(1920 * s), int(1080 * s)
            d = {'file': os.path.relpath(pdl, os.path.join(HERE, '..', '..', '..')), 'frame': f, 'scale': s, 'size': [w, h]}
            crops = []
            if name == 'W-illus' and o.illus_crops:
                crops = [(0, 0, 640, 360), (640, 360, 640, 360), (1280, 720, 640, 360)]
            if not crops or name != 'W-illus':
                t = run([os.path.join(BIN, 'ref_render'), pdl, str(f), str(s), P('.ref')])
                d['ref'] = {'prefix': stem + '.ref', 'wall_s': t, 'json': jload(P('.ref.json'))}
            for (cx, cy, cw, ch) in crops:
                cs = f'.ref.crop{cx}_{cy}_{cw}x{ch}'
                t = run([os.path.join(BIN, 'ref_render'), pdl, str(f), str(s), P(cs), '--crop', str(cx), str(cy), str(cw), str(ch)])
                d.setdefault('ref_crops', []).append({'prefix': stem + cs, 'crop': [cx, cy, cw, ch], 'wall_s': t})
            t = run([os.path.join(BIN, 'exact_render'), pdl, str(f), str(s), P('.exact')])
            d['exact'] = {'prefix': stem + '.exact', 'wall_s': t, 'json': jload(P('.exact.json'))}
            if name == 'F-coverage' or name.startswith('F-abut'):
                t = run([os.path.join(BIN, 'exact_coverage'), pdl, str(f), str(s), P('.cov')])
                cj = jload(P('.cov.json')) or {}
                d['exact_coverage'] = {'prefix': stem + '.cov', 'wall_s': t,
                                       'winding_outside_0_pm1_draws': cj.get('winding_outside_0_pm1_draws'),
                                       'pixels_touched_by_several_draws': cj.get('pixels_touched_by_several_draws')}
            if 'ref' in d and d['ref']['wall_s'] is not None and d['exact']['wall_s'] is not None:
                cmd = [sys.executable, os.path.join(HERE, 'compare.py'), P('.exact.f32'), P('.ref.f32'), str(w), str(h),
                       '--json', P('.ref_vs_exact.json'), '--heatmap', P('.ref_vs_exact.heat.png')]
                if name.startswith('F-abut'):
                    # interior = exact union coverage of the actual draws == 1 (the sidecar's union
                    # outlines do not follow quadrant c's wavy bands closely)
                    cmd += ['--interior-from', P('.cov.f32')]
                    if name == 'F-abut-white':
                        cmd += ['--fill', '255,255,255']
                run(cmd)
                d['ref_vs_exact'] = jload(P('.ref_vs_exact.json'))
            if name == 'F-mask':
                node = side.get('layer', {}).get('node', 0)
                t = run([os.path.join(BIN, 'ref_render'), pdl, str(f), str(s), P(f'.ref.layer{node}'), '--layer', str(node)])
                d['ref_layer'] = {'prefix': stem + f'.ref.layer{node}', 'node': node, 'wall_s': t,
                                  'outputs': ['.f32 (layer RGBA)', '.b4.f32 (alpha at the 4 MSAA positions)', '.png', '.json']}
            rec(stem, d)
            r = d.get('ref', {}).get('json') or {}
            print(f"{stem}: ref {r.get('time_render_s')}s exact {(d['exact'].get('json') or {}).get('time_render_s')}s "
                  f"psnr(ref vs exact) {(d.get('ref_vs_exact') or {}).get('psnr_db')}", flush=True)
    json.dump(man, open(os.path.join(HERE, 'manifest.json'), 'w'), indent=1, sort_keys=True)


if __name__ == '__main__':
    main()
