# sum.py: what each form adds to four places, in microseconds, from the timed rows in ../results: the median of the turns. The
# forms by contrast are taken from the last turn alone (their passes changed between), at the clock of the row's four places.
import os
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../results/")
import json,statistics as S,collections
D=collections.defaultdict(list); C=collections.defaultdict(list)
for f,h in ((R+"rows-l4.1.json","l4"),(R+"rows-l4.2.json","l4"),(R+"rows-l4.3.json","l4"),(R+"rows-spot.json","spot")):
    rows=[]
    for l in open(f):
        try: r=json.loads(l)
        except Exception: continue
        if "form" in r: rows.append(r)
        else:
            four=next(x for x in rows if x["form"]=="4"); u=four["us"]; base=u["all"][0]; rf=u["raster"][0]+u["find"][0]
            k=(four["file"].split("/")[-1],four["width"],h); C[k].append((r["clock_mhz"][1],r["power_w"]))
            D[k+("4",)].append(base)
            for x in rows:
                v=x["us"]; n=x["form"]
                if n=="4": continue
                if n.startswith(("4+seen","4+few","4+after")):
                    if n.startswith(("4+seen","4+few")) and "l4.3" not in f: continue
                    e=v["all"][0]*rf/(v["raster"][0]+v["find"][0])-base
                else: e=v["all"][0]-base
                D[k+(n,)].append(e)
            rows=[]
F=["4","8","16","4+join:6-24","4+seen:8","4+seen:16","4+few:8","4+few:16","4+few:32","4+after:16"]
print("".ljust(30),*(x.rjust(11) for x in F))
for k in sorted(C):
    print(" ".join(map(str,k)).ljust(30),*((f"{S.median(D[k+(n,)]):.0f}" if D[k+(n,)] else "-").rjust(11) for n in F),"|",[c[0] for c in C[k]])
