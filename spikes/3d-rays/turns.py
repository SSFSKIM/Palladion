import sys, numpy as np, struct
def turns(path):
    b=open(path,'rb').read(); h=struct.unpack('16I',b[:64]); steps,recs,draws,mats=h[4],h[5],h[6],h[10]
    o=64+steps*352+steps*64+steps*8+recs*240
    d=np.frombuffer(b,np.uint32,draws*4,o).reshape(-1,4); o+=draws*16
    m=np.frombuffer(b,np.float32,mats*12,o).reshape(-1,3,4).astype(float)
    out=[]
    for r in d:
        if r[2]&4 and not r[2]&1:
            a,z=m[r[3]][:,:3],m[r[3]+steps-1][:,:3]
            try: R=z@np.linalg.inv(a)
            except Exception: continue
            s=np.cbrt(abs(np.linalg.det(R))); c=(np.trace(R/s)-1)/2; out.append(np.degrees(np.arccos(np.clip(c,-1,1)))*steps/(steps-1))
    return out
for p in sys.argv[1:]:
    t=turns(p); print(p.split('/')[-1], 'movers', len(t), 'turn in degrees a shutter: median %.2f max %.2f'%(np.median(t),max(t)) if t else 'none')
