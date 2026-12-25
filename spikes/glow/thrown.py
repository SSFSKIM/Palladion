"""What surfaces throw on after the first meeting: how large it is, and a form for it. Places that rest on the surfaces take the
body's light each frame; what they throw on one another goes by a table made once; a pixel reads the places about it.
thrown.py scene [--times] [--side .06] [--ways 256] [--rays 64] [--big x,y]"""
import argparse
from scipy.spatial import cKDTree
from glow import *

a = argparse.ArgumentParser()
a.add_argument("scene"), a.add_argument("--times"), a.add_argument("--side", default="0.06"), a.add_argument("--ways", type=int, default=256), a.add_argument("--rays", type=int, default=64)
a.add_argument("--exact", type=int, default=4096), a.add_argument("--big"), a.add_argument("--out", default="")
o = a.parse_args()
s = scenes.SCENES[o.scene]()
x0, y0, k0 = (*map(float, o.big.split(",")), .25) if o.big else (0, 0, 1)
w = World(s, crop=(x0, y0, x0 + k0, y0 + k0))


class Places:
    """Places on what rests, one for each cell of a grid and way that it faces."""

    def __init__(self, w, side, ways, seed=1):
        self.side = side
        v, n, t, m = w.rest_
        r = np.random.default_rng(seed)
        p = v[t].astype(np.float64)
        c = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
        area = np.linalg.norm(c, axis=1) / 2
        # points thick enough to meet every cell
        many = min(int(area.sum() / side ** 2 * 120) + 1000, 6_000_000)
        i = np.searchsorted(np.cumsum(area), (np.arange(many) + r.random(many)) / many * area.sum()).clip(0, len(t) - 1)
        u, q = r.random((2, many))
        f = u + q > 1
        u[f], q[f] = 1 - u[f], 1 - q[f]
        at = p[i, 0] + (p[i, 1] - p[i, 0]) * u[:, None] + (p[i, 2] - p[i, 0]) * q[:, None]
        g = c[i] / (2 * area[i, None]) * np.where(r.random(many) < .5, 1, -1)[:, None]  # both sides: a mesh doesn't say which one is open
        self.key = lambda at, g: [tuple(z) for z in np.concatenate([np.floor(at / side).astype(int), np.round(g * 1.2).astype(int)], 1)]
        k = np.concatenate([np.floor(at / side).astype(np.int64), np.round(g * 1.2).astype(np.int64) + 2], 1)
        k[:, :3] -= k[:, :3].min(0) - 1
        self.low, self.k0 = None, None
        code = self.code(at, g)
        kinds, first, back, count = np.unique(code, return_index=True, return_inverse=True, return_counts=True)
        self.codes = kinds
        N = len(kinds)
        mean = lambda x: np.stack([np.bincount(back, x[:, j], N) for j in range(3)], 1) / count[:, None]
        mid = mean(at)
        # a true point near the middle, not the middle itself
        d = np.linalg.norm(at - mid[back], axis=1)
        order = np.lexsort((d, back))
        pick = order[np.searchsorted(back[order], np.arange(N))]
        self.at, self.n, self.albedo, self.count = at[pick], g[pick], mean(m[i, :3]) , N
        sp = np.zeros((1, N), SPOT)
        sp["at"], sp["g"], sp["n"], sp["v"], sp["albedo"], sp["rough"], sp["id"], sp["through"] = self.at, self.n, self.n, self.n, self.albedo, 1, i[pick], 1
        self.spots = np.ascontiguousarray(sp)
        # to where their light goes: `ways` rays each, by the cosine, the same for all turned
        a1 = np.where(np.abs(self.n[:, 2:3]) < .9, [[0, 0, 1.]], [[1., 0, 0]])
        tx = np.cross(a1, self.n)
        tx /= np.linalg.norm(tx, axis=1, keepdims=True)
        ty = np.cross(self.n, tx)
        j = np.arange(ways)
        turn = r.random((N, 1))
        ph = 2 * np.pi * ((j * .61803398875)[None] + turn)
        c2 = np.sqrt((j + .5) / ways)[None]
        d = (np.cos(ph) * c2)[..., None] * tx[:, None] + (np.sin(ph) * c2)[..., None] * ty[:, None] + np.sqrt(1 - c2 ** 2)[..., None] * self.n[:, None]
        fr = np.ascontiguousarray(np.repeat(self.at[:, None] + self.n[:, None] * 1e-4, ways, 1).reshape(-1, 3), np.float32)
        d = np.ascontiguousarray(d.reshape(-1, 3), np.float32)
        prim, hit = np.zeros(len(d), np.uint32), np.zeros((len(d), 3), np.float32)
        L.cast(w.w, P(fr), P(d), ctypes.c_size_t(len(d)), P(prim), P(hit))
        self.rays = fr, d, hit
        ok = prim != 0xffffffff
        gg = np.zeros((len(d), 3))
        gg[ok] = c[prim[ok]] / np.maximum(2 * area[prim[ok], None], 1e-30)
        back_ = np.sum(gg * d, 1) > 0
        gg[back_] *= -1
        to = np.searchsorted(kinds, self.code(hit, gg)).clip(0, N - 1)
        miss = kinds[to] != self.code(hit, gg)
        if miss.any():  # a side of a surface that no point fell on: the nearest place
            _, near = cKDTree(np.concatenate([self.at, self.n * side], 1)).query(np.concatenate([hit[miss & ok], gg[miss & ok] * side], 1))
            to[miss & ok] = near
        self.to, self.ok = to.reshape(N, ways), ok.reshape(N, ways)
        self.tree = cKDTree(np.concatenate([self.at, self.n * side * 1.5], 1))

    def code(self, at, g):
        a = np.floor(np.asarray(at, np.float64) / self.side).astype(np.int64) + 4096
        b = np.round(np.asarray(g) * 1.2).astype(np.int64) + 1
        return (((((a[:, 0] << 13) + a[:, 1]) << 13) + a[:, 2]) << 6) + b[:, 0] * 9 + b[:, 1] * 3 + b[:, 2]

    def light(self, w, rays, block=True):
        """What each place gets by way of others."""
        m = np.zeros((1, self.count, 3), np.float32)
        L.exact(w.w, P(self.spots), self.count, 1, rays, 7, P(m), None)
        first = m[0].astype(np.float64)
        got = np.zeros_like(first)
        ok = self.ok
        if block:  # what the body itself stands in the way of
            met = np.zeros(self.to.size, np.uint8)
            L.cast_body(w.w, *(P(q) for q in self.rays), ctypes.c_size_t(met.size), P(met))
            ok = ok & (met.reshape(ok.shape) == 0)
        for _ in range(8):
            sent = self.albedo * (first + got)
            got = (sent[self.to] * ok[..., None]).mean(1)
        return first, got

    def read(self, s, got):
        on = s["id"] >= 0
        q = np.concatenate([s["at"][on], s["n"][on] * self.side * 1.5], 1)
        d, i = self.tree.query(q, k=8, workers=16)
        k = np.maximum(1 - d / (self.side * 2.2), 1e-4) ** 2
        out = np.zeros(s.shape + (3,), np.float32)
        out[on] = (got[i] * k[..., None]).sum(1) / k.sum(1)[:, None]
        return out


made, rows_ = {}, []
for t in [float(x) for x in o.times.split(",")] if o.times else s.times[1::2]:
    w.at(t)
    one, more = w.exact(o.exact), w.thrown(o.exact, 10)
    on = (w.s["id"] >= 0) & ((one + more).max(-1) > .002)
    A = (w.s["albedo"].mean(-1))[on]
    x = shown(w.picture(one + more), s.exposure)
    e = error(shown(w.picture(one), s.exposure), x)
    a1, a2 = (np.sum(m.mean(-1)[on] * A) for m in (one, more))
    r = [(f"{o.scene} t={t}: all the light", x), (f"first meeting alone: {e[on].mean():.1f}, worst {e[on].max():.0f}", shown(w.picture(one), s.exposure)), ("what is thrown on, alone", shown(w.picture(more) - w.glow, s.exposure))]
    print(f"{o.scene} t={t}: thrown on is {a2 / (a1 + a2) * 100:.0f} % of the picture's light; left out, off by {e[on].mean():.2f} / {np.percentile(e[on], 99):.1f} / {e[on].max():.1f}", flush=True)
    for side in [float(v) for v in o.side.split(",")]:
        c = time.time()
        if side not in made or w.moves:
            made[side] = Places(w, side, o.ways)
        pl = made[side]
        first, got = pl.light(w, o.rays)
        m = pl.read(w.s, got)
        e = error(shown(w.picture(one + m), s.exposure), x)
        print(f"   places of {side * 100:.0f} cm: {pl.count}, {o.ways} ways, {o.rays} rays: off by {e[on].mean():.2f} / {np.percentile(e[on], 99):.1f} / {e[on].max():.1f}   ({time.time() - c:.1f} s)", flush=True)
        r += [(f"places of {side * 100:.0f} cm ({pl.count}): {e[on].mean():.2f}, worst {e[on].max():.1f}", shown(w.picture(one + m), s.exposure)), ("difference x 8", signed(shown(w.picture(one + m), s.exposure), x))]
    rows_.append(r)
sheet(rows_, OUT / f"thrown-{o.scene}{o.out}.png")
