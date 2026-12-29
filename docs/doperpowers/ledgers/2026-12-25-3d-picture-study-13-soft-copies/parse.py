# parse.py LOG [TOP] [WORD]: ms a frame by pass, the median over the frames past the sixth of the last runs whose passes have WORD in a name
import sys,collections,statistics,re
W=sys.argv[3] if len(sys.argv)>3 else "crowd"
runs=[]; last=1<<30; cur=None
for l in open(sys.argv[1],errors="replace"):
    w=l.rstrip("\n").split(" ",3)
    if w[0]!="PASS" or w[2]=="none": continue
    p=int(w[1])
    if p<last and last-p>8: cur=collections.defaultdict(lambda: collections.defaultdict(float)); runs.append(cur)
    last=p; cur[p][re.sub(r"#\d+","",w[3])]+=int(w[2])/1e6
its=[r for r in runs if any(W in n for f in r.values() for n in f)]
use=its[len(its)//3:]
fr=[f for r in use for k,f in r.items() if k>=6]; names={n for x in fr for n in x}
t={n:statistics.median(x.get(n,0) for x in fr) for n in names}; tot=[sum(x.values()) for x in fr]
print("%d runs, %d with %s, %d frames; a frame's passes %.2f ms (from %.2f to %.2f)"%(len(runs),len(its),W,len(fr),statistics.median(tot),sorted(tot)[len(tot)//20],sorted(tot)[-len(tot)//20]))
c=sum(v for n,v in t.items() if "crowd" in n); print("  %6.2f  all of crowd"%c)
for n,v in sorted(t.items(),key=lambda x:-x[1])[:int(sys.argv[2]) if len(sys.argv)>2 else 25]: print("  %6.2f  %s"%(v,n[:120]))
