"""sums.py COUNTS_DIR READ.json: form A film by film, from the counts of the form that holds still (511-FILM, 512-FILM), and prices.
Three prices: today's kernels; what is measured or agreed for the 53rd; and the same with things that change shape found too."""
import json,sys,os
F=["down_landscape","lens_aperture","before_play","after_rain","saddle","hub_gear","reading_room","container_port"]
T={"lamps":[2.5,2.6,8.9,3.8,1.1,9.1,13.7,4.7],"sky":[3.6,4.0,6.3,10.2,3.0,7.5,0,4.2],"sky's views":[.2,.4,1.3,.7,.2,.3,0,.9],"rays":[1.1,.3,1.6,.9,.5,.9,.6,.7],
"materials":[3.2,.6,1.6,2.5,3.0,0,1.4,2.7],"shading":[1.1,1.5,2.0,1.4,.9,3.1,1.9,1.4],"surfaces":[2.9,1.2,1.6,1.8,1.1,1.9,2.0,1.1],"blur":[.9,2.7,1.8,1.7,1.4,5.2,2.6,.9],
"2D":[0,.2,0,0,2.3,3.4,0,0],"effects":[.3,0,.4,.2,.2,0,1.2,.3],"rest":[.2,.3,.2,.4,.4,.4,.4,.4]}
LAMPS=None
def count(path,sky):
    n=0;S=0;L=[0]*4;P=[0]*10;U=0;fr=0
    for l in open(path):
        try:r=json.loads(l)
        except Exception:continue
        if "f" not in r or not r["taken"]:continue
        n+=1
        for x in r["taken"]:
            S+=sum(x[:5]);fr+=x[0];U+=x[22]
            for k in range(4):L[k]+=x[1+k]
            for k in range(10):P[k]+=x[12+k]
    s=[v/S for v in L];unseen=U/S
    asked=[P[9]/S] if sky else [v/S for v in P[:9] if v/S>unseen+1e-4] or [P[0]/S]   # a lamp that nothing asks beyond what no key shows isn't there, or rests
    f=sum(asked)/len(asked)
    u8=1-s[0];u4=1-s[0]-s[1]
    return {"frames":n,"fresh":f,"unseen":unseen,"whole":fr/S,"u8":u8,"u4":u4}
if __name__=="__main__":
    d=sys.argv[1];read=json.load(open(sys.argv[2])) if len(sys.argv)>2 else {}
    rows={}
    for i,f in enumerate(F):
        c={}
        for p,k in ((511,"lamps"),(512,"sky")):
            try:c[k]=count(f"{d}/{p}-{f}.jsonl",p==512)
            except (FileNotFoundError,ZeroDivisionError):c[k]=None
        if not c["lamps"]:continue
        same=sum(v[i] for k,v in T.items() if k not in("lamps","sky"))
        out=[sum(v[i] for v in T.values())]
        for price,fixed,seen in (({"lamps":2.0,"sky":2.9},{"lamps":.15,"sky":.24},False),({"lamps":1.3,"sky":1.5},{"lamps":.02,"sky":.03},False),({"lamps":1.3,"sky":1.5},{"lamps":.02,"sky":.03},True)):
            fresh=keys=0
            for k in("lamps","sky"):
                if not c[k] or not T[k][i]:continue
                q=c[k];w=T[k][i];a=max(q["fresh"]-(q["unseen"] if seen else 0),0);u8=max(q["u8"]-(q["unseen"] if seen else 0),0);u4=max(q["u4"]-(q["unseen"] if seen else 0),0)
                fresh+=w*min(fixed[k]+price[k]*a,1)
                keys+=w*.88*1.25*(1+price[k]*(u8+2*u4))/16   # one view of today's two, with the margin
            keys+=.25*(T["surfaces"][i]*.68+.5)   # four views of a key's instant in 16 frames
            out+=[fresh,keys,read.get(f,{}).get("slow" if price["sky"]>2 else "fast",1.2 if price["sky"]>2 else .4),same]
        rows[f]=(out,c)
    for f,(o,c) in rows.items():
        g=lambda k:"-" if not c[k] else f"{100*c[k]['fresh']:.1f} (no key {100*c[k]['unseen']:.1f}) 8: {100*c[k]['u8']:.0f} 4: {100*c[k]['u4']:.0f}"
        print(f"{f:15s} today {o[0]:5.1f} | lamps {g('lamps')} sky {g('sky')}")
        for n,j in (("today's kernels",1),("the 53rd's",5),("and changing shapes",9)):print(f"    {n:20s} fresh {o[j]:.2f} keys {o[j+1]:.2f} read {o[j+2]:.2f} light in all {sum(o[j:j+3]):.2f} | all else {o[j+3]:.1f} | frame {sum(o[j:j+4]):.1f}")
    if len(rows)==8:
        m=[sum(r[0][k] for r in rows.values())/8 for k in range(13)];print("mean",[round(v,2) for v in m])
