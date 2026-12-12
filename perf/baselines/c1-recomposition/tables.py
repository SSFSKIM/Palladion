#!/usr/bin/env python3
"""The recomposition's tables, from the takes' raw files (perf/baselines/c1-recomposition/takes/<host>/<set>-take<n>).
usage: tables.py cost|sweep|edit|w3d|expr|media <take directory>...
       tables.py diff cost|sweep|edit|w3d|expr|media <take directory> <take directory>
`diff` prints, for the figures the plan reports from that kind, the largest difference between two takes, taken
against the smaller figure, and every figure that differs by more than 10%."""
import json, os, sys, statistics as st
if len(sys.argv) < 3: sys.exit(__doc__)
kind, dirs = sys.argv[1], sys.argv[2:]
def J(p): return json.load(open(p))
if kind == 'cost':
    for d in dirs:
        print(os.path.basename(d))
        for scene in ('foundation_seams', 'vertex_form'):
            for v in ('', '-validation'):
                p = f'{d}/cost-{scene}{v}.json'
                if v and not os.path.exists(p): continue  # only Linux takes the rows with validation
                j = J(p); m = j['ms_per_frame']; h = j['hit_ms']
                print(f"  {scene:17s} validation={str(j.get('validation','?')):5s} frames {j['frames']:3d} gpu_only {m['gpu_only']:.3f} no_cache {m['no_cache']:.3f} cold {m['cold_writing']:.3f} warm {m['warm_hits']:.3f} | hit decode {h['decode']:.3f} hash {h['hash']:.3f} | entry encode {j['entry_encode_ms']:.3f} bytes {j['entry_bytes']:.0f}")
elif kind == 'sweep':
    for d in dirs:
        print(os.path.basename(d))
        for scene in ('foundation_seams', 'vertex_form'):
            for v in ('', '-validation'):
                p = f'{d}/cost-{scene}{v}.json'
                if v and not os.path.exists(p): continue  # only Linux takes the rows with validation
                j = J(p); m = j['ms_per_frame']
                rows = j['cold_rows']
                levels = sorted({r['level'] for r in rows}, reverse=True); writers = sorted({r['writers'] for r in rows})
                print(f"  {scene} validation={j.get('validation','?')}: no_cache {m['no_cache']:.3f} gpu_only {m['gpu_only']:.3f} warm {m['warm_hits']:.3f}; cold ms/frame by level (rows) and writers (columns {writers}):")
                for L in levels:
                    cells = []
                    for w in writers:
                        r = [x for x in rows if x['level'] == L and x['writers'] == w]
                        cells.append(f"{r[0]['ms_per_frame']:.3f}" if r else '  -  ')
                    print(f"    level {L:2d}: " + '  '.join(cells))
                best = min(rows, key=lambda r: r['ms_per_frame'])
                print(f"    lowest: level {best['level']} writers {best['writers']} at {best['ms_per_frame']:.3f}; level 3 with 4 writers: " + ', '.join(f"{r['ms_per_frame']:.3f}" for r in rows if r['level'] == 3 and r['writers'] == 4))
elif kind == 'edit':
    for d in dirs:
        print(os.path.basename(d))
        names = [n for n in sorted(os.listdir(d)) if n.startswith('edit-')]
        if not names: sys.exit(f'{d}: no edit rows')
        for name in names:
            p = f'{d}/{name}/editloop.json'
            j = J(p); tot = [r['total'] for r in j['runs']]; med = j['median']
            print(f"  {name[5:]:26s} runs {len(tot)} total median {st.median(tot):.3f} [{min(tot):.3f}-{max(tot):.3f}] max/min {max(tot)/min(tot):.2f} | builder(to_wire) {med['to_wire']:.3f} lint {med['lint']:.3f} sheet {med['sheet']:.3f} cells {med.get('sheet_rendered',0)} load at the probe's end {j['load'][0]:.2f}")
elif kind == 'w3d':
    for d in dirs:
        print(os.path.basename(d))
        for l in open(f'{d}/replay.jsonl'):
            if not l.strip(): continue
            r = json.loads(l); size = '4k' if r['width'] == 3840 else '1080p'
            print(f"  {r['workload']:5s} {size:5s} steps {r['steps']} slots {r['slots']} {r['sync']:7s} {r['transparency']:10s} fps {r['fps']:7.2f} ms {r['ms_per_frame']:8.3f} gpu med {r['gpu_ms_median']:8.3f} [{r['gpu_ms_min']:.3f}-{r['gpu_ms_max']:.3f}] max/min {r['gpu_ms_max']/r['gpu_ms_min']:.3f} barriers {r['barriers_per_frame']:.0f} layouts {r['layout_changes_per_frame']:.0f} tier1 {r['tier1_mib']:.1f} MiB load {r['load'][0]:.2f} validation {r['validation']}")
elif kind == 'expr':
    for d in dirs:
        rows = [json.loads(l) for l in open(f'{d}/expr.jsonl') if l.strip()]
        s = [r for r in rows if r['event'] == 'summary'][0]; ed = [r for r in rows if r['event'] == 'edit']
        print(os.path.basename(d), 'load', [r for r in rows if r['event'] == 'meta'][0]['load_start'], '->', s['load_end'])
        for k, v in s.items():
            if 'median' in k: print(f'  {k}: {v:.4f}')
        for ev in ('tape', 'kernel'):
            x = [r['max_ms'] / r['min_ms'] for r in ed if r['evaluator'] == ev]
            print(f"  {ev} edit rows {len(x)}: max/min median {st.median(x):.2f}, largest {max(x):.2f}, over 1.25 in {sum(1 for v in x if v > 1.25)}")
elif kind == 'media':
    for d in dirs:
        rows = [json.loads(l) for l in open(f'{d}/media.jsonl') if l.strip()]
        print(os.path.basename(d), 'load', min(r['load_before'][0] for r in rows), 'to', max(r['load_after'][0] for r in rows), 'ok', all(r['ok'] for r in rows))
        groups = {}
        for r in rows:
            if r.get('timed'): groups.setdefault((r['path'], r['size'], r['in_flight']), []).append(r)
        for (path, size, n), v in sorted(groups.items()):
            m = lambda k: st.median([x[k] for x in v])
            print(f"  {path:14s} {size:5s} in flight {n} reps {len(v)} fps end to end {m('fps_end_to_end'):8.2f} frames {m('fps_frames'):8.2f} cpu ms/frame {m('cpu_ms_per_frame'):.2f} child {m('child_cpu_ms_per_frame'):.2f} service {m('service_cpu_ms_per_frame'):.2f}")
elif kind == 'diff':
    if len(dirs) != 3: sys.exit(__doc__)
    what, a, b = dirs
    def figures(d):
        out = {}
        if what in ('cost', 'sweep'):
            for scene in ('foundation_seams', 'vertex_form'):
                for v in ('', '-validation'):
                    p = f'{d}/cost-{scene}{v}.json'
                    if v and not os.path.exists(p): continue
                    j = J(p)
                    if what == 'cost':
                        for k in ('gpu_only', 'no_cache', 'cold_writing', 'warm_hits'): out[(scene + v, k)] = j['ms_per_frame'][k]
                    else:
                        for r in j['cold_rows']: out[(scene + v, r['level'], r['writers'])] = r['ms_per_frame']
        elif what == 'edit':
            for name in sorted(os.listdir(d)):
                if name.startswith('edit-'): out[name] = st.median([r['total'] for r in J(f'{d}/{name}/editloop.json')['runs']])
        elif what == 'w3d':
            for l in open(f'{d}/replay.jsonl'):
                if l.strip():
                    r = json.loads(l)
                    out[(r['workload'], r['width'], r['steps'], r['slots'], r['sync'], r['transparency'])] = r['ms_per_frame']
        elif what == 'expr':
            rows = [json.loads(l) for l in open(f'{d}/expr.jsonl') if l.strip()]
            out = {k: v for k, v in [r for r in rows if r['event'] == 'summary'][0].items() if 'median' in k}
        elif what == 'media':
            groups = {}
            for r in (json.loads(l) for l in open(f'{d}/media.jsonl') if l.strip()):
                if r.get('timed'): groups.setdefault((r['path'], r['size'], r['in_flight']), []).append(r['fps_end_to_end'])
            out = {k: st.median(v) for k, v in groups.items()}
        else:
            sys.exit(__doc__)
        if not out: sys.exit(f'{d}: no figures of kind {what}')
        return out
    A, B = figures(a), figures(b)
    if set(A) != set(B): sys.exit(f'the two takes do not hold the same figures: {sorted(set(A) ^ set(B), key=str)}')
    rel = {k: abs(A[k] - B[k]) / min(A[k], B[k]) * 100 for k in A}
    worst = max(rel, key=rel.get)
    print(f"{what}: {len(rel)} figures; largest difference {rel[worst]:.1f}% at {worst} ({A[worst]:.4g} against {B[worst]:.4g})")
    for k in sorted((k for k in rel if rel[k] > 10), key=str): print(f"  over 10%: {k} {A[k]:.4g} against {B[k]:.4g} ({rel[k]:.1f}%)")
else:
    sys.exit(__doc__)
