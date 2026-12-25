"""Spray, spindrift and drifting mist of shot 1: every drop's place is a closed formula of its birth and the time (drag towards the wind, fall, a stirred
air), so any frame stands alone. The drops (about a million alive) are added up by numpy into some depth layers of the picture, each a transparent card
that stands in the scene at its depth, so ship and waves hide and are hidden by it. Lit here: from behind by the glow where nothing stands before it."""
import math
import numpy as np
import bpy, kit
from shot1_sea import sstep, vnoise, fnoise
F = np.float32
G = 9.81

class Drops:
    "born at p0 with v0 at time b; fine ones follow the wind soon (drag k), all sink; area = the shade of the crowd each one stands for, m2"
    def __init__(s, b, p, v, k, sink, life, area, stir, loft=0.): s.loft = (np.zeros(len(b), F) + loft).astype(F)[np.argsort(b)][:, None]; s.b, s.p, s.v, s.k, s.sink, s.life, s.area, s.stir = (np.asarray(a, F)[np.argsort(b)] for a in (b, p, v, k, sink, life, area, stir)); s.far = float(s.life.max())
    def at(s, t, wind):
        i, j = np.searchsorted(s.b, (t - s.far, t)); a = t - s.b[i:j]; on = np.nonzero((a > 0) & (a < s.life[i:j]))[0]; a = a[on][:, None]; on = on + i; k = s.k[on][:, None]; W = np.array(wind, F) - np.array([0, 0, 1], F) * s.sink[on][:, None]
        e = np.exp(-a / k); p = s.p[on] + W * a + np.array([0, 0, 1], F) * s.loft[on] * 1.1 * (1 - np.exp(-a / 1.1)) + (s.v[on] - W) * k * (1 - e); v = W + (s.v[on] - W) * e; st = s.stir[on][:, None] * np.minimum(a, 2.5) ** 1.15
        q = p - np.array(wind, F) * .75 * t; n = np.stack([fnoise(q[:, 0] / 9 + 13 * j, (q[:, 1] + .7 * q[:, 2]) / 9 + 5 * j, 100 + j, 2) for j in range(3)], -1); p = p + n * st; u = (a / s.life[on][:, None])[:, 0]
        return p, v + n * st * .6 / np.maximum(a, .3), s.area[on] * sstep(0, .03, u) * (1 - u) ** 2.2, on

class Spray:
    def __init__(s, v, sh, frames, wind=(29., 14., .3)):
        s.v, s.sh, s.on = v, sh, v.on("spray"); s.mist = v.on("haze"); s.cards = None; s.wind = wind
        if not (s.on or s.mist): return
        s.sets = []; g = np.random.default_rng(12); gi = sh.sea.giant
        if s.on and gi:
            n = 24000; b0 = g.uniform(-3.2, 8.2, n); y0 = g.uniform(-230, 260, n); bend = gi.bend(y0, b0); w = sstep(.15, 1.3, bend) * (.05 + sstep(.05, .40, fnoise(y0 / 9, b0 * .6, 201, 3))) * (.05 + .95 * sstep(-.15, .30, fnoise(y0 / 40, b0 * .30, 211, 2)))
            keep = g.random(n) < w; b0, y0, w = b0[keep], y0[keep], w[keep]; m = 1200; b = np.repeat(b0, m) + g.uniform(-.9, .9, len(b0) * m); y = np.repeat(y0, m) + g.normal(0, .45, len(b)); N = len(b); S_ = g.normal(1.5, 2.6, N); ax = S_ + (0 - gi.s(np.zeros(N), y, b)); dx, z, info = gi.at(ax, y, b); p = np.stack([ax + dx, y, z + g.exponential(.5, N)], 1)
            c = np.repeat(g.normal(0, 1, (len(b0), 3)), m, 0); hv = g.random(N) < .30; v0 = np.stack([12 + 3.5 * c[:, 0] + g.normal(0, 1.5, N), 1.5 * c[:, 1] + g.normal(0, 1, N) + 2, 3.4 + 2.2 * c[:, 2] + g.normal(0, 1.2, N)], 1)
            s.sets.append(Drops(b, p, v0, np.where(hv, 1.5, .45) * g.uniform(.7, 1.3, N), np.where(hv, 6., 1.1), g.uniform(1.2, 4.4, N) * np.where(hv, .7, 1), .0040 * g.lognormal(0, .55, N) * np.repeat(np.minimum(g.lognormal(-.2, .7, len(b0)), 2.6), m), g.uniform(.3, 1.3, N), np.repeat(3.2 * g.lognormal(0, .7, len(b0)), m)))
            # white water falling off the curled lip, heavy
            n = 700000; b = g.uniform(-1.5, 8.2, n); y = g.uniform(-200, 220, n); bend = gi.bend(y, b); keep = g.random(n) < sstep(.7, 1.5, bend) * sstep(-.1, .4, fnoise(y / 5, b * 1.1, 221, 3)); b, y = b[keep], y[keep]; N = len(b); ax = g.normal(.5, 1.5, N) - gi.s(np.zeros(N), y, b); dx, z, _ = gi.at(ax, y, b)
            s.sets.append(Drops(b, np.stack([ax + dx, y, z], 1), np.stack([g.normal(17, 2.5, N), g.normal(0, 1.6, N), g.normal(0, 2, N)], 1), np.full(N, 3.), np.full(N, 14.), g.uniform(.6, 1.7, N), .016 * g.lognormal(0, .7, N), np.full(N, .8)))
        if s.on:
            r = sh.ride; T = np.arange(-1, 8.2, 1 / 96); k = np.array([float(r.get(r.slam, t)) for t in T]); q = k ** 1.7; s.slam = (T, k); J, m = 1100, 240; n = J * m; jet = lambda a: np.repeat(a, m)                       # the bow's water leaves in jets, each with its own strength and way
            b0 = np.interp(g.random(J), np.cumsum(q) / q.sum(), T); b = jet(b0) + g.exponential(.07, n); kk = np.interp(jet(b0), T, k); u = np.clip(jet(g.uniform(7, 16.5, J)) + g.normal(0, .25, n), 6, 16.5); sd = jet(np.where(g.random(J) < .5, 1, -1.)); str_ = jet(np.minimum(g.lognormal(-.25, .5, J), 1.7)); vv = 4.3 * np.sqrt(np.clip(1 - ((u + 1) / 18) ** 2.6, 0, 1)) + .4; P, V = np.empty((n, 3)), np.empty((n, 3)); side, ahead = jet(g.uniform(.2, .85, J)), jet(g.uniform(-2, 4, J)); clump = fnoise(b * 9 + sd * 5, u / 2.2, 231, 3)
            for i in np.unique((b * 48).astype(int)):
                j = np.nonzero((b * 48).astype(int) == i)[0]; c, R = r.matrix(i / 48); loc = np.stack([sd[j] * vv[j], -u[j], np.full(len(j), 2.5)], 1); P[j] = c + loc @ R.T + [0, 0, float(np.clip(r.get(r.dip, i / 48), 0, 4))]; up = (3 + 16 * kk[j]) * str_[j] * g.uniform(.45, 1, len(j)); V[j] = np.stack([sd[j] * up * side[j] + g.normal(0, .5, len(j)), -ahead[j] + g.normal(0, .5, len(j)), up], 1) @ R.T
            hv = g.random(n) < .5; s.sets.append(Drops(b, P, V, np.where(hv, 1.6, .5), np.where(hv, 9., 1.5), g.uniform(.9, 3.2, n), .0048 * g.lognormal(0, .7, n), g.uniform(.8, 1.8, n)))
            # spindrift off the smaller breaking seas
            n = 16000; b0 = g.uniform(-2.5, 8.2, n); r0 = np.exp(g.uniform(math.log(14), math.log(330), n)); a0 = math.atan2(*sh.D[1::-1]) + g.uniform(-.36, .36, n); x0, y0 = sh.base[0] + r0 * np.cos(a0) + 8, sh.base[1] + r0 * np.sin(a0); P0 = np.empty((n, 3)); cv = np.empty(n)
            for i in np.unique((b0 * 4).astype(int)):
                j = np.nonzero((b0 * 4).astype(int) == i)[0]; ax, ay = sh.sea.rest(x0[j], y0[j], i / 4, 1); cv[j] = sh.sea.cover(ax, ay, max(i / 4, 0)) ; P0[j] = sh.sea.at(ax, ay, i / 4, 1)
            keep = g.random(n) < sstep(.25, .8, cv); b0, P0, r0 = b0[keep], P0[keep], r0[keep]; m = 160; N = len(b0) * m; sz = np.repeat(np.clip(r0 / 200, .12, 1.2), m); b = np.repeat(b0, m) + g.normal(0, .12, N)
            s.sets.append(Drops(b, np.repeat(P0, m, 0) + g.normal(0, 1, (N, 3)) * np.array([1.2, 2.2, .25]) * sz[:, None] + [0, 0, .5], np.stack([g.normal(9, 2, N), g.normal(3, 1.2, N), g.normal(2.4, 1, N)], 1), np.full(N, .5), np.where(g.random(N) < .4, 4.5, 1.2), g.uniform(.5, 1.7, N), .0040 * sz ** 1.6 * g.lognormal(0, .8, N), .7 * np.ones(N)))
        print("SPRAY drops", [len(q.b) for q in s.sets], flush=True)
    def layers(s, f, W0, H0, pad):
        "(L, H, W, 4) premultiplied light and cover; depths"
        W, H = W0 + 2 * pad, H0 + 2 * pad; sh = s.sh; t = f / 24; c = sh.cam(f); at, to = np.array(c["at"]), np.array(c["to"]); ax = to - at; ax /= np.linalg.norm(ax); R = kit.look(c["at"], c["to"], roll=c["roll"]).to_matrix() if False else None
        from mathutils import Quaternion
        M = np.array(Quaternion(kit.look(c["at"], c["to"], roll=c["roll"])).to_matrix()); X, Y = M[:, 0], M[:, 1]; Z = -M[:, 2]; ds = float((np.array(c["focus_at"]) - at) @ Z); dep = np.array([ds * .10, ds * .24, ds * .46, ds * .70, ds - 26, ds - 11, ds + 3, ds + 17, ds + 34, ds + 56, ds + 90, ds + 150]); L = len(dep); k = c["focal"] / 36 * W0
        lo = 4; h, w = H // lo + 3, W // lo + 3; sub = np.arange(5) / 10 if s.v.on("mblur") else (0.,); g = np.random.default_rng(f); ia, ib, ra, rl = [], [], [], []
        for q in s.sets if s.on else ():                                            # the shutter is open for half a frame: each drop at five of its moments, its place in pixel and depth by lot
            p0, v, area, _ = q.at(t, s.wind); z = (p0 - at) @ Z; ok = z > 6; p0, v, area, z = p0[ok].astype(F), v[ok].astype(F), area[ok], z[ok]
            if not len(z): continue
            li = s.light(p0, t); rho = (area / (z / k) ** 2 / len(sub) * np.minimum(1, z / 30)).astype(F); lay = np.minimum((np.interp(z, dep, np.arange(L)) + g.random(len(z), F)).astype(np.int64), L - 1); d0 = p0 - at.astype(F); x0, y0, dx, dy, dz = d0 @ X.astype(F), d0 @ Y.astype(F), v @ X.astype(F) / 24, v @ Y.astype(F) / 24, v @ Z.astype(F) / 24; j = g.random(len(z), F) * .1 * (len(sub) > 1)
            for e in sub:
                e = e + j; zz = np.maximum(z + dz * e, 3.); x, y = W / 2 + (x0 + dx * e) / zz * k + g.random(len(z), F), H / 2 + (y0 + dy * e) / zz * k + g.random(len(z), F); ok = (x > 0) & (x < W) & (y > 0) & (y < H); xi, yi, l_ = x[ok].astype(np.int64), y[ok].astype(np.int64), lay[ok]
                ia.append((l_ * H + yi) * W + xi); ib.append((l_ * h + yi // lo) * w + xi // lo); ra.append(rho[ok]); rl.append((rho * li)[ok])
        A, B = np.zeros((2, L, H, W), F), np.zeros((2, L, h, w), F)
        if ia:
            ia, ib = np.concatenate(ia), np.concatenate(ib)
            for c_, r in enumerate((np.concatenate(ra), np.concatenate(rl))): fine = .45 * s.v.on("drops"); A[c_] = fine * np.bincount(ia, r, L * H * W).reshape(L, H, W); B[c_] = (1 - fine) / lo ** 2 * np.bincount(ib, r, L * h * w).reshape(L, h, w)
        for _ in range((3 if s.v.on("drops") else 30) if s.on else 0): B = .25 * (np.roll(B, 1, -1) + np.roll(B, -1, -1)) + .5 * B; B = .25 * (np.roll(B, 1, -2) + np.roll(B, -1, -2)) + .5 * B
        yi, xi = np.arange(H) / lo, np.arange(W) / lo; y0, x0 = yi.astype(int), xi.astype(int); fy, fx = (yi - y0)[:, None].astype(F), (xi - x0).astype(F); y1, x1 = np.minimum(y0 + 1, h - 1), np.minimum(x0 + 1, w - 1); up = lambda a: (a[..., y0, :][..., x0] * (1 - fx) + a[..., y0, :][..., x1] * fx) * (1 - fy) + (a[..., y1, :][..., x0] * (1 - fx) + a[..., y1, :][..., x1] * fx) * fy
        if s.mist:                                                                  # mist: torn sheets low over the water, carried by the wind
            gy, gx = np.mgrid[0:h, 0:w] * float(lo)
            for l in range(1, L):
                P = at + (Z + X * ((gx - W / 2) / k)[..., None] + Y * ((gy - H / 2) / k)[..., None]) * dep[l]; q = P - np.array(s.wind) * .55 * t; low = P[..., 2] - (-24 + .13 * np.maximum(0, -(P[..., 0] - at[0]) - 60)); n = fnoise(q[..., 0] / 30 + l, (q[..., 2] * 1.7 + q[..., 1] * .4) / 17, 300, 4) + .35 * fnoise(q[..., 0] / 5 + l, q[..., 2] / 3.2, 310, 3)
                r = (.40 - .32 * float(sstep(2.5, 5.5, t)) if dep[l] < ds - 20 else .24) * sstep(.02, .85, n) * np.exp(-np.maximum(low, 0) / 11.) * (dep[l] > 50); B[0, l] += (r).astype(F); B[1, l] += (r * s.light(P.reshape(-1, 3), t).reshape(h, w) * (.45 + 1.0 * np.exp(-((gx - W / 2 - (np.array(c['focus_at']) - at) @ X / ds * k) / (.13 * k)) ** 2))).astype(F)
        out = np.zeros((L, H, W, 4), F); tint = np.array([.62, .98, .94], F)
        for l in range(L):
            r = A[0, l] + up(B[0, l]); li = (A[1, l] + up(B[1, l])) / np.maximum(r, 1e-9); a = 1 - np.exp(-r); out[l, ..., :3] = (a * li)[..., None] * tint; out[l, ..., 3] = a
        return out, dep, (at, X, Y, Z, k)
    def light(s, p, t):
        "the light a drop sends to us: strong where the glow behind can reach it (over the wave), weak in the wave's shade; the flashes"
        import shot1 as S1
        gi = s.sh.sea.giant; x = p[:, 0]; y = p[:, 1]
        if gi: top = (gi.R + gi.peak) * gi.m(y, t); cx = gi.crest(t) + gi.wander(y, t); ray = p[:, 2] + (x - cx) * .10; clear = sstep(-13., 1., ray - top)
        else: clear = 1.
        fl = s.v.on("lightning"); return (.115 + .47 * clear) * (1 + fl * 3.2 * S1.sheet_flash(t) * (.3 + .7 * clear)) + fl * .55 * S1.cloud_flash(t)
    def at_frame(s, f, g=None):
        if not (s.on or s.mist): return
        sc = bpy.context.scene; q = sc.render.resolution_percentage / 100; W, H = int(1920 * q), int(1080 * q); im, dep, (at, X, Y, Z, k) = s.layers(f, W, H, 16); W, H = W + 32, H + 32
        if s.cards is None:
            s.cards = []
            for l in range(len(dep)):
                m = kit.Mat(f"spray{l}"); uv = m.node("TexCoord").outputs["UV"]; n = m.node("TexImage"); n.extension = "CLIP"; m.link(uv, n.inputs[0]); e = m.node("Emission"); m.link(n.outputs[0], e.inputs[0]); tr = m.node("BsdfTransparent"); m.link(m.math("SUBTRACT", 1., n.outputs[1]), tr.inputs[0]); a = m.node("AddShader"); m.link(e.outputs[0], a.inputs[0]); m.link(tr.outputs[0], a.inputs[1]); m.link(a.outputs[0], m.out.inputs[0])
                o = kit.grid_mesh(f"spray-card{l}", np.zeros((2, 2, 3)), m, uv=np.array([[[0, 0], [1, 0]], [[0, 1], [1, 1.]]])); o.visible_shadow = o.visible_diffuse = o.visible_glossy = o.visible_transmission = False; s.cards.append((o, n))
        for l, (o, n) in enumerate(s.cards):                                        # a new picture each frame: Cycles keeps the old one of a changed picture
            old = n.image; i = bpy.data.images.new(f"spray{l}-{f}", W, H, alpha=True, float_buffer=True); i.colorspace_settings.name = "Non-Color"; i.alpha_mode = "CHANNEL_PACKED"; n.image = i
            if old: bpy.data.images.remove(old)
            i.pixels.foreach_set(im[l].ravel()); i.update(); c = at + Z * dep[l]; x, y = X * dep[l] * W / 2 / k, Y * dep[l] * H / 2 / k; o.data.vertices.foreach_set("co", np.array([c - x - y, c + x - y, c - x + y, c + x + y], F).ravel()); o.data.update()
