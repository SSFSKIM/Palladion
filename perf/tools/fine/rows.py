"""Cross the probe's counters with study 18's original GPU times, by frame.

python3 rows.py CONTROL-1920x1080 RESULT [--detail]
Times are allocations, not GPU measurements of the classes. A category
with no work to charge on a given frame stays in the fixed column.
"""
from collections import Counter, defaultdict
from pathlib import Path
import csv
import json
import re
import sys

films = "down_landscape lens_aperture before_play after_rain saddle hub_gear reading_room container_port".split()
names = "dim open shut flat plane cell spread hard fixed".split()
# Rows in read.h. 'sky' is the present view, 'now' the mover correction,
# 'key' the independent view. First and second count all the actual directions
# left after early stopping. Transparency lookups can accompany a direction.
parts = {
    "first": 0, "extra": 1, "own": 2, "second": 3,
    "down": 5, "across": 6, "take": 8,
    "sky.ask": 10, "sky.own": 11, "now.ask": 12, "now.own": 13,
    "key.ask": 14, "key.own": 15, "sky.down": 16, "sky.across": 17,
    "sky.missing": 18, "sky.left": 19, "sky.knots": 38, "sky.knots left": 39,
    "now.down": 40, "now.across": 41, "sky.apart": 9,
}
rays = tuple(range(4)) + tuple(range(10,16))


def group(n):
    kind, _, rest = n.partition("#")
    p = re.sub("@.*", "",rest.partition(".")[2]).partition(".")[2]
    if kind.startswith("engine.lamp"):
        if kind.endswith("from_first"):
            return "take" if p == "from_first" else "second"
        if p.startswith("own"):
            return "own"
        if p.startswith("rest") or p == "through":
            return "extra"
        if p == "alone":
            return "down"
        return p
    if kind in ("engine.sky_light", "engine.sky_now", "engine.key_light"):
        k = {"engine.sky_light":"sky", "engine.sky_now":"now", "engine.key_light":"key"}[kind]
        return k + "." + ("down" if p == "alone" else p)
    if kind.startswith(("engine.many_lamps","engine.placed_light")):
        raise ValueError(n)


def get(times, counts, film, omit=None):
    frames = defaultdict(dict)
    things = defaultdict(dict)
    path = counts / (film+".txt")
    has = path.is_file()
    for line in path.read_text().splitlines() if has else ():
        f, row, *vals = line.split()
        if row == "d":
            things[int(vals[0])][int(f)] = list(map(int,vals[1:]))
        else:
            assert len(vals) == len(names)
            frames[int(f)][int(row)] = list(map(int,vals))
    time = [r for r in map(json.loads, (times/(film+".jsonl")).read_text().splitlines()) if not r.get("replay")]
    expected = {start+k for start in [60,780,1140,1500,2220] for k in range(4,8)}
    working = {r["f"] for r in time if any(group(n) for n in r["p"])}
    for f in expected - working:
        frames.setdefault(f,{})
    assert not has or set(frames)==expected, (film,expected-set(frames),len(time))
    if omit is not None and has:
        for k in range(4,8):
            del frames[omit+k]
    # For the unsampled starts use the mean distribution in that pass on
    # the five sampled spans. Keep the original 568 absolute frame costs.
    averages = defaultdict(lambda: [0]*len(names))
    for s in frames.values():
        for j,a in s.items():
            for i,n in enumerate(a):
                averages[j][i] += n / len(frames)
    assert expected <= {r["f"] for r in time}
    # Same draw index over each four-frame run of the recording. A candidate,
    # not a proof; a turn can expose an unobserved back or an intervening caster.
    same, total, votes, possible = 0,0,0,0
    for at in things.values():
        for f in sorted(at):
            if f % 4: continue
            run = [at.get(f+k, (0,0,0)) for k in range(4)]
            total += 1
            votes += sum(x[0] for x in run)
            if min(x[0] for x in run) and (not max(x[1] for x in run) or not max(x[2] for x in run)):
                same += 1
                possible += sum(x[0] for x in run)
    # Two places we know from the input that nothing moving can come
    # between lamp and receiver: fixed sun over fixed casters in the rain;
    # at 1 and 13 seconds the fixed lens rig is at rest. Only what the
    # script proves about occluders, not about the hidden side of a draw.
    static = {"after_rain": expected, "lens_aperture": {64,784}}.get(film,set())
    cases = binary = seen = held = 0
    for at in things.values():
        for f in sorted(static):
            if f%4 or f not in at: continue
            run = [at.get(f+k,(0,0,0)) for k in range(4)]
            cases += 1
            seen += sum(x[0] for x in run)
            if min(x[0] for x in run) and (not max(x[1] for x in run) or not max(x[2] for x in run)):
                binary += 1
                held += sum(x[0] for x in run)
    result = Counter()
    for r in time:
        s = frames.get(r["f"], averages)
        if r["f"] in frames:
            for j,v in s.items():
                for i,n in enumerate(v): result[j,i] += 16 * n / len(frames)
        for n,us in r["p"].items():
            k = group(n)
            if not k: continue
            x = s.get(parts.get(k), averages.get(parts.get(k), ()))
            t = us / 1000 / len(time)
            if not has and parts.get(k) not in (None,14,15):
                # Explicitly unobserved. This bin is used only by the
                # interval calculation below. No made-up counts.
                result[k,9] += t
            elif sum(x):
                for i,y in enumerate(x): result[k,i] += t*y/sum(x)
            else:
                result[k,8] += t
    result["missing"] = int(not has)
    result["draw"] = same / max(1,total)
    result["visits"] = possible / max(1,votes)
    result["static"] = cases
    result["binary"] = binary
    result["held"] = held/max(1,seen)
    result["frames"] = len(time)
    return result


def passes(c):
    return sorted({k[0] for k in c if isinstance(k,tuple) and isinstance(k[0],str)})


def series(c,keys):
    return [sum(c[k,i] for k in keys) for i in range(9)]


def bound(c, rate, *, mode="all", penalty=True, scattered=False):
    # Leave key work alone. Filters, joins and lists in wholly uniform
    # tiles vanish; dim lamps send no rays. Do not charge the 1.8/3.0
    # multiplier to the untouched fine path: also optimistic. Floor fixed
    # work at 1.2 ms across the set, not per film. No cost for classification.
    cost = 0
    for k in passes(c):
        sky = "." in k
        filt = k not in ("first","extra","own","second","sky.ask","sky.own","now.ask","now.own")
        before = cost
        group_work = series(c,[k])
        for i,t in enumerate(group_work):
            if i>=7 or (i==6 and mode=="no spread") or (i==5 and mode=="no cells"):
                cost += t * ((3. if sky else 1.8) if scattered and i==7 else 1.)
            elif i==0 or (filt and i<=3) or (mode=="free binary" and i<=2):
                continue
            else:
                m = (3. if sky else 1.8) if penalty else 1.
                cost += t * min(1.,m / (4 if i==5 and mode=="cell4" else rate))
        if scattered: cost = min(cost,before + sum(group_work))
    return cost


def show(f,c,detail):
    ps = passes(c)
    lamp = [k for k in ps if "." not in k]
    sky = [k for k in ps if "." in k]
    def row(keys, scale=1, percent=False):
        u = series(c,keys)
        if percent: return " ".join("%4.1f"%(100*t/max(1,sum(u))) for t in u)
        return " ".join("%5.2f"%(t/scale) for t in [sum(u),*u])
    print("\n",f,c["frames"],"frames. Classes:",*names)
    print("lamp %",row([4],percent=True),"sky %",row([9],percent=True))
    print("all fast / some fast among shaded %",*(round(100*sum(series(c,[j]))/max(1,sum(series(c,[42]))),2) for j in [44,43]))
    print("four frames % draws / surfaces",round(c["draw"]*100,2),round(c["visits"]*100,2))
    if c["static"]: print("fixed casters", c["binary"],c["static"],"held weight",c["held"])
    for title,keys in [("L",lamp),("S",sky)]:
        print(title,"ms",row(keys))
        print(title,"Mrays",row(rays[:4] if title=="L" else rays[4:],1e6))
    print("price current, 4, 16, no blur, cells 4, binary free, no penalty, delete all easy",
          *(round(x,3) for x in [sum(series(c,ps)),bound(c,4),bound(c,16),
             bound(c,16,mode="no spread"),bound(c,16,mode="cell4"),bound(c,16, mode="free binary"),
             bound(c,16,penalty=False),sum(series(c,ps)[7:])]))
    if detail:
        for k in ps:
            print("%16s"%k,row([k]),row([parts[k]],1e6) if parts.get(k) in rays else "")
        for i in range(8):
            if sum(series(c,[20+i])):
                print("lamp",i,row([20+i],percent=True),row([30+i],1e6))
        print("visits 0..49",*(f"{j}:{sum(series(c,[j])):.0f}" for j in range(50) if sum(series(c,[j]))))



def middle(c,rate,reserve,proof=.5):
    # Model, not a measured price. Keep one fixed dispatch and mask the
    # misses. The screen fraction proxies for filters and sky only.
    easy = sum(series(c,[4])[:7])
    simple = sum(series(c,[57,58])[:7])/max(1,easy)
    earned = 0.
    for k in passes(c):
        # Classify by actual affected directions for each lamp pass.
        q = parts.get(k,-1)
        for i,t in enumerate(series(c,[k])[:7]):
            fraction = min(1., c[59+q,i]/max(1,c[q,i])) if q in range(4) else simple
            if not fraction: continue
            small = Counter({(k,i):t})
            earned += (t-bound(small,rate,mode="cell4"))*fraction*proof
    def price(*keys): return sum(series(c,keys))
    # Added 32-byte surface word and tests for a whole view (1080p
    # projection); reuse a lamp list walk and one additional sky knot
    # lookup, then reconstruct in shading for about half a transfer.
    find = .05+price("need","edges","sky.knots")
    rebuild = .5*price("take","sky.apart")
    total = price(*passes(c))
    return total-earned*(1.-reserve)+find+rebuild,find,rebuild


def detail(c):
    def percent(j):
        return 100*c[j,7]/max(1,c[4,7])
    def by_ray(j):
        return 100*c[j,7]/max(1,sum(c[k,7] for k in range(4)))
    return " ".join(f"{percent(j):.1f}/{by_ray(j+1):.1f}" for j in (49,51,53,55))


def evidence(table):
    out = csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(["film","pass","units","total",*names])
    for f,c in table.items():
        def row(name,unit,keys):
            a = series(c,keys)
            out.writerow([f,name,unit,*[f"{v:.5f}" for v in [sum(a),*a]]])
        if c["missing"]:
            for k in passes(c):
                total = sum(series(c,[k]))+c[k,9]
                out.writerow([f,k,"ms",f"{total:.5f}",*([""]*9)])
            continue
        for k in passes(c):
            row(k,"ms",[k])
            if parts.get(k) in rays: row(k,"rays",[parts[k]])
        for i in range(8):
            if sum(series(c,[20+i])):
                row("lamp"+str(i),"tiles",[20+i])
                row("lamp"+str(i),"rays",[30+i])
        for label,j in [("mixed",49),("partial light",51),("small light",53),("glossy bend",55)]:
            row(label,"tiles",[j])
            row(label,"rays",[j+1])
        for k in range(4):
            row(list(parts)[k]+" single complete","rays",[59+k])
        for title,j in [("lamps",4),("sky",9),("lit",42),("all fast",44),("some fast",43)]:
            row(title,"tiles",[j])


def bounds(table):
    # Never borrow one film's class frequencies to price another. For
    # uncounted films allow every variable pass to vanish, all the way
    # to unchanged. Fixed work includes key views and untargeted passes.
    total = sum(sum(series(c,passes(c)))+sum(c[k,9] for k in passes(c)) for c in table.values())
    fixed = sum(series(c,passes(c))[-1] for c in table.values())
    reserve = max(0.,(1.2*len(table)-fixed)/(total-fixed))
    print("fixed", fixed/len(table), "reserve",reserve)
    lines = {}
    for f,c in table.items():
        ps = passes(c)
        unknown = sum(c[k,9] for k in ps)
        base = sum(series(c,ps))+unknown
        def adjust(v): return v + (base-v)*reserve
        def est(rate,split=False):
            v = bound(c,rate,scattered=split)
            return [adjust(v),adjust(v+unknown)]
        def mid(rate,proof=.5):
            t,find,rebuild=middle(c,rate,reserve,proof)
            # Reconstruct the cost anchors, not the unknown tile shares.
            find += sum(c[k,9] for k in ("need","edges","sky.knots"))
            rebuild += .5*sum(c[k,9] for k in ("take","sky.apart"))
            if unknown:
                return [base-unknown*(1-reserve)*proof+find+rebuild,base+find+rebuild]
            return [t,t]
        def vals():
            return [base,*est(4,True),*est(16,True),*est(4),*est(16),*mid(4),*mid(16),
                    *mid(16,.25),*mid(16,.75),adjust(sum(series(c,ps)[7:])),
                    *middle(c,16,reserve)[1:]]
        lines[f]=vals()
        if unknown:
            lines[f][-2]+=c["sky.knots",9]
            lines[f][-1]+=.5*(c["take",9]+c["sky.apart",9])
    print("film base q-lo/hi s-lo/hi dense-q dense-s mid-q mid-s mid25 mid75 free find rebuild")
    def display(f,v): print(f," ".join(f"{q:.3f}" for q in v))
    for f,v in lines.items(): display(f,v)
    for label,sub in [("ALL",films),("EX ROOM",[f for f in films if f!="reading_room"]),
                      ("COUNTED",[f for f in films if not table[f]["missing"]])]:
        display(label,[sum(col)/len(sub) for col in zip(*(lines[f] for f in sub))])


if __name__ == "__main__":
    def read(omit=None):
        return {f:get(Path(sys.argv[1]),Path(sys.argv[2]),f,omit) for f in films}
    table = read()
    if "--csv" in sys.argv:
        evidence(table)
    elif "--leave" in sys.argv:
        for start in (60,780,1140,1500,2220):
            print("omit",start)
            bounds(read(start))
    else:
        bounds(table)
        for f,c in table.items():
            if c["missing"]: continue
            print("kinds",f,detail(c))
            show(f,c,"--detail" in sys.argv)
