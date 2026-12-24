"""rows.py FILE...: pld-rays' timed rows as a table: ms by pass, their sum, clock and watts."""
import json, sys
for path in sys.argv[1:]:
    print(path.split('/')[-1])
    for l in open(path):
        if not l.startswith('{'): continue
        r = json.loads(l)
        if 'ms' not in r: continue
        extra = ' '.join(f'{k} {r[k]:.4g}' for k in ('rays_a_pixel', 'edge_pixels', 'rays_m', 'top_mb', 'instances') if r.get(k))
        print(f"  {r['name']:9s} {r['whole']:7.3f} = " + ' + '.join(f'{k} {v:.3f}' for k, v in r['ms'].items()) + f"   {r['mhz']} MHz {r['watt']} W   {extra}")
