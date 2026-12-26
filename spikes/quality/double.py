"""A 4K file of a 1080p drawing, brightness doubled and colours whole, against the 4K drawing and a 1080p file
(docs/doperpowers/plans/2026-12-26-c12-n4-doubled.md): bytes, and how near to the drawings what a viewer gets is, on a 4K screen and on a 1080p one.

  BIN=FOLDER python3 spikes/quality/double.py PACKAGES OUT NAME:FIRST[:N] ...     FOLDER: one with palladion and palladiond; needs numpy and NVENC"""
import json,os,subprocess,sys,tempfile
from pathlib import Path
import numpy as np
P,O=Path(sys.argv[1]),Path(sys.argv[2]); O.mkdir(parents=True,exist_ok=True)
FF=sorted(Path.home().glob('.local/share/palladion-deps/linux-x86_64/pkgs/ffmpeg*/bin/ffmpeg'))[-1]
B=os.environ['BIN']
KR,KB=.2126,.0722
def pngs(d):
    fs=sorted(Path(d).rglob('*.png')); o=subprocess.run([FF,'-v','error','-i',fs[0],'-f','null','-'],capture_output=True)
    for f in fs:
        yield f
def load(f,w,h):
    return np.fromfile(f,np.uint8).reshape(h,w,4)[...,:3].astype(np.float32)/255
def ycc(v):  # R'G'B' to Y, Cb, Cr in 0..1023 limited
    y=v@np.array([KR,1-KR-KB,KB],np.float32); cb=(v[...,2]-y)/(2*(1-KB)); cr=(v[...,0]-y)/(2*(1-KR))
    return 64+876*y, np.stack([512+896*cb,512+896*cr],-1)
def rgb(y,c):
    y=(y-64)/876; cb=(c[...,0]-512)/896; cr=(c[...,1]-512)/896
    r=y+2*(1-KR)*cr; b=y+2*(1-KB)*cb; g=(y-KR*r-KB*b)/(1-KR-KB)
    return np.clip(np.stack([r,g,b],-1),0,1)
def half(a): return (a[0::2,0::2]+a[1::2,0::2]+a[0::2,1::2]+a[1::2,1::2])/4
def twice(a): return a.repeat(2,0).repeat(2,1)
def conv(a,k,axis):
    r=len(k)//2; p=np.pad(a,[(r,r) if i==axis else (0,0) for i in range(a.ndim)],'edge'); out=0
    for i,w in enumerate(k): out=out+w*np.take(p,range(i,i+a.shape[axis]),axis)
    return out
def phase(t,kind):  # weights over drawn pixels -2..2 for a sample at distance t from pixel 0's centre
    x=np.arange(-2,3)-t; a=np.abs(x)
    if kind=='bicubic':
        A=-.5; w=np.where(a<1,(A+2)*a**3-(A+3)*a**2+1,np.where(a<2,A*a**3-5*A*a**2+8*A*a-4*A,0))
    elif kind=='lanczos': w=np.where(a<3,np.sinc(x)*np.sinc(x/3),0)
    else: w=np.where(a<1,1-a,0)
    return w/w.sum()
def up(a,kind):
    for ax in (0,1):
        lo,hi=conv(a,phase(-.25,kind),ax),conv(a,phase(.25,kind),ax)
        a=np.stack([lo,hi],ax+1).reshape([a.shape[0]*(2 if ax==0 else 1),a.shape[1]*(2 if ax==1 else 1)])
    return a
def kept(a,kind):  # what the player's halving undoes: each 2x2 has the drawn pixel's mean
    u=up(a,kind); return u+twice(a-half(u))
def chroma420(c):  # left sited, 1 2 1 across, sharpened as samples10.slang does but for its squares
    l=np.pad(c,((0,0),(1,0),(0,0)),'edge')[:,:-1]; r=np.pad(c,((0,0),(0,1),(0,0)),'edge')[:,1:]
    m=(l+2*c+r)/4; m=(m[0::2,0::2]+m[1::2,0::2])/2; q=np.pad(m,((1,1),(1,1),(0,0)),'edge')
    return m-(q[:-2,1:-1]+q[2:,1:-1]+q[1:-1,:-2]+q[1:-1,2:]-4*m)/8
def chromaUp(c):  # a player's: bilinear, sited at the left
    h,w=c.shape[:2]; q=np.pad(c,((0,0),(0,1),(0,0)),'edge'); x=np.stack([c,(q[:,:-1]+q[:,1:])/2],2).reshape(h,2*w,2)
    q=np.pad(x,((1,1),(0,0),(0,0)),'edge'); return np.stack([x*.75+q[:-2]*.25,x*.75+q[2:]*.25],1).reshape(2*h,2*w,2)
class Enc:
    def __init__(s,name,w,h,qp=21):
        s.f=O/f'{name}.mp4'; s.p=subprocess.Popen([FF,'-v','error','-y','-f','rawvideo','-pix_fmt','p010le','-s',f'{w}x{h}','-r','60','-i','-','-c:v','hevc_nvenc','-preset','p1','-tune','hq','-rc','constqp','-qp',str(qp),'-qp_cb_offset','-6','-qp_cr_offset','-6','-profile:v','main10','-bf','0','-g','120',s.f],stdin=subprocess.PIPE)
    def add(s,y,c):
        for p in (y,c): s.p.stdin.write((np.clip(np.floor(p+.5),0,1023).astype(np.uint16)<<6).tobytes())
    def end(s): s.p.stdin.close(); assert s.p.wait()==0
def decoded(f,w,h):
    p=subprocess.Popen([FF,'-v','error','-i',f,'-f','rawvideo','-pix_fmt','p010le','-'],stdout=subprocess.PIPE); n=w*h*3
    while len(r:=p.stdout.read(n))==n:
        a=np.frombuffer(r,np.uint16).astype(np.float32)/64; yield a[:w*h].reshape(h,w),a[w*h:].reshape(h//2,w//2,2)
ARMS=['plain','bicubic','lanczos','bicubic-kept','lanczos-kept']
def main():
    print('film | arm | kB | 4K screen: brightness, colours dB | 1080p screen, halved by the mean | by bicubic')
    for a in sys.argv[3:]:
        s,first,n=(a.split(':')+['60'])[:3]; first,n=int(first),int(n)
        for size in ('1920x1080','3840x2160'):
            d=O/f'{s}-{size}'
            if not d.exists(): subprocess.run([B+'/palladion','render',P/f'{s}.pldn','--preset','master-1080p','--size',size,'--frames',','.join(map(str,range(first,first+n))),'--out',d,'--no-cache'],check=True,stdout=subprocess.DEVNULL)
        lo,hi=[sorted(p for p in (O/f'{s}-{z}'/'frames').iterdir()) for z in ('1920x1080','3840x2160')]; lo,hi=lo[:n],hi[:n]
        e={'1080p file':Enc(s+'.hd',1920,1080),'4K drawing':Enc(s+'.uhd',3840,2160)}|{k:Enc(s+'.'+k,3840,2160) for k in ARMS}
        truth=[]
        for f,g in zip(lo,hi):
            v,V=load(f,1920,1080),load(g,3840,2160); y,c=ycc(v); Y,C=ycc(V); truth.append((y,c,Y,C))
            e['1080p file'].add(y,chroma420(c)); e['4K drawing'].add(Y,chroma420(C))
            for k in ARMS: e[k].add(twice(y) if k=='plain' else kept(y,k[:-5]) if k.endswith('-kept') else up(y,k),c)
        for k,x in e.items():
            x.end(); w,h=(1920,1080) if k=='1080p file' else (3840,2160); q=np.zeros(6)
            for (yd,cd),(y,c,Y,C) in zip(decoded(x.f,w,h),truth):
                if w==1920: hd,hc=yd,chromaUp(cd); bd=hd; ud,uc=up(yd,'bicubic'),twice3(hc)
                else: hd,hc=half(yd),cd; ud,uc=yd,chromaUp(cd); bd=down(yd)
                q+=[np.mean((ud-Y)**2),np.mean((uc-C)**2),np.mean((hd-y)**2),np.mean((hc-(c if k!='4K drawing' else halfc(C)))**2),np.mean((bd-y)**2),1]
            db=[10*np.log10(1023**2/max(m/q[5],1e-9)) for m in q[:5]]
            print(f"{s} | {k} | {x.f.stat().st_size/1e3:.0f} | {db[0]:.2f} {db[1]:.2f} | {db[2]:.2f} {db[3]:.2f} | {db[4]:.2f}",flush=True)
def twice3(c): return c.repeat(2,0).repeat(2,1)
def halfc(C): return (C[0::2,0::2]+C[1::2,0::2]+C[0::2,1::2]+C[1::2,1::2])/4
def down(a):  # bicubic halving, as a browser or ffmpeg does
    k=np.array([-.0117,-.0352,.1055*.5+.0,.0,.0]); x=np.arange(-3.5,4)/2; t=np.abs(x); A=-.5
    w=np.where(t<1,(A+2)*t**3-(A+3)*t**2+1,np.where(t<2,A*t**3-5*A*t**2+8*A*t-4*A,0)); w/=w.sum()
    for ax in (0,1):
        n=a.shape[ax]; p=np.pad(a,[(3,4) if i==ax else (0,0) for i in range(2)],'edge'); out=0
        for i,q in enumerate(w): out=out+q*np.take(p,range(i,i+n,2),ax)
        a=out
    return a
main(); print('ended')
