import numpy as np, subprocess, sys
D=np.pi/180
def frames(f,ss,n,w=854,h=480,fps=30):
    raw=subprocess.run(["ffmpeg","-v","error","-ss",str(ss),"-i",f,"-frames:v",str(n),"-vf",f"fps={fps},scale={w}:{h},format=gray","-f","rawvideo","-"],capture_output=True).stdout
    return np.frombuffer(raw,np.uint8).reshape(-1,h,w).astype(float)
def grid(z,rs,th,w=854,h=480):
    look=np.array((0,0,5.2)); e=13*D; ahead=np.array((0,np.cos(e),-np.sin(e))); eye=look-64*ahead
    up=np.array((0,np.sin(e),np.cos(e))); k=(h/2)/np.tan(10*D)
    R,T=np.meshgrid(rs,th,indexing="ij"); p=np.stack((R*np.cos(T),R*np.sin(T),np.full_like(R,z)),-1)-eye
    d=p@ahead; return w/2+p[...,0]/d*k, h/2-(p@up)/d*k
th=np.arange(-150,-30,.25)*D
def sub(A,B,lim=80):
    "how far B's pattern lies from A's along the wheel, in degrees, finer than a sample; and how alike they are"
    best=[]
    for s in range(-lim,lim+1):
        a=A[:,max(0,s):A.shape[1]+min(0,s)]; b=B[:,max(0,-s):B.shape[1]+min(0,-s)]
        a=a-a.mean(1,keepdims=True); b=b-b.mean(1,keepdims=True)
        best.append((a*b).sum()/np.sqrt((a*a).sum()*(b*b).sum()+1e-9))
    i=int(np.argmax(best)); d=0
    if 0<i<len(best)-1: l,c,r=best[i-1:i+2]; d=.5*(l-r)/(l-2*c+r)
    return -(i-lim+d)*.25, best[i]
# tools/py tests/spin.py <video> <from> <seconds> [camera as in hands]: the wheel's speed in degrees a second, every third of a second.
# The wheel's top is unrolled and each picture laid over the next but one; what stands still (the light) is taken away first.
f,ss,n=sys.argv[1],float(sys.argv[2]),int(float(sys.argv[3])*30)
F=frames(f,ss,n); x,y=grid(-.8,np.arange(8.5,15,.25),th); xi,yi=np.clip(np.round(x).astype(int),0,853),np.clip(np.round(y).astype(int),0,479)
P=np.array([q[yi,xi] for q in F]); v=[]
for i in range(len(P)-2):
    m=P[max(0,i-20):i+20].mean(0); v.append(sub(P[i]-m,P[i+2]-m))
v=np.array(v)
for k in range(0,len(v)-9,10): print(f"{ss+k/30:7.2f} s  {np.median(v[k:k+10,0])*15:7.1f} deg/s   alike {v[k:k+10,1].mean():.2f}")
