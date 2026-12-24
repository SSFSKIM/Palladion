import json,sys,re
for path in sys.argv[1:]:
    runs=[json.loads(l) for l in open(path) if l.startswith('{')]
    by={}
    for r in runs:
        for k,v in r['node_us'].items(): by.setdefault(k,[]).append(v[0]/1e3)
    ms={k:sorted(v)[len(v)//2] for k,v in by.items()}
    print(path.split('/')[-1], 'gpu', sorted(r['gpu_ms'] for r in runs)[len(runs)//2], 'sum', round(sum(ms.values()),3))
    for k,v in sorted(ms.items(), key=lambda x:-x[1])[:46]: print(f'   {v:.3f} {k}')
