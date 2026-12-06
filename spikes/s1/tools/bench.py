#!/usr/bin/env python3
"""Timed runs of the S1 prototype over workload frame ranges; one JSON summary line per config.
usage: bench.py <binary: s1cpu|s1metal|s1vk path> <data dir> [--shaders dir] [--lock cmd] [--workloads W-illus,W-math]
                [--scales 1,2] [--modes analytic,hybrid64,mask64,hybrid256,mask256] [--stride n] [--threads n]
Each config is one process (one lock hold) over every `stride`-th frame of the workload, each frame
repeated (min taken inside the binary), and reports the median / min / max over frames of every timing
key the binary prints."""
import argparse, json, os, shlex, statistics, subprocess, sys
MODES = {'analytic': ['--mode', 'analytic'], 'hybrid64': ['--mode', 'hybrid', '--samples', '64', '--kf', '6'],
         'mask64': ['--mode', 'mask', '--samples', '64', '--kf', '6'], 'hybrid256': ['--mode', 'hybrid', '--samples', '256', '--kf', '6'],
         'mask256': ['--mode', 'mask', '--samples', '256', '--kf', '6'], 'mask64k4': ['--mode', 'mask', '--samples', '64', '--kf', '4'],
         'mask256k4': ['--mode', 'mask', '--samples', '256', '--kf', '4']}
FRAMES = {'W-illus': 60, 'W-math': 120, 'W-math-synthetic': 120}
ap = argparse.ArgumentParser()
ap.add_argument('binary'); ap.add_argument('data')
ap.add_argument('--shaders'); ap.add_argument('--lock', default='')
ap.add_argument('--workloads', default='W-math,W-illus'); ap.add_argument('--scales', default='1,2')
ap.add_argument('--modes', default='analytic,hybrid64,mask64,hybrid256,mask256'); ap.add_argument('--stride', type=int, default=4)
ap.add_argument('--threads', type=int, default=0); ap.add_argument('--extra', default='')
ap.add_argument('--label', default='')
a = ap.parse_args()
for wl in a.workloads.split(','):
    for s in a.scales.split(','):
        for m in a.modes.split(','):
            cmd = shlex.split(a.lock) + [a.binary, os.path.join(a.data, wl + '.pdl'), '--frames', f'0:{FRAMES[wl]}', '--stride', str(a.stride), '--scale', s] + MODES[m]
            if 's1cpu' in a.binary: cmd += ['--no-resolve', '--repeat', '2']
            else: cmd += ['--shaders', a.shaders, '--repeat', '3']
            if a.threads: cmd += ['--threads', str(a.threads)]
            cmd += shlex.split(a.extra)
            out = subprocess.run(cmd, capture_output=True, text=True, check=True).stdout.strip().splitlines()
            rows = [json.loads(l) for l in out if l.startswith('{"frame"')]
            summ = dict(workload=wl, scale=float(s), mode=m, frames=len(rows), binary=os.path.basename(a.binary), threads=a.threads or 'all', label=a.label)
            for k, v in rows[0].items():
                if isinstance(v, (int, float)) and k not in ('frame', 'scale', 'samples', 'kf'):
                    vals = sorted(r[k] for r in rows)
                    summ[k] = dict(med=round(statistics.median(vals), 3), min=round(vals[0], 3), max=round(vals[-1], 3))
            print(json.dumps(summ), flush=True)
