"""read-books.py DIR ARM...: what the daemon held by kind over time, and the slots of the frames, from PLD_MEMLOG."""
import sys, re, glob
from collections import defaultdict, Counter
D=sys.argv[1]; M=2**20
for arm in sys.argv[2:]:
    fs=[f for f in glob.glob(f"{D}/{arm}/mem.*") if " record " in open(f,errors="replace").read()]
    for f in fs:
        live=defaultdict(int); kindof={}; rows=[]; recs=[]
        last=t0=None; phase=0; marks=[]; peak={}
        def snap(tag): marks.append((tag,dict(live)))
        for l in open(f,errors="replace"):
            if l.startswith("  slot"): recs[-1][2].append(l.split(None,1)[1].rstrip()); continue
            ns,w,r=l.rstrip("\n").split(" ",2); ns=int(ns)
            if t0 is None: t0=ns
            if last and ns-last>2.5e9: snap(f"rest at {(last-t0)/1e9:.1f}s"); phase+=1
            last=ns
            if w in("own","queue","growth","thing","staging"):
                p=r.split(); b=int(p[1]); k=f"{w} {p[0]}"
                kindof[p[3]]=(k,b); live[k]+=b; live["all"]+=b
                if live["all"]>peak.get(phase,(0,))[0]: peak[phase]=(live["all"],dict(live),(ns-t0)/1e9)
            elif w=="free":
                i=r.split()[3]
                if i in kindof: k,b=kindof.pop(i); live[k]-=b; live["all"]-=b
            elif w=="admit": rows.append((phase,(ns-t0)/1e9,r))
            elif w=="record": recs.append((phase,r,[]))
        snap("end")
        print(f"\n=== {arm}")
        show=lambda d:", ".join(f"{k} {v/M:.0f}" for k,v in sorted(d.items(),key=lambda x:-x[1]) if v>=M)
        for p,(b,d,t) in peak.items(): print(f" phase {p} most at {t:.1f}s MiB: {show(d)}")
        for tag,d in marks: print(f" {tag}: {show(d)}")
        for ph in sorted({x[0] for x in rows}):
            r=[x for x in rows if x[0]==ph]; c=[x for x in r if x[2].startswith("commit")]
            used=[int(re.search(r"used (\d+)",x[2]).group(1)) for x in c]
            print(f" phase {ph}: {len(c)} admitted, others {Counter(x[2].split()[0] for x in r if not x[2].startswith('commit'))}; used before admission most {max(used or [0])}")
            for x in c[:4]+c[-2:]: print("   ",round(x[1],2),x[2][:200])
