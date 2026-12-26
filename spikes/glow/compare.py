"""The form and its rivals against the exact light: a table over a scene's moments, and a sheet.
compare.py scene [--times a,b] [--crop l,t,r,b] [--ways name,name] [--size WxH] [--out name]"""
import argparse
from glow import *

BASE = dict(open=.25, corners=.35, reach=.2)
# The full form: every pixel asks for itself. The short one ("glow") takes its cells, maps and widths, and asks at one pixel in four.
PLACES = dict(finest=0, maps=1, maprays=16, open=.15, corners=.35, reach=.2, widest=24, sharp=.6, bend=.1, sure=1., dense=20., own=16, apart=1, fair=.05, fairMost=4., fairLeast=3.)
WAYS = dict(
    glow=PLACES | dict(how=dict(rays=8)), glow4=PLACES | dict(how=dict(rays=4)), places=PLACES,
    raw=PLACES | dict(settle=0, own=0, filter=0, reach=0., rays=128),  # its cells and maps alone: many rays, no filter
    tree=BASE | dict(open=1e9, corners=0, ratio=0, classic=1, settle=0),
    balls17=17, balls64=64)


def way(w, name, lobes=False):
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
    a.add_argument("scene"), a.add_argument("--times"), a.add_argument("--crop", default="0,0,1,1"), a.add_argument("--ways", default="glow,glow4,places,tree"), a.add_argument("--size", default="480x270"), a.add_argument("--big", help="a corner x,y of the 1080p picture (0 to .75): that quarter by quarter, pixel for pixel")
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
            if name != "again" and name.startswith("glow"):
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
