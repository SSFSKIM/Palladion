"""On the build host: the half-lit Earth as a picture, seen from beyond the Moon: earth.py sun_azimuth phase -> out/earth.png"""
import sys, numpy as np
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent)); from png import save
out=Path(__file__).parent.parent/'out'; az,al=np.radians(float(sys.argv[1])),np.radians(float(sys.argv[2]))
S=1536; W=1.12; q=(np.arange(S)+.5)/S*2-1; x,y=np.meshgrid(q*W,-q*W); r=np.hypot(x,y); z=np.sqrt(np.clip(1-r*r,0,None)); p=np.stack([x,y,z],-1)
sun=np.array([np.cos(az)*np.sin(al),np.sin(az)*np.sin(al),np.cos(al)])
rng=np.random.default_rng(12); G=rng.normal(size=(4096,3)); G/=np.linalg.norm(G,axis=1,keepdims=True); perm=rng.permutation(4096)
def noise(p):
    i=np.floor(p).astype(int); f=p-i; u=f**3*(f*(f*6-15)+10); t=0
    for k in range(8):
        d=np.array([k&1,k>>1&1,k>>2]); c=i+d; g=G[perm[(perm[(perm[c[...,0]&4095]+c[...,1])&4095]+c[...,2])&4095]]
        w=np.prod(np.where(d,u,1-u),-1); t=t+w*((f-d)*g).sum(-1)
    return t*1.6
def fbm(p,f,o,g=.55):
    t=0; a=1
    for k in range(o): t=t+a*noise(p*f+k*7.31); f*=2.07; a*=g
    return t
def turn(p,axis,a):
    axis=axis/np.linalg.norm(axis); c,s=np.cos(a)[...,None],np.sin(a)[...,None]
    return p*c+np.cross(np.broadcast_to(axis,p.shape),p)*s+axis*(p@axis)[...,None]*(1-c)
# storms wind the clouds up about their middles
c=p.copy()
for at,size,wind in (((-.45,.35,.8),.20,2.3),((.12,-.42,.9),.17,-2.5),((-.62,-.3,.7),.15,-2.1),((.05,.72,.65),.17,2.4),((.45,.18,.85),.13,1.9),((-.12,.02,1.),.09,1.3),((-.2,.62,.75),.12,2.0),((.4,.55,.7),.13,1.8)):
    a=np.array(at)/np.linalg.norm(at); d=np.arccos(np.clip(p@a,-1,1)); c=turn(c,a,wind*np.exp(-(d/size)**2*1.5))
axis=np.array([.25,.95,.1]); axis/=np.linalg.norm(axis); lat=np.arcsin(np.clip(p@axis,-1,1))
warp=np.stack([noise(c*2.1+9),noise(c*2.1+31),noise(c*2.1+57)],-1); e=c+.33*warp; e=e-axis*(e@axis)[...,None]*(-.35) # stretched along the winds
band=.10*np.cos(lat*5.2)+.16*np.exp(-((lat-.75)/.25)**2)+.18*np.exp(-((lat+.72)/.28)**2)-.10*np.exp(-((lat-.32)/.2)**2)-.08*np.exp(-((lat+.33)/.18)**2)
f=fbm(e,3.6,9,.66)+1.1*band; cloud=np.clip((f+.02)/.80,0,1)**1.25; cloud=np.clip(cloud+.55*np.clip(fbm(c,17,6,.68)-.05,0,1)*np.clip(f*4+.5,0,1),0,1)
land=np.clip((fbm(p+3.3,1.35,7,.52)-.30)/.03,0,1); dry=np.clip(.5+1.6*fbm(p,4.1,5),0,1)
ocean=np.stack([np.full(S*S,k).reshape(S,S) for k in (.010,.042,.125)],-1); ground=np.array([.23,.145,.075])*dry[...,None]+np.array([.05,.085,.035])*(1-dry[...,None])
pole=np.clip((np.abs(lat)-1.27)/.08,0,1)
base=ocean*(1-land[...,None])+ground*land[...,None]; base=base*(1-pole[...,None])+.75*pole[...,None]
m=p@sun; mu=np.clip(z,.02,1); day=np.clip(m,0,None)
sh=np.clip(1-.35*np.clip(cloud-np.roll(np.roll(cloud,-5,0),4,1),0,1),0,1)
half=sun+np.array([0,0,1]); half/=np.linalg.norm(half); glint=np.clip(p@half,0,1)**90*.9*(1-land)*(1-cloud)
col=(base*(1-cloud[...,None])+np.array([.80,.82,.85])*cloud[...,None]*sh[...,None])*day[...,None]*1.15+glint[...,None]*np.array([1,.9,.75])*.5
air=np.clip(m+.16,0,1)[...,None]*np.array([.10,.24,.62]); haze=(1-np.exp(-.10/np.clip(mu,.09,1)))[...,None]*air*1.5
low=np.exp(-((m-.03)/.07)**2)[...,None]*np.array([.30,.11,.03])*.10 # the evening line
disc=col*np.exp(-np.array([.05,.09,.17])/np.clip(mu,.12,1)[...,None])+haze+low*np.clip(m+.1,0,1)[...,None]*2
px=W*2/S; cov=np.clip((1-r)/px+.5,0,1)[...,None]
dirm=(x*sun[0]+y*sun[1])/np.maximum(r,1e-6); rim=np.exp(-np.clip(r-1,0,None)/.008)[...,None]*np.clip(dirm+.12,0,1)[...,None]*np.array([.16,.42,1.])*.9
img=disc*cov+rim*(1-cov); img=np.clip(img,0,1)
enc=np.where(img<=.0031308,12.92*img,1.055*np.maximum(img,1e-9)**(1/2.4)-.055)
save(str(out/'earth.png'),np.round(enc*255).astype(np.uint8))
