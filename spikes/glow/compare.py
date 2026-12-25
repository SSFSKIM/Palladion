"""The form and its rivals against the exact light: a table over a scene's moments, and a sheet.
compare.py scene [--times a,b] [--crop l,t,r,b] [--ways name,name] [--size WxH] [--out name]"""
import argparse
from glow import *

BASE = dict(open=.25, corners=.35)
WAYS = dict(
    form=BASE, soft=BASE | dict(open=.3, soft=.4), coarse=dict(open=.35, corners=.5), fine=dict(open=.15, corners=.25),
    unmended=BASE | dict(ratio=2), all=BASE | dict(settle=0), r8=BASE | dict(rays=8), own64=BASE | dict(own=64),
    reach3=BASE | dict(reach=.3), reach8=BASE | dict(reach=.8), even05=BASE | dict(even=.05), even2=BASE | dict(even=.2),
    reach2=BASE | dict(reach=.2), r8reach3=BASE | dict(rays=8, reach=.3), r8reach2=BASE | dict(rays=8, reach=.2), least2=BASE | dict(reach=.3, least=2.), few40=BASE | dict(reach=.3, few=40.), wide12=BASE | dict(reach=.3, widest=12),
    raw=BASE | dict(filter=0, own=0, settle=0), own=BASE | dict(filter=0, own=64, settle=0),
    tree=BASE | dict(ratio=0), treeall=BASE | dict(ratio=0, settle=0),
    balls17=17, balls64=64)


def way(w, name):
    k = WAYS[name] if isinstance(name, str) else name
    if isinstance(k, int):
        w.stats = {}
        return w.balls(k)
    return w.lit(**k)


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("scene"), a.add_argument("--times"), a.add_argument("--crop", default="0,0,1,1"), a.add_argument("--ways", default="form,tree,soft,fine,r8,own64,reach3,even2,even05,own"), a.add_argument("--size", default="480x270"), a.add_argument("--big", help="a corner x,y of the 1080p picture (0 to .75): that quarter by quarter, pixel for pixel")
    a.add_argument("--exact", type=int, default=16384), a.add_argument("--out", default=""), a.add_argument("--order", type=int, default=1), a.add_argument("--block", type=int, default=64), a.add_argument("--sheet", type=int, default=2)
    o = a.parse_args()
    s = scenes.SCENES[o.scene]()
    if o.big:
        x, y = map(float, o.big.split(","))
        o.crop = f"{x},{y},{x + .25},{y + .25}"
    W, H = map(int, o.size.split("x"))
    w = World(s, W, H, [float(x) for x in o.crop.split(",")], order=o.order, block=o.block)
    names = o.ways.split(",")
    sums, rows_ = {}, []
    for k, t in enumerate([float(x) for x in o.times.split(",")] if o.times else s.times):
        w.at(t)
        light = w.exact(o.exact)
        x = shown(w.picture(light), s.exposure)
        r = [(f"exact, t = {t}", x)]
        on = w.s["id"] >= 0
        again = shown(w.picture(w.exact(o.exact, seed=2)), s.exposure)
        for name in ["again"] + names:
            m = again if name == "again" else shown(w.picture(way(w, name)), s.exposure)
            d, p = error(m, x), error(m, x, 1)
            st = {} if name == "again" else w.stats
            sums.setdefault(name, []).append([d[on].mean(), np.percentile(d[on], 99), d[on].max(), p[on].mean(), (p[on] > 5).mean() * 100] + [st.get(z, 0) for z in ("rays", "own", "need", "looked", "pieces", "steps")])
            if name != "again" and k < o.sheet:
                r += [(f"{name}: {d[on].mean():.2f}, worst {d[on].max():.1f}", m), ("difference x 8", signed(m, x))]
        if k < o.sheet:
            rows_.append(r)
    print(f"{o.scene} crop {o.crop} {o.size}: OKLab x 100 over 9 px: mean, 99 %, worst; by pixel: mean, % over 5; rays, share of pixels asking for themselves, needing all rays, nodes looked at, pieces, steps down")
    for n, v in sums.items():
        v = np.mean(v, 0)
        print(f"{n:9s} {v[0]:6.3f} {v[1]:6.2f} {v[2]:6.2f} | {v[3]:6.3f} {v[4]:5.2f}% | {v[5]:5.2f} {v[6]:.3f} {v[7]:.3f} {v[8]:5.0f} {v[9]:4.0f} {v[10]:4.0f}", flush=True)
    # one row a way
    out = []
    for r in rows_:
        out.append([r[0]] + [r[i] for i in range(1, len(r), 2)])
        out.append([("", np.zeros_like(r[0][1]) + .5)] + [r[i] for i in range(2, len(r), 2)])
    if out:
        sheet(out, OUT / f"cmp-{o.scene}{o.out}.png")
