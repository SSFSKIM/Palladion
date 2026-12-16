"""Independent direct sample quadrature; no imports from the interval implementation."""
import numpy as np
import json,sys
with open(sys.argv[1]) as f:
    header, *rows = map(json.loads,f)
assert len(rows)==512 and [(r[0],r[1]) for r in rows]==list(np.ndindex(16,32))
target=np.array([r[2:4] for r in rows]).reshape(16,32,2)
assert np.isfinite(target).all()
counts={k:(header["setup"][k]+sum(r[4][k] for r in rows))/512 for k in header['setup'] if k!='peak'}
print('proxy',sum(counts.values()),counts, 'max',max(r[4]['peak'] for r in rows))
points=np.array([1,3,5,7])/8
mask=np.arange(1,128,2)/128
mask[[8,24,40,56]]=points
def srgb(v):return np.where(v<=.0031308,v*12.92,v**(1/2.4)*1.055-.055)
def linear(v):return np.where(v<=.04045,v/12.92,((v+.055)/1.055)**2.4)
def integral(n):
    g,w=np.polynomial.legendre.leggauss(n)
    result=np.empty_like(target)
    for f in range(16):
        start=f*5/4-79/256
        cells=start+np.arange(256)/256
        t=(cells[:,None]+(1+g)/512)[:,:,None]
        stop=np.clip(np.abs((t%2)-1)/4-1/8,-3/64,3/64)
        for x in range(32):
            # Slat, pane, moving occlusion kinks and all mask crossings are
            # on the 256 lattice. Sample the continuous flux inside each cell.
            ray=x+points
            pane=((ray+.25-t/2)%4 < 11/8)
            dark=((ray+t-.375)%3 < 7/16)
            center=ray-1.71813-1.5*t
            def gg(z):return z/np.hypot(z,.00117)
            glint=4.5*(gg(center+stop)-gg(center-3/64))*(~dark)*np.where(pane,.4,1)
            total=glint+np.where(dark,.012,.055)*np.where(pane,.4,1)+.114*pane
            weights=w[None,:,None]/512
            energy=(glint*weights).sum()/4
            cellflux=(total*weights).sum(axis=1)
            # Reconstruct contiguous overlay states from direct sample membership.
            left=2*(cells[:,None]+1/512)-4.25-x
            coverage=((mask>=left)&(mask<left+.25)).mean(axis=1)
            visible=(points<left)|(points>=left+.25)
            edges=np.r_[0,1+np.flatnonzero((np.diff(coverage)!=0)|np.any(visible[1:]!=visible[:-1],axis=1)),256]
            exposed=0
            for i,j in zip(edges,edges[1:]):
                dt=(j-i)/256
                v=cellflux[i:j].sum(axis=0)[visible[i]].mean()/dt
                mapped=min((16*v+v*v)/(16+16*v),1)
                exposed+=dt*linear((1-coverage[i])*srgb(mapped))
            result[f,x]=[255*srgb(exposed),energy]
    return result
def report(label,actual,ref):
    err=actual-ref
    code=err[:,:,0]
    print(label,'max',np.abs(code).max(),'RMS',np.mean(code**2)**.5,'temporal',np.mean(np.diff(code,axis=0)**2)**.5,
          'energy%',100*np.abs(err[:,:,1].sum(axis=1)).sum()/ref[:,:,1].sum(),'total energy',ref[:,:,1].sum())
prior=None
for n in (16,32,64):
    ref=integral(n)
    report(n,target,ref)
    if prior is not None:report("convergence",prior,ref)
    prior=ref
