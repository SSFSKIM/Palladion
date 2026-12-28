import gzip,sys,statistics as S
for p in sys.argv[1:]:
    laps=[[]]
    for l in gzip.open(p,'rt'):
        if l.startswith('LAP'):
            laps.append([]); continue
        v=l.strip().split(','); 
        if len(v)>=16 and all(x for x in v[:16]): laps[-1].append([int(x) for x in v[:16]])
    M=2**20
    print(p.split('/')[-1])
    prev=None
    for i,L in enumerate(laps):
        if not L: continue
        a,b=prev or L[0],L[-1]; prev=b
        idle=[r[6]/M for r in L]; held=[r[5]/M for r in L]; ch=[r[7]/M for r in L]
        beside=[(r[5]-r[6]-r[7])/M for r in L]
        print(f'  part {i}: {len(L)} admits; made buffers {b[1]-a[1]} textures {b[2]-a[2]}; freed {b[3]-a[3]} {b[4]-a[4]}; asked {b[15]-a[15]} places made {b[12]-a[12]} found with image {b[13]-a[13]}; missed {b[10]-a[10]} cleared {b[11]-a[11]}; charged mean {S.mean(ch):.0f} peak {max(ch):.0f}; held mean {S.mean(held):.0f} peak {max(held):.0f}; kept mean {S.mean(idle):.0f} peak {max(idle):.0f}; gaps+rounding mean {S.mean(beside):.0f} peak {max(beside):.0f}; past peak {max(r[8] for r in L)/M:.0f}; limit {b[9]/M:.0f}')
