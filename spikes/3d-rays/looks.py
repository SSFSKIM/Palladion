"""looks.py ROW...: the timed look-ups and ray arms of a frame, by pass."""
import json, sys
for path in sys.argv[1:]:
    print(path.split('/')[-1])
    for l in open(path):
        if '"ms"' not in l:
            if not l.startswith('{'): print('  ', l[:200].rstrip())
            continue
        r = json.loads(l); ms = {}
        for k, v in r['ms'].items(): ms[k] = v
        print(f"  {r['name']:11s} {r['whole']:6.3f} = " + ' '.join(f'{k} {v:.3f}' for k, v in ms.items()) + f"  {r['mhz']} MHz {r['watt']} W  "
              + ' '.join(f'{k} {r[k]:.3g}' for k in ('instants', 'hidden_share', 'hidden_rays_a_pixel', 'under_rays_a_pixel', 'rays_a_pixel') if r.get(k)))
