"""A trial: the film look with strong colours kept in the lights (`hold`), on four frames of science-animation's blood shot. For the plan's row beside M5."""
import numpy as np, sys, os, subprocess
import film as F
from PIL import Image
S=os.path.expanduser('~/.local/share/palladion-science-animation/frames/s4/light/')
def load(n,w=960,h=540):
    import OpenEXR; c=OpenEXR.File(S+n+'.exr').channels(); a=(c['RGB'].pixels if 'RGB' in c else np.stack([c[k].pixels for k in 'RGB'],-1)).astype(np.float64)[...,:3]
    return a.reshape(h,1080//h,w,1920//w,3).mean((1,3))
base = F.shown


def hold(light,peak,h,lo=.12,hi=.55):
    f=base(light,'film',peak); c=np.maximum(light,0); m=c.max(-1,keepdims=True)
    t=base(np.repeat(m,3,-1),'film',peak).max(-1,keepdims=True)   # what film makes of a grey this bright
    t=np.maximum(t,f.max(-1,keepdims=True)); g=c*np.divide(t,m,out=np.zeros_like(m),where=m>0)
    white=1-1/(.06*np.maximum(m-1,0)+1); g=g+(t-g)*white          # far above white it still pales, as a flame must
    k=np.clip((t/min(peak,1)-lo)/(hi-lo),0,1); k=h*k*k*(3-2*k)
    return f+k*(g-f)


def _ease(x): x=np.clip(x,0,1); return x*x*(3-2*x)


def held(light, look='film', peak=1., under=.75, over=.5):
    """`hold` at every hue but round the orange of skin and fire in warm light, where film's own turn is the better one; less of it from white
    (`under`) to twice white (`over`), or a bright body loses its form. By encoded hue: 0 red, .5 orange, 1 yellow. The study's scarlet
    stands at .08, a face by candlelight at .33 to .39, a giant star at .42. The gap for skin closes towards pure colour (such a face keeps an
    encoded blue of .19 or more of its red), or the orange of a spectrum pales between its red and its yellow."""
    c=np.maximum(light,0); m=c.max(-1,keepdims=True); e=F.enc(c/np.maximum(m,1e-9)); r,g,b=e[...,0:1],e[...,1:2],e[...,2:]
    q=np.where((r>=g)&(g>=b),(g-b)/np.maximum(r-b,1e-9),np.where((r>=b)&(b>g),0.,1.))
    skin=_ease((q-.12)/.24)*_ease((1-q)/.4)*_ease(b/.22); f=base(light,'film',peak)
    return f+(1-skin)*(under-(under-over)*_ease(m-1))*(hold(light,peak,1)-f)


if __name__=='__main__':
    rows=[]
    for n in('asked','crowd','iron','skin'):
        a=load(n); print(n,a.shape,np.median(a.reshape(-1,3),0),a.max())
        fin=F.Finish(bloom=.14 if n=='iron' else .1,halation=.05,grain=0); r=[]
        for mode in('film',.6,1,'vivid'):
            F.shown=base if isinstance(mode,str) else (lambda l,look='film',peak=1.0,mode=mode:hold(l,peak,mode))
            r.append(F.film(a,fin,mode if isinstance(mode,str) else 'film'))
        rows.append(np.concatenate(r,1))
    im=(np.concatenate(rows)*255).round().clip(0,255).astype('u1')
    Image.fromarray(im).resize((2400,1350),Image.LANCZOS).save(os.path.expanduser('~/.local/share/c4-hold/hold2.png'))
    F.shown=base
    for c in([.551,.012,.006],[.978,.038,.019]):
        c=np.array([[c]]); print([tuple(int(v) for v in (F.enc(x[0,0])*255).round()) for x in(base(c,'film'),hold(c,1.,.6),hold(c,1.,1),base(c,'vivid'))])
