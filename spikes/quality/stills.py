"""What finer key frames and standing pictures bring (docs/doperpowers/plans/2026-12-26-c12-n4-finer-stills.md).

  python3 spikes/quality/stills.py DIR FRAMES

DIR holds NAME.ARM.mp4, 1080p in 10 bits: every arm of a video, one of them `base`, and `truth`, the same video encoded at a quantiser of 2.
Compares the first FRAMES pictures: bytes, PSNR of brightness and colours, of the pictures that stand for 12 frames or more, and of
the pixels that move, and of those that have moved since the last key frame and have stood for 14 pictures or more; and how much the pixels that stand still in the truth change at a key frame and at another picture (rms of 1023)."""
import subprocess,sys,glob,os,numpy as np
from concurrent.futures import ProcessPoolExecutor
D=sys.argv[1]; N=int(sys.argv[2]); W,H=1920,1080
b=os.path.dirname(sorted(glob.glob(os.path.expanduser('~/.local/share/palladion-deps/linux-x86_64/pkgs/ffmpeg*/bin/ffprobe')))[-1])
def frames(f):
    p=subprocess.Popen([b+'/ffmpeg','-v','error','-threads','2','-i',f,'-frames:v',str(N),'-fps_mode','passthrough','-f','rawvideo','-pix_fmt','yuv420p10le','-'],stdout=subprocess.PIPE)
    n=W*H*3
    while True:
        r=p.stdout.read(n)
        if len(r)<n: break
        yield np.frombuffer(r,np.uint16)
def packets(f):
    o=subprocess.run([b+'/ffprobe','-v','error','-select_streams','v:0','-show_entries','packet=size,flags','-of','csv=p=0',f],capture_output=True,text=True).stdout.split()
    return [(int(a.split(',')[0]),'K' in a.split(',')[1]) for a in o if ',' in a]
def one(a):
    s,arm=a; f=f'{D}/{s}.{arm}.mp4'; t=f'{D}/{s}.truth.mp4'; p=packets(f); L=W*H
    y=c=hy=hn=n=0; mv=[]; pulse=[]; other=[]; pt=pf=None; age=np.zeros(L,np.int32); moved=np.zeros(L,bool); rs=rn=0
    for i,(x,z) in enumerate(zip(frames(t),frames(f))):
        x=x.astype(np.int32); z=z.astype(np.int32); e=x-z; my=float(np.mean(e[:L].astype(np.float32)**2)); mc=float(np.mean(e[L:].astype(np.float32)**2))
        y+=my; c+=mc; n+=1
        held = i+12<len(p) and all(q[0]<200 for q in p[i+1:i+12]) or p[i][0]<200
        if held: hy+=my; hn+=1
        if pt is not None and p[i][0]>=200:
            same=(x[:L]==pt[:L])
            if (~same).sum()>2000: mv.append(float(np.mean((x[:L]-z[:L])[~same].astype(np.float32)**2)))
            if same.mean()>.3: (pulse if p[i][1] else other).append(float(np.mean((z[:L]-pf[:L])[same].astype(np.float32)**2)))
        if p[i][1]: moved[:]=False
        if pt is not None:
            same=x[:L]==pt[:L]; age=np.where(same,age+1,0); moved|=~same if not p[i][1] else False
            at=moved&(age>=14); rs+=float(np.sum(e[:L][at].astype(np.float32)**2)); rn+=int(at.sum())
        pt,pf=x,z
    db=lambda m:10*np.log10(1023**2/max(m,1e-9))
    return s,arm,sum(q[0] for q in p),db(y/n),db(c/n),db(hy/hn) if hn else 0,hn,np.sqrt(np.mean(pulse)) if pulse else 0,np.sqrt(np.mean(other)) if other else 0,db(np.mean(mv)) if mv else 0,db(rs/rn) if rn else 0,100*rn/(L*n)
jobs=sorted((os.path.basename(f).rsplit('.',2)[0],os.path.basename(f).rsplit('.',2)[1]) for f in glob.glob(D+'/*.mp4'))
jobs=[j for j in jobs if j[1]!='truth' and os.path.exists(f'{D}/{j[0]}.truth.mp4')]
with ProcessPoolExecutor(int(os.environ.get('J','6'))) as ex: R=list(ex.map(one,jobs))
base={r[0]:r[2] for r in R if r[1]=='base'}
print('film | arm | bytes | luma dB | chroma dB | held dB (frames) | key pulse | other change | what moves, dB | came to rest, dB (share of all pixels)')
for r in R: print(f'{r[0][:28]} | {r[1]} | {r[2]/base[r[0]]:.3f} | {r[3]:.2f} | {r[4]:.2f} | {r[5]:.2f} ({r[6]}) | {r[7]:.2f} | {r[8]:.2f} | {r[9]:.2f} | {r[10]:.2f} ({r[11]:.1f}%)')
for arm in sorted({r[1] for r in R}):
    q=[r for r in R if r[1]==arm]; g=lambda i,z=False: np.mean([r[i] for r in q if r[i] or not z] or [0])
    print(f"ALL | {arm} | {np.exp(np.mean([np.log(r[2]/base[r[0]]) for r in q])):.3f} (sum {sum(r[2] for r in q)/sum(base[r[0]] for r in q):.3f}) | {g(3):.2f} | {g(4):.2f} | {g(5,1):.2f} | {g(7,1):.3f} | {g(8,1):.3f} | {g(9,1):.2f} | {g(10,1):.2f}")
print('ended')
