"""passes.py ENGINE_ROW...: what the engine's shutter costs by pass (pld-frame-stages passes, several runs a file), ms a frame,
and how much of it is there only for the second view and for the layer under the first."""
import json, re, sys
SECOND = {'clear.view1', 'view1', 'motion1', 'views1', 'sweep1', 'clear.full1', 'again1', 'lists1', 'clear.light1', 'shapes1'}
UNDER = {'view0.under', 'motion0.under', 'views.under', 'hidden', 'shapes0.under', 'clear.opened', 'clear.hidden'}
for path in sys.argv[1:]:
    runs = [json.loads(l) for l in open(path) if l.startswith('{')]
    by = {}
    for r in runs:
        for k, v in r['node_us'].items(): by.setdefault(k, []).append(v[0] / 1e3)
    ms = {k: sorted(v)[len(v) // 2] for k, v in by.items()}
    cut = {k: re.sub(r'^engine\.shutter\.(shutter\.)?', '', k) for k in ms}
    print(path.split('/')[-1], f"gpu {sorted(r['gpu_ms'] for r in runs)[len(runs) // 2]:.3f} ms a frame, passes {sum(ms.values()):.3f}")
    for name, group in (('second view', SECOND), ('under the first', UNDER)):
        inside = {cut[k]: v for k, v in ms.items() if cut[k] in group}
        print(f'  {name}: {sum(inside.values()):.3f} =', ', '.join(f'{k} {v:.3f}' for k, v in sorted(inside.items(), key=lambda x: -x[1])))
    rest = {cut[k]: v for k, v in ms.items() if cut[k] not in SECOND | UNDER}
    print('  the rest:', ', '.join(f'{k} {v:.3f}' for k, v in sorted(rest.items(), key=lambda x: -x[1]) if v >= .003))
