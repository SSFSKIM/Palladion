"""sums3.py COUNTS_DIR: form A by places and by the tiles they lie in; ms a frame. A tile of 8 x 8 with m fresh places costs the lamps 8.7 + 1.16 m
places of a whole view (3d-light's list kernels: 1.14 and 1.46 a place in full tiles, 1.7 and 2.8 with one in eight). The sky has no such
measurement yet: `low` takes the same shape at its aim of 1.5 a place, `high` asks its tiles whole."""
import sys,json;sys.path.insert(0,__file__.rsplit("/",1)[0]);import sums as S,sums2 as P
def shares(path,sky):
    q=S.count(path,sky);t=a=0
    for l in open(path):
        try:r=json.loads(l)
        except Exception:continue
        if "f" in r:
            for x in r["taken"]:t+=x[10];a+=x[11]
    any_place=q["whole"];tiles=max(t/a-q["unseen"],0)*(1 if sky else .85)   # one lamp's of all lamps' tiles: .85 by the lists
    q.update(m=max(q["fresh"]-q["unseen"],0),t=tiles,rim=max(tiles-max(any_place-q["unseen"],0),0));return q
def cost(k,m,t,high):
    if k=="lamps":return 1.16*m+.136*t
    return 1.5*t if high else 1.34*m+.157*t
out=[]
for i,f in enumerate(S.F):
    c={}
    for p,k in((511,"lamps"),(512,"sky")):
        try:c[k]=shares(f"{sys.argv[1]}/{p}-{f}.jsonl",p==512)
        except(FileNotFoundError,ZeroDivisionError):pass
    r=[]
    for high,half in((0,0),(1,0),(0,1),(1,1)):
        fresh=keys=0
        for j,k in enumerate(("lamps","sky")):
            if k not in c or not S.T[k][i]:continue
            q=c[k];w=S.T[k][i];fx={"lamps":.02,"sky":.03}[k]
            e=P.EVEN.get(f,(.47,.49))[j] if half else 0
            fresh+=w*min(fx+cost(k,q["m"]*(1-.75*e),q["t"],high)*(1-.75*e if k=="sky" and high else 1),1)
            u8,u4=[max(q[n]-q["unseen"],0) for n in("u8","u4")]
            un=P.UNEVEN.get(f,.20);places=.25+.75*un if half else 1
            keys+=w*.88*1.25*places*(1+min(cost(k,u8,min(u8+q["rim"],1),high),1.2)+2*min(cost(k,u4,min(u4+q["rim"],1),high),1.2))/16
        keys+=.25*(S.T["surfaces"][i]*.68+.5)
        r.append((fresh,keys,P.READ[f],fresh+keys+P.READ[f]))
    today=S.T["lamps"][i]+S.T["sky"][i];same=sum(v[i] for k,v in S.T.items() if k not in("lamps","sky"));out.append((today,same,r))
    a=lambda x:f"{x[3]:.1f} ({x[0]:.1f} {x[1]:.1f} {x[2]:.1f})"
    print(f"{f:15s} today {today:5.1f} | A low {a(r[0])} high {a(r[1])} | 2x2 and half keys low {r[2][3]:.1f} high {r[3][3]:.1f} | frame {today+same:.1f} -> {same+r[0][3]:.1f} to {same+r[1][3]:.1f}, {same+r[2][3]:.1f} to {same+r[3][3]:.1f}")
m=lambda g:sum(map(g,out))/8
print("mean today %.1f"%m(lambda r:r[0]),*["%s %.2f (%.2f %.2f %.2f)"%(("low","high","low+","high+")[k],m(lambda r:r[2][k][3]),m(lambda r:r[2][k][0]),m(lambda r:r[2][k][1]),m(lambda r:r[2][k][2])) for k in range(4)],"else %.2f"%m(lambda r:r[1]))
