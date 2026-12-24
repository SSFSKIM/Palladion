import json,sys,collections,statistics as S
BAD=[]
R=collections.defaultdict(list); P=collections.defaultdict(list)
for l in open(sys.argv[1]):
    l=l.strip()
    if not l: continue
    try: d=json.loads(l)
    except Exception as e: BAD.append(str(e)[:80]); continue
    if 'failed' in d: print(d); continue
    k=(d['scene'],d['switch'],d['width'],d['steps'])
    if d['mode']=='rate': R[k,d['on']].append((d['frame_ms'],d['gpu_ms'],d['gpu_busy'],float(d['load']),d['mhz']))
    else:
        for n,v in d['node_us'].items(): P[k,d['on'],n].append(round(v[0]*v[1],1))
        P[k,d['on'],'ALL'].append(round(sum(v[0]*v[1] for v in d['node_us'].values()),1))
keys=sorted({k for k,_ in R})
for k in keys:
    print(*k)
    for on in sorted({o for kk,o in R if kk==k},key=lambda o:(o!='off',o)):
        r=R[k,on]; print('  ',on,'frame',S.median(x[0] for x in r),[x[0] for x in r],'gpu',S.median(x[1] for x in r),[x[1] for x in r],'busy',[x[2] for x in r],'load',[x[3] for x in r],[x[4] for x in r])
    names={n for kk,o,n in P if kk==k}
    rows=[]
    for n in names:
        a={o:P[kk,o,m] for kk,o,m in list(P) if kk==k and m==n}
        if max(max(x) for x in a.values())>25: rows.append((-max(a.get('off',[0])),n,a))
    for _,n,a in sorted(rows,key=lambda r:r[:2])[:12]: print('     ',n,a)

if BAD: print('unread rows',len(BAD),BAD[0])
