# cmp.py FRAMES(,) REF NAMES... : errors of out/one/NAME against REF, over all frames; SHEET=file: frame's pictures
import numpy as np, sys, os
R=os.path.expanduser("~/film-light/out/one"); frames=sys.argv[1].split(","); H,W=540,960
def film(c): c=np.maximum(c*2**-.263,0); return np.clip(c*(2.51*c+.03)/(c*(2.43*c+.59)+.14),0,1)
def codes(c): return np.where(c<=.0031308,12.92*c,1.055*np.maximum(c,1e-9)**(1/2.4)-.055)*255
def lab(c):
    m=np.cbrt(c@np.array([[.4122214708,.2119034982,.0883024619],[.5363325363,.6806995451,.2817188376],[.0514459929,.1073969566,.6299787005]]))
    return m@np.array([[.2104542553,1.9779984951,.0259040371],[.7936177850,-2.4285922050,.7827717662],[-.0040720468,.4505937099,-.8086757660]])
T=np.array([float(x) for x in open(os.path.expanduser("~/film-light/src/agx_film_contrast.spi1d")).read().split("{")[1].split("}")[0].split()])
A=[np.array(m).reshape(3,3) for m in ([0.627403895934699,0.3292830383778838,0.043313065687417183,0.069097289358232,0.9195403950754588,0.011362315566309173,0.016391438875150224,0.08801330787722578,0.8955952532476239],[0.856627153315983,0.0951212405381588,0.0482516061458583,0.137318972929847,0.761241990602591,0.101439036467562,0.11189821299995,0.0767994186031903,0.811302368396859],[1.141732,-0.128736,-0.012996,-0.038268,1.051264,-0.012996,-0.038268,-0.128736,1.167004],[1.1271005818144368,-0.11060664309660323,-0.016493938717834573,-0.1413297634984383,1.157823702216272,-0.016493938717834257,-0.14132976349843826,-0.11060664309660294,1.2519364065950405],[1.660491002108435,-0.5876411387885496,-0.07284986331988487,-0.12455047452159075,1.1328998971259603,-0.008349422604369515,-0.018150763354905303,-0.10057889800800739,1.118729661362913])]
def agx(c):
    c=np.maximum(c@A[0].T,0)@A[1].T; c=np.clip((np.log2(np.maximum(c,1e-10))+12.969008)/16.499999,0,1); y=np.interp(c*4095,np.arange(4096),T); return np.clip(np.maximum(y@A[2].T@A[3].T,0)**2.2@A[4].T,0,1)
def linear(v): return np.where(v<=.04045,v/12.92,((v+.055)/1.055)**2.4)
def shown(n,f): c=np.fromfile(f"{R}/{n}/{f}.f32",np.float32).reshape(H,W,3).astype(float); return agx(c) if "+walk" in n else linear(c)
def read(n,f,b=2): c=shown(n,f); return c.reshape(H//b,b,W//b,b,3).mean((1,3))
ref=sys.argv[2]
for n in sys.argv[3:]:
    if any(not os.path.exists(f"{R}/{n}/{f}.f32") for f in frames): print(n,"missing"); continue
    e=[];d=[];prev=None;flick=[]
    for f in frames:
        a,b=read(ref,f),read(n,f); q=codes(b)-codes(a); e.append((q**2).mean()); d.append(np.linalg.norm(lab(a)-lab(b),axis=-1).ravel()*100)
        if prev is not None: flick.append(((q-prev)**2).mean())
        prev=q
    d=np.concatenate(d); print(f"{n:18s} rms {np.sqrt(np.mean(e)):6.2f}  worst 1% {np.quantile(d,.99):6.2f}  0.1% {np.quantile(d,.999):6.2f}  mean {d.mean():.3f}  error's change from frame to frame {np.sqrt(np.mean(flick)) if flick else 0:6.2f}")
if os.environ.get("SHEET"):
    from PIL import Image
    f=frames[0]; Image.fromarray(np.uint8(np.concatenate([codes(shown(n,f)) for n in [ref]+sys.argv[3:]],0)+.5)).save(os.environ["SHEET"],quality=93)
