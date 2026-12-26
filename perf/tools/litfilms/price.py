# what a pass costs whatever is asked (none), whole (all), a tile in eight, a pixel in eight
import json,re,collections,glob,os
G=[("lamps",r"lamp_shares"),("sky",r"sky_light|sky_now"),("materials",r"engine\.materials"),("shading",r"lit3d"),("trial",r"study")]
films=sorted({os.path.basename(p)[4:-6] for p in glob.glob("t5/all-*.jsonl")})
def rows(p):
    o={}
    for l in open(p):
        try: r=json.loads(l)
        except Exception: continue
        if "f" in r: 
            c=collections.Counter()
            for k,v in r["p"].items(): c[re.sub(r"#\d+","",k)]+=v/1e3
            o[r["f"]]=c
    return o
T={a:collections.Counter() for a in("all","none","tiles","pixels")}; per={}
for f in films:
    try: R={a:rows(f"t5/{a}-{f}.jsonl") for a in T}
    except FileNotFoundError: continue
    c=set.intersection(*[set(R[a]) for a in T])
    if not c: continue
    per[f]={a:collections.Counter() for a in T}
    for a in T:
        for k in c:
            for n,v in R[a][k].items(): per[f][a][n]+=v/len(c)
for f in per:
    for a in T:
        for n,v in per[f][a].items(): T[a][n]+=v/len(per)
print(len(per),"films")
show=lambda n,x:print(f"{n:52s} {x['all']:6.2f} {x['none']:6.2f} {x['tiles']:6.2f} {x['pixels']:6.2f}  | fixed {100*x['none']/x['all']:4.0f}%  a fresh one costs, x a whole view's: in tiles {(x['tiles']-x['none'])*8/(x['all']-x['none']) if x['all']-x['none']>.02 else float('nan'):5.2f}, alone {(x['pixels']-x['none'])*8/(x['all']-x['none']) if x['all']-x['none']>.02 else float('nan'):5.2f}")
print(f"{'ms a frame, mean of films':52s} {'all':>6s} {'none':>6s} {'tiles':>6s} {'pixels':>6s}")
for g,p in G:
    x={a:sum(v for n,v in T[a].items() if re.search(p,n)) for a in T}
    if x['all']>0: show("== "+g,x)
    for n in sorted((n for n in T['all']|T['none'] if re.search(p,n)),key=lambda n:-T['all'][n]):
        if T['all'][n]>.05: show(n,{a:T[a][n] for a in T})
for f in per:
    for g,p in G[:4]:
        x={a:sum(v for n,v in per[f][a].items() if re.search(p,n)) for a in T}
        if x['all']>.1: show(f"{f} {g}",x)
