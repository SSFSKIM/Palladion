"""An open shutter over a body that moves: the light's mean over it at places carried with what they lie on, exact (32 moments), by the form, and by the form with everything as it stands at the middle.
shutter.py scene time [--open .5] [--big x,y] [--frames n]"""
import argparse
from compare import *

a = argparse.ArgumentParser()
a.add_argument("scene"), a.add_argument("time", type=float), a.add_argument("--open", type=float, default=.5, help="part of a frame's time"), a.add_argument("--big"), a.add_argument("--frames", type=int, default=1), a.add_argument("--rays", type=int, default=512), a.add_argument("--out", default=""), a.add_argument("--ways", default="c8x,c8y")
o = a.parse_args()
s = scenes.SCENES[o.scene]()
x, y, k = (*map(float, o.big.split(",")), .25) if o.big else (0, 0, 1)
new = lambda: World(s, crop=(x, y, x + k, y + k))
mid, some, many = new(), [new() for _ in range(8)], new()
cam = s.look
if o.scene == "swarm":
    s.look = lambda t, W, H, c=cam(o.time, 480, 270): c


def carried(w, m, u, v, tri):
    """The places of `m` (at the middle) as they lie in the world `w`."""
    q = m.s.copy()
    p, _, t, _ = w.rest_
    i = m.rest_[2][tri]
    a, b, c = (p[i[..., j]] for j in range(3))
    a0, b0, c0 = (m.rest_[0][i[..., j]] for j in range(3))
    on = m.s["id"] >= 0
    at = a * (1 - u - v)[..., None] + b * u[..., None] + c * v[..., None]
    q["at"] = np.where(on[..., None], m.s["at"] + at - (a0 * (1 - u - v)[..., None] + b0 * u[..., None] + c0 * v[..., None]), m.s["at"])
    return q  # these scenes' things go without turning by much: normals as at the middle


def where(m):
    tri = np.maximum(m.s["id"], 0)
    i = m.rest_[2][tri]
    a, b, c = (m.rest_[0][i[..., j]] for j in range(3))
    d, e, f = b - a, c - a, m.s["at"] - a
    dd, de, ee, fd, fe = (np.sum(p * q, -1) for p, q in ((d, d), (d, e), (e, e), (f, d), (f, e)))
    k = np.maximum(dd * ee - de * de, 1e-20)
    return (ee * fd - de * fe) / k, (dd * fe - de * fd) / k, tri


films, rows_, before = {}, {}, {}
for f in range(o.frames):
    t0, wide = o.time + f * s.dt, o.open * s.dt
    mid.at(t0)
    u, v, tri = where(mid)
    sum_, still = mid.zeros(), None
    for j in range(32):
        many.at(t0 + ((j + .5) / 32 - .5) * wide)
        many.s = carried(many, mid, u, v, tri)
        sum_ += many.exact(o.rays, seed=j + 1) / 32
    exact = sum_
    for j, w in enumerate(some):
        w.at(t0 + ((j + .5) / 8 - .5) * wide)
        w.s = carried(w, mid, u, v, tri)
    ends = [np.float64(s.body(t0 + e * wide)[0]) for e in (-.5, .5)]
    go = np.float32((ends[1] - ends[0]).reshape(-1, 3, 3).mean(1))
    go[np.linalg.norm(go, axis=1) > .5] = 0  # one that goes out here and in there
    go = np.ascontiguousarray(go)
    moves = np.ascontiguousarray((some[7].s["at"] - some[0].s["at"]) * (8 / 7), np.float32)
    all_ = np.ascontiguousarray(np.stack([w.s for w in some]))
    draw = lambda l: shown(mid.picture(l), s.exposure)
    e = draw(exact)
    on = (mid.s["id"] >= 0) & (exact.max(-1) > .002)
    got = dict(exact=e, middle_exact=draw(mid.exact(8192)))
    for n in o.ways.split(","):
        L.shutter(0, None, None, None)
        got["middle " + n] = draw(way(mid, n))
        L.body_moves(mid.w, P(go))
        L.shutter(8, (ctypes.c_void_p * 8)(*[w.w for w in some]), P(all_), P(moves))
        got["open " + n] = draw(way(mid, n))
        rays = mid.stats["rays"]
        L.shutter(0, None, None, None)
        mid.hold()
    for n, p in got.items():
        films.setdefault(n, []).append(p)
        d = oklab(p) - oklab(e)
        q = error(p, e)[on]
        r = [q.mean(), np.percentile(q, 99), q.max()]
        if n in before:
            c = d - before[n]
            c[~(on & kept_on & (np.abs(mid.s["at"] - kept_at).max(-1) < 1e-3))] = 0
            b = np.linalg.norm(np.stack([uniform_filter(c[..., j], 15) for j in range(3)], -1), axis=-1)
            r += [np.percentile(b[on], 99), b[on].max()]
        before[n] = d
        rows_.setdefault(n, []).append(r)
    kept_on, kept_at = on, mid.s["at"].copy()
print(f"{o.scene} from {o.time}, the shutter open for {o.open} of a frame: OKLab x 100 over 9 px from the exact mean: mean, 99 %, worst; steps over 15 px: 99 %, worst; {rays:.1f} rays a pixel")
for n, r in rows_.items():
    print(f"{n:14s} {np.mean([q[:3] for q in r], 0).round(3)}", np.mean([q[3:] for q in r[1:]], 0).round(2) if len(r) > 1 else "", flush=True)
sheet([[(n, p[0]) for n, p in films.items()], [(n + " x 8", signed(p[0], films["exact"][0])) for n, p in films.items()]], OUT / f"shutter-{o.scene}{o.out}.png")
np.savez_compressed(OUT / f"shutter-{o.scene}{o.out}.npz", **{n: (np.clip(np.array(p), 0, 1) * 255 + .5).astype(np.uint8) for n, p in films.items()})
