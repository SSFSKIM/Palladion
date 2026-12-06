#!/usr/bin/env python3
"""Timed runs of both baselines under the measurement lock. One locked process per
(lib, workload, scale, k, threads, run); each renders the frame range once after a warm-up frame.

usage: bench.py --machine NAME --lock "CMD" [--libs b2d,vel] [--workloads W-math,W-illus]
                [--scales 1,2] [--ks 1,2,4] [--threads -1,0] [--runs 3] [--data DIR] [--out DIR]
                [--step-st N] [--step-k4 N] [--extra "ARGS"] [--tag TAG]
--lock: e.g. "flock /home/ubuntu/locks/measure" or "~/.local/share/palladion-spikes/measure".
--step-st: frame stride for single-thread runs (keeps a locked run to a few minutes);
--step-k4: frame stride for k >= 4 runs. Output: OUT/<machine>/<tag><lib>_<wl>_s<s>_k<k>_t<t>_r<run>.json
"""
import argparse, os, shlex, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
S1 = os.path.abspath(os.path.join(HERE, '..', '..'))
BIN = {'b2d': os.path.join(S1, 'baselines/blend2d/build/pdl_blend2d'),
       'vel': os.path.join(S1, 'baselines/vello/target/release/pdl_vello')}
ap = argparse.ArgumentParser()
ap.add_argument('--machine', required=True)
ap.add_argument('--lock', required=True)
ap.add_argument('--libs', default='b2d,vel')
ap.add_argument('--workloads', default='W-math,W-illus')
ap.add_argument('--scales', default='1,2')
ap.add_argument('--ks', default='1,2,4')
ap.add_argument('--threads', default='-1,0')
ap.add_argument('--runs', type=int, default=3)
ap.add_argument('--data', default=os.path.join(S1, 'data'))
ap.add_argument('--out', default=os.path.join(S1, 'baselines/results'))
ap.add_argument('--step-st', type=int, default=4)
ap.add_argument('--step-k4', type=int, default=4)
ap.add_argument('--extra', default='')
ap.add_argument('--tag', default='')
a = ap.parse_args()
od = os.path.join(a.out, a.machine)
os.makedirs(od, exist_ok=True)
lock = shlex.split(os.path.expanduser(a.lock))
for run in range(a.runs):
    for wl in a.workloads.split(','):
        pdlf = os.path.join(a.data, wl + '.pdl')
        if not os.path.exists(pdlf):
            print('missing', pdlf); continue
        for s in a.scales.split(','):
            for k in a.ks.split(','):
                for t in a.threads.split(','):
                    for lib in a.libs.split(','):
                        name = f'{a.tag}{lib}_{wl}_s{s}_k{k}_t{t}_r{run}'
                        js = os.path.join(od, name + '.json')
                        if os.path.exists(js):
                            continue
                        step = 1
                        if t == '0': step = max(step, a.step_st)
                        if int(k) >= 4: step = max(step, a.step_k4)
                        if t == '0' and int(k) >= 4: step = max(step, a.step_st * 2)
                        cmd = lock + [BIN[lib], pdlf, '--scale', s, '--k', k, '--threads', t, '--step', str(step),
                                      '--quiet', '--json', js] + shlex.split(a.extra)
                        t0 = time.time()
                        r = subprocess.run(cmd, capture_output=True, text=True)
                        print(name, 'rc', r.returncode, '%.1fs' % (time.time() - t0), r.stderr[-300:].strip(), flush=True)
