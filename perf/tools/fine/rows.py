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
    for line in (counts / (film+".txt")).read_text().splitlines():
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
    assert set(frames)==expected, (film,expected-set(frames),len(time))
    if omit is not None:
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
            if sum(x):
                for i,y in enumerate(x): result[k,i] += t*y/sum(x)
            else:
                result[k,8] += t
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



def tables(table):
    print("weights: equal frames within a film; equal films between them")
    avg = Counter()
    for f in table: avg.update(table[f])
    avg = Counter({k:v/len(table) for k,v in avg.items()})
    total = sum(series(avg,passes(avg)))
    fixed = series(avg,passes(avg))[-1]
    floor = max(0., (1.2-fixed)/(total-fixed))
    print(f"common reserve: {floor:.5f} of each charged pass; {fixed:.4f} already fixed")
    print("film L% S% fast% base q s sCells4 sNoSpread sFreeBinary delete rawDelete qScattered sScattered rays/rest")
    def summarize(f,c):
        ps = passes(c)
        def pc(k):
            a = series(c,[k])
            return [100*x/max(sum(a),1) for x in a]
        def co(k):
            a = pc(k)
            return sum(a[:5])
        def hours(keys): return sum(series(c,keys))
        def adjust(b): return b + (hours(ps)-b)*floor
        hard = sum(series(c,ps)[7:])
        ray = [k for k in ps if parts.get(k) in rays]
        prices = [adjust(bound(c,4)), adjust(bound(c,16)), adjust(bound(c,16,mode="cell4")),
                  adjust(bound(c,16,mode="no spread")), adjust(bound(c,16,mode="free binary")),
                  adjust(hard), hard, adjust(bound(c,4,scattered=True)),adjust(bound(c,16,scattered=True))]
        def form(seq): return " ".join(f"{x:5.2f}" for x in seq)
        print(f"{f:16} {co(4):5.1f} {co(9):5.1f} {100*hours([44])/max(1,hours([42])):5.1f}",
              form([hours(ps),*prices]), "ray pass / non",form([hours(ray),hours(ps)-hours(ray)]))
    for f,c in table.items(): summarize(f,c)
    summarize("ALL",avg)
    if "reading_room" in table:
        ex = Counter()
        for f,c in table.items():
            if f!="reading_room": ex.update(c)
        summarize("EX ROOM",Counter({k:v/(len(table)-1) for k,v in ex.items()}))

def evidence(table):
    out = csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(["film","pass","units","total",*names])
    for f,c in table.items():
        def row(name,unit,keys):
            a = series(c,keys)
            out.writerow([f,name,unit,*[f"{v:.5f}" for v in [sum(a),*a]]])
        for k in passes(c):
            row(k,"ms",[k])
            if parts.get(k) in rays: row(k,"rays",[parts[k]])
        for i in range(8):
            if sum(series(c,[20+i])):
                row("lamp"+str(i),"tiles",[20+i])
                row("lamp"+str(i),"rays",[30+i])
        for title,j in [("lamps",4),("sky",9),("lit",42),("all fast",44),("some fast",43)]:
            row(title,"tiles",[j])


if __name__ == "__main__":
    table = {f:get(Path(sys.argv[1]),Path(sys.argv[2]),f) for f in films}
    if "--csv" in sys.argv:
        evidence(table)
        sys.exit()
    if "--leave" in sys.argv:
        for start in (60,780,1140,1500,2220):
            print("omit",start)
            tables({f:get(Path(sys.argv[1]),Path(sys.argv[2]),f,start) for f in films})
        sys.exit()
    tables(table)
    for f,c in table.items(): show(f,c,"--detail" in sys.argv)
    for label, subset in [("ALL",films),("EX ROOM",[f for f in films if f!="reading_room"])]:
        a = Counter()
        for f in subset: a.update(table[f])
        show(label,Counter({k:v/len(subset) for k,v in a.items()}),True)
