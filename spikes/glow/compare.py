"""The form and its rivals against the exact light: a table over a scene's moments, and a sheet.
compare.py scene [--times a,b] [--crop l,t,r,b] [--ways name,name] [--size WxH] [--out name]"""
import argparse
from glow import *

BASE = dict(open=.25, corners=.35, reach=.2)
PLACES = dict(finest=0, maps=1, maprays=16, open=.15, corners=.35, reach=.2, widest=24, sharp=.6, bend=.1, sure=1., dense=20., own=16, apart=1, fair=.05, fairMost=4., fairLeast=3.)
WAYS = dict(
    form=BASE, soft=BASE | dict(open=.3, soft=.4), coarse=dict(open=.35, corners=.5), fine=dict(open=.15, corners=.25),
    r8=BASE | dict(rays=8), rest=BASE | dict(settle=0),
    reach15=BASE | dict(reach=.15), least2=BASE | dict(least=2.), few40=BASE | dict(few=40.), own64=BASE | dict(own=64), even2=BASE | dict(even=.2), wide12=BASE | dict(widest=12),
    raw=BASE | dict(filter=0, own=0, settle=0), own=BASE | dict(filter=0, own=64, settle=0),
    mine=BASE | dict(ratio=0), tree=BASE | dict(open=1e9, corners=0, ratio=0, classic=1, settle=0),
    places=PLACES, p8=PLACES | dict(groups=8), pr8=PLACES | dict(rays=8), p8r8=PLACES | dict(rays=8, groups=8), pcoarse=PLACES | dict(open=.25), pfine=PLACES | dict(open=.1), psoft=PLACES | dict(open=.2, soft=.4),
    pgrey=PLACES | dict(colour=0), pc0=PLACES | dict(close=0.), pc24=PLACES | dict(close=.24), pc16o64=PLACES | dict(own=64), sharp6=PLACES | dict(sharp=.6), sharp24=PLACES | dict(sharp=2.4), sharp99=PLACES | dict(sharp=99.), ph=PLACES | dict(held=1), ph16=PLACES | dict(held=1, maps=1), m2=PLACES | dict(maps=2), w8=PLACES | dict(widest=8), pr8o64=PLACES | dict(rays=8, own=64), po64=PLACES | dict(own=64), pc5=PLACES | dict(corners=.5), pc2=PLACES | dict(corners=.2),
    pnomap=PLACES | dict(maprays=0), pmap3=PLACES | dict(maps=3), pmaps8=PLACES | dict(maprays=8), pmap1=PLACES | dict(maps=1), pmore=PLACES | dict(maprays=64), pfinest1=PLACES | dict(finest=1), pown=PLACES | dict(settle=0, rays=64, own=0, reach=0.),
    apart=PLACES | dict(apart=1), was=PLACES | dict(bend=0., dense=0., own=32),
    f1=PLACES | dict(fair=.02), f2=PLACES | dict(fair=.05), f3=PLACES | dict(fair=.02, fairMost=6., fairLeast=3.), f4=PLACES | dict(open=.25, fair=.02, fairMost=3., fairLeast=3.), f5=PLACES | dict(open=.2, fair=.05, fairMost=4., fairLeast=3.),
    r1=PLACES | dict(rays=1), r2=PLACES | dict(rays=2), r1o8=PLACES | dict(rays=1, own=8), r2o8=PLACES | dict(rays=2, own=8), r1f=PLACES | dict(rays=1, few=100.), r1s=PLACES | dict(rays=1, sure=.7),
    fast=PLACES | dict(rays=2, own=8),
    old=PLACES | dict(bend=0., dense=0., own=32, apart=0, fair=0., faces=0, weigh=0), oldf=PLACES | dict(faces=0), oldw=PLACES | dict(weigh=0), oldc=PLACES | dict(fair=0.),
    x6=PLACES | dict(close=.5), x7=PLACES | dict(open=.05), x8=PLACES | dict(corners=.02, open=.05, close=99., settle=0, rays=128, own=0, filter=0, reach=0., apart=0), pmore1=PLACES | dict(maps=1, maprays=64),
    x1=PLACES | dict(corners=.1), x2=PLACES | dict(corners=.02), x3=PLACES | dict(corners=.02, open=.05), x4=PLACES | dict(settle=0, rays=128, own=0, filter=0, reach=0.), x5=PLACES | dict(corners=.02, open=.03, close=.5, settle=0, rays=256, own=0, filter=0, reach=0.),
    n12c32=PLACES | dict(bend=.1, sure=1., dense=12., close=.32), n12f1=PLACES | dict(bend=.1, sure=1., dense=12., finest=0, corners=.2),
    n20=PLACES | dict(bend=.1, sure=1., dense=20.), n20o16=PLACES | dict(bend=.1, sure=1., dense=20., own=16), n12=PLACES | dict(bend=.1, sure=1., dense=12.), n20s2=PLACES | dict(bend=.1, sure=2., dense=20.),
    c4=PLACES | dict(how={}), c8=PLACES | dict(how=dict(rays=8)), c4n=PLACES | dict(how=dict(early=0)), c4d12=PLACES | dict(how=dict(dense=12.)), c8d12=PLACES | dict(how=dict(rays=8, dense=12.)),
    c4m=PLACES | dict(how=dict(closer=2.)), c4a=PLACES | dict(how=dict(alike=.75)), c4o=PLACES | dict(how=dict(alone=4)), c4x=PLACES | dict(how=dict(closer=2., alike=.6, alone=4)), c8x=PLACES | dict(how=dict(rays=8, closer=2., alike=.6, alone=4)), c8y=PLACES | dict(how=dict(rays=8, closer=2., alike=.6, alone=4, own=8)),
    c8z=PLACES | dict(how=dict(rays=8, closer=2., alike=.6, alone=4, own=8, early=0, uneven=1e9)),
    c8u2=PLACES | dict(how=dict(rays=8, closer=2., alike=.6, alone=4, own=8, early=0, uneven=.2)),
    c8u1=PLACES | dict(how=dict(rays=8, closer=2., alike=.6, alone=4, own=8, early=0, uneven=.1)),
    c6u2=PLACES | dict(how=dict(rays=6, closer=2., alike=.6, alone=4, own=8, early=0, uneven=.2)),
    c8walk=PLACES | dict(straight=0, how=dict(rays=8, closer=2., alike=.6, alone=4, own=8, early=0)),
    c8t0=PLACES | dict(how=dict(rays=8, closer=2., alike=.6, alone=4, own=8, early=0, turned=0.)), c8t7=PLACES | dict(how=dict(rays=8, closer=2., alike=.6, alone=4, own=8, early=0, turned=.7)),
    c4y=PLACES | dict(how=dict(rays=4, closer=2., alike=.6, alone=4, own=8)), c6y=PLACES | dict(how=dict(rays=6, closer=2., alike=.6, alone=4, own=8)),
    balls17=17, balls64=64)


def way(w, name, lobes=False):
    if isinstance(name, str) and name.startswith("wide"):
        L.wide(ctypes.c_float(float(name[4:])))
        name = "sharp6"
    k = WAYS[name] if isinstance(name, str) else name
    if isinstance(k, dict):
        k = dict(k)
        L.straight(k.pop("straight", 1)), L.faces(k.pop("faces", 1)), L.weigh(k.pop("weigh", 1))
    if isinstance(k, int):
        w.stats = {}
        return w.balls(k)
    if "how" in k:
        return w.coarse(**k)
    return w.places(lobes=lobes, **k) if "maprays" in k else w.lit(lobes=lobes, **k)


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("scene"), a.add_argument("--times"), a.add_argument("--crop", default="0,0,1,1"), a.add_argument("--ways", default="places,pr8,pmap3,pmap1,pmaps8,pfine,pown"), a.add_argument("--size", default="480x270"), a.add_argument("--big", help="a corner x,y of the 1080p picture (0 to .75): that quarter by quarter, pixel for pixel")
    a.add_argument("--exact", type=int, default=16384), a.add_argument("--out", default=""), a.add_argument("--order", type=int, default=1), a.add_argument("--block", type=int, default=64), a.add_argument("--sheet", type=int, default=2), a.add_argument("--gloss", help="roughnesses, dealt to the scene's colours in turn; every third is a metal")
    o = a.parse_args()
    s = scenes.SCENES[o.scene]()
    if o.big:
        x, y = map(float, o.big.split(","))
        o.crop = f"{x},{y},{x + .25},{y + .25}"
    W, H = map(int, o.size.split("x"))
    w = World(s, W, H, [float(x) for x in o.crop.split(",")], order=o.order, block=o.block, gloss=[float(x) for x in o.gloss.split(",")] if o.gloss else None)
    shine = bool(o.gloss)
    draw = lambda l: w.picture(*l) if shine else w.picture(l)
    names = o.ways.split(",")
    sums, rows_ = {}, []
    for k, t in enumerate([float(x) for x in o.times.split(",")] if o.times else s.times):
        w.at(t)
        light = w.exact(o.exact, lobes=shine)
        x = shown(draw(light), s.exposure)
        light = light[0] + light[1] if shine else light
        r = [(f"exact, t = {t}", x)]
        on = (w.s["id"] >= 0) & (light.max(-1) > .002)
        again = shown(draw(w.exact(o.exact, seed=2, lobes=shine)), s.exposure)
        for name in ["again"] + names:
            m = again if name == "again" else shown(draw(way(w, name, shine)), s.exposure)
            d, p = error(m, x), error(m, x, 1)
            st = {} if name == "again" else w.stats
            sums.setdefault(name, []).append([d[on].mean(), np.percentile(d[on], 99), d[on].max(), p[on].mean(), (p[on] > 5).mean() * 100] + [st.get(z, 0) for z in ("rays", "own", "need", "looked", "pieces", "steps")])
            if name != "again" and name.startswith("c"):
                sums[name][-1][-3:] = [(w.kind == 1)[on].mean() * 100, (w.kind == 2)[on].mean() * 100, 0]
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
