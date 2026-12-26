"""sums2.py: the whole of form A, by the counts and the prices that are measured, step by step; ms a frame, mean of the films' whole counts."""
import sys;sys.path.insert(0,__file__.rsplit("/",1)[0]);import sums as S
D=sys.argv[1] if __name__=="__main__" else None
READ={"down_landscape":.49,"lens_aperture":.44,"before_play":.71,"after_rain":.93,"saddle":.52,"hub_gear":1.09,"reading_room":1.03,"container_port":.74}
# of the fresh places, how many every second one answers, by film: lamps, sky (measured in four of them; the mean of these elsewhere)
EVEN={"hub_gear":(.68,.58),"before_play":(.61,.53),"container_port":(.36,.36),"reading_room":(.22,0)}
# of a view, how much is uneven in a key at half size
UNEVEN={"container_port":.23,"after_rain":.18}
rows=[]
def main():
    for i,f in enumerate(S.F):
        c={}
        for p,k in((511,"lamps"),(512,"sky")):
            try:c[k]=S.count(f"{D}/{p}-{f}.jsonl",p==512)
            except(FileNotFoundError,ZeroDivisionError):c[k]=None
        out=[]
        for half,coarse in((0,0),(0,1),(1,1)):
            fresh=keys=0
            for j,k in enumerate(("lamps","sky")):
                if not c[k] or not S.T[k][i]:continue
                q=c[k];w=S.T[k][i];pr={"lamps":1.3,"sky":1.5}[k];fx={"lamps":.02,"sky":.03}[k]
                a,u8,u4=[max(q[n]-q["unseen"],0) for n in("fresh","u8","u4")]
                e=EVEN.get(f,(.47,.49))[j]*coarse
                fresh+=w*min(fx+pr*a*(1-.75*e),1)
                un=UNEVEN.get(f,.20)
                places=(.25+.75*un) if half else 1
                keys+=w*.88*1.25*places*(1+pr*(u8+2*u4))/16
            keys+=.25*(S.T["surfaces"][i]*.68+.5)
            out.append((fresh,keys,READ[f],fresh+keys+READ[f]))
        today=S.T["lamps"][i]+S.T["sky"][i];same=sum(v[i] for k,v in S.T.items() if k not in("lamps","sky"))
        rows.append((today,same,out))
        print(f"{f:15s} light today {today:5.1f} | A {out[0][3]:.1f} ({out[0][0]:.1f} {out[0][1]:.1f} {out[0][2]:.1f}) | fresh at 2x2 {out[1][3]:.1f} ({out[1][0]:.1f}) | keys at half {out[2][3]:.1f} ({out[2][0]:.1f} {out[2][1]:.1f}) | frame {same+out[0][3]:.1f} {same+out[2][3]:.1f}")
    m=lambda g:sum(g(r) for r in rows)/len(rows)
    print("mean",f"light today {m(lambda r:r[0]):.1f}",*[f"{m(lambda r:r[2][k][3]):.2f} ({m(lambda r:r[2][k][0]):.2f} {m(lambda r:r[2][k][1]):.2f} {m(lambda r:r[2][k][2]):.2f})" for k in range(3)],f"else {m(lambda r:r[1]):.2f}")
if __name__=="__main__":main()
