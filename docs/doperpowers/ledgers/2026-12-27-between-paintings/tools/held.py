"""The way as it is kept: a few steps, evenly apart by how far the fastest things go; at each, for cells of `cell` pixels, 20 bytes: where in two of (first painting, second painting, patches) the cell's paint lies (4 x 16 bits, 16ths of a pixel, from the
cell's own place), where the cell goes to by the next step, and where the other thing goes that passes over it meanwhile (4 x 16), how much each of the two counts (2 x 4) and which they are (2 x 2), and the colour that is to be there (5, 6, 5 bits). Tiles of 8 x 8 cells where nothing moves are left out.
held.py <gap> cell=4 [far=24] [zoom=2.5] [crop=x,y,w,h] steps=2,5.5,... (in the guide's steps) -> out/held/<gap>_c<cell>/<step>.png beside out/held/<gap>_ideal/, and out/held/<gap>_c<cell>.npz"""
import sys, os, zlib, time
from raw import *
from scipy import ndimage
TILE = 8
def steps_of(r, far):
    """The guide's steps that are kept, and the share of the way at which each of the guide's lies."""
    n = len(r["g"]) - 1; q = r["fw"][:n].float().norm(dim=1).flatten(1); fast = [0.] + [float(v.kthvalue(int(len(v) * .995)).values) for v in q]; cum = np.cumsum(fast); keep = [0]
    while keep[-1] < n:
        l = keep[-1]; k = max([j for j in range(l + 1, n + 1) if cum[j] - cum[l] <= far] or [l + 1])
        if k < n and cum[k] - cum[l] < 4: k += 1
        keep.append(k)
    if len(keep) > 2 and cum[n] - cum[keep[-2]] < 4: keep.pop(-2)
    cum = cum + np.arange(n + 1) * .02; return keep, cum / cum[-1]
def lay(masks, across, step=8):
    """Lays pieces, masks on a grid of `step` pixels, into a strip `across` pixels wide without overlap, the largest first: the place of each, and the strip's height."""
    from scipy.signal import fftconvolve
    W = across // step; full = np.zeros((sum(m.shape[0] for m in masks) + 1, W), np.float32); put = [None] * len(masks)
    for i in sorted(range(len(masks)), key=lambda i: -masks[i].sum()):
        m = masks[i].astype(np.float32); free = fftconvolve(full, m[::-1, ::-1], mode="valid") < .5; y, x = np.argwhere(free)[0]; full[y:y + m.shape[0], x:x + m.shape[1]] += m; put[i] = (int(x) * step, int(y) * step)
    return put, max([put[i][1] + masks[i].shape[0] * step for i in range(len(masks))] or [step])
def patches(r, used):
    """The patches cut out and laid side by side: the picture, and for each where a place of its frame lies in it. `used`: of each, which of its pixels a cell asks for."""
    W = r["A"].shape[2]; masks, of = [], []
    for i, (_, p, cut, _, _) in enumerate(r["C"]):
        u = F.max_pool2d((used[i] & (cut > .02)).float()[None, None], 25, 1, 12); u = F.max_pool2d(F.pad(u, (0, -W % 8, 0, -p.shape[1] % 8)), 8)[0, 0].cpu().numpy() > 0; lab, m = ndimage.label(u, np.ones((3, 3)))
        for q, sl in enumerate(ndimage.find_objects(lab)): masks.append(lab[sl] == q + 1); of.append((i, sl[0].start * 8, sl[1].start * 8))
    put, high = lay(masks, W // 8 * 8); P = torch.zeros(3, high, W, device=D); at_ = [torch.full((2, *r["A"].shape[1:]), float("nan"), device=D) for _ in r["C"]]
    for (x, y), m, (i, y0, x0) in zip(put, masks, of):
        big = torch.from_numpy(np.kron(m, np.ones((8, 8), bool))).to(D); hh, ww = min(big.shape[0], P.shape[1] - y, r["A"].shape[1] - y0), min(big.shape[1], W - x0, W - x); big = big[:hh, :ww]
        P[:, y:y + hh, x:x + ww] = torch.where(big[None], r["C"][i][1][:, y0:y0 + hh, x0:x0 + ww].float(), P[:, y:y + hh, x:x + ww]); t = at_[i][:, y0:y0 + hh, x0:x0 + ww]; at_[i][:, y0:y0 + hh, x0:x0 + ww] = torch.where(big[None], torch.tensor([x - x0, y - y0], device=D).float()[:, None, None], t)
    return P, at_
def passing(own, f, b, stay, cell):
    """Of each cell its own motion to the next step, and that of the other thing that lies over it at some moment of the step, whose motion is least like it: what comes, or what is behind it. `f`, how each pixel goes, `b`, how each of the next step's goes back."""
    h, w = own.shape[1:]; best, other = torch.full((h * w,), 1.5, device=D), own.flatten(1).clone(); o = own.flatten(1); H, W = f.shape[1:]; Y, X = torch.meshgrid(torch.arange(H, device=D) + .5, torch.arange(W, device=D) + .5, indexing="ij"); G = torch.stack([X, Y]).flatten(1)
    b = torch.where(stay[None] & (b.norm(dim=0) < 1.5)[None], 0., b); most = max(float(f.norm(dim=0).flatten().kthvalue(int(H * W * .999)).values), 1.)
    for g, back in ((f.flatten(1), 0.), (-b.flatten(1), 1.)):
        for tau in np.linspace(0, 1, 2 + int(min(most, 160) / 3)):
            p = G + g * float(tau - back); ix, iy = (p[0] / cell).floor().long(), (p[1] / cell).floor().long(); ok = (ix >= 0) & (iy >= 0) & (ix < w) & (iy < h); i = (iy * w + ix)[ok]; v = g[:, ok]; key = (v - o[:, i]).norm(dim=0); got = best.scatter_reduce(0, i, key, "amax"); m = (key == got[i]) & (key > best[i]); other[:, i[m]] = v[:, m]; best = got
    return torch.cat([own, other.reshape(2, h, w)])
class Way:
    def __init__(self, r, cell=4, far=24):
        self.keep, self.share = steps_of(r, far); self.cell = cell; self.A, self.B = r["A"], r["B"]; H, W = self.A.shape[1:]; self.H, self.W = H, W; n = len(r["g"]) - 1
        h, w = (-(-H // (cell * TILE)) * TILE, -(-W // (cell * TILE)) * TILE); cy, cx = torch.meshgrid((torch.arange(h, device=D) + .5) * cell, (torch.arange(w, device=D) + .5) * cell, indexing="ij"); C = torch.stack([cx, cy]); self.h, self.w = h, w; Y, X = torch.meshgrid(torch.arange(H, device=D) + .5, torch.arange(W, device=D) + .5, indexing="ij"); G = torch.stack([X, Y])
        near = lambda v: at(v.float(), C, "nearest"); soft = lambda v: at(blur(v.float(), cell / 3.2), C); self.d, self.k, self.src, self.f, self.col, self.live = [], [], [], [], [], []; said = []; used = [torch.zeros(H, W, dtype=torch.bool, device=D) for _ in r["C"]]
        for q, k in enumerate(self.keep):
            s = float(self.share[k]); e = s * s * (3 - 2 * s); own = r["own"][k].float(); Ma, Mb = r["Ma"][k].float(), r["Mb"][k].float(); wa, wb = r["wa"][k].float(), r["wb"][k].float()
            have = ((torch.maximum(wa, wb) - .12) / .4).clamp(0, 1); al = (wa * (1 - e) + wb * e).clamp(min=1e-5); ka, kb = wa * (1 - e) / al * have, wb * e / al * have; best = at(self.A, Ma) * ka + at(self.B, Mb) * kb + own * (1 - have)
            if k in (0, n): best = self.A if k == 0 else self.B
            # where the two pictures as they lie, the one going over into the other, are what is to be there, nothing is moved
            f = G.clone(); nxt = self.keep[min(q + 1, len(self.keep) - 1)]
            for i in range(k, nxt): f = f + at(r["fw"][i].float(), f)
            f = f - G; off = lambda P: blur((P - best).abs().amax(0, keepdim=True), 2.)[0]; stay = (off(self.A * (1 - e) + self.B * e) < .022) & ((f.norm(dim=0) < 1.5) | (off(self.A) < .03) & (off(self.B) < .03)); stay = F.max_pool2d(-F.max_pool2d(-stay.float()[None, None], 3, 1, 1), 3, 1, 1)[0, 0] > 0
            Ma, Mb = torch.where(stay[None], G, Ma), torch.where(stay[None], G, Mb); ka, kb, have = torch.where(stay, 1 - e, ka), torch.where(stay, e, kb), torch.where(stay, 1., have); f = torch.where(stay[None], 0., f)
            kc, mc, wc = torch.zeros_like(wa), G.clone(), torch.full((H, W), -1, device=D)
            for i, (_, _, _, m, u) in enumerate(r["C"]): u = u[k].float(); better = u > kc; kc = torch.where(better, u, kc); mc = torch.where(better[None], m[k].float(), mc); wc = torch.where(better, i, wc)
            kc = (kc * 1.5).clamp(0, 1) * (1 - have); kc = torch.where(kc < .04, 0., kc); wc = near(wc[None].float())[0].long(); K = torch.stack([near(v[None])[0] for v in (ka, kb, kc)]); M = torch.stack([near(v - G) + C for v in (Ma, Mb, mc)]); two = K.topk(2, 0).indices.sort(0).values; asks = (two == 2).any(0) & (K[2] > 0)
            for i in range(len(used)): m = asks & (wc == i); u, v = M[2, 0][m].long().clamp(0, W - 1), M[2, 1][m].long().clamp(0, H - 1); used[i][v, u] = True
            said.append((K, M, two, wc)); b = G.clone()
            for i in range(nxt, k, -1): b = b + at(r["bw"][i].float(), b)
            self.f.append((passing(near(f), f, b - G, stay, cell) * 16).round() / 16); self.src.append(two); c = soft(best).clamp(0, 1); lv = torch.tensor([31., 63., 31.], device=D)[:, None, None]; self.col.append((c * lv).round() / lv)
            self.live.append((near(stay[None].float())[0] < .5) | ((self.f[-1][2:] - self.f[-1][:2]).abs().amax(0) > 0))
        # as they lie is right only where it was so at the step before and will be at the next: how far the one has gone over goes on between them
        m = torch.stack(self.live).float()[None, None]; m = m * (F.avg_pool3d(m, (1, 3, 3), 1, (0, 1, 1)) > .25); m = F.max_pool3d(m, (3, 3, 3), 1, 1)[0]; self.live = list((F.interpolate(F.max_pool2d(m, TILE), scale_factor=TILE)[0] > 0))
        self.P, off = patches(r, used); grain = torch.tensor([16., 16., 8.], device=D)
        for K, M, two, wc in said:
            for i, o in enumerate(off): o = at(o, M[2], "nearest"); m = (wc == i) & ~torch.isnan(o[0]); M[2] = torch.where(m[None], M[2] + torch.nan_to_num(o), M[2]); K[2] = torch.where((wc == i) & torch.isnan(o[0]), 0., K[2])
            K[2] = torch.where(wc < 0, 0., K[2]); self.k.append((torch.gather(K, 0, two) * 15).round() / 15); M = M - C[None]; g = grain[two][:, None]; self.d.append((torch.gather(M, 0, two[:, None].expand(-1, 2, -1, -1)) * g).round().clamp(-32768, 32767) / g)
        for n_ in ("d", "k", "src", "f", "col", "live"): setattr(self, n_, torch.stack(getattr(self, n_)))
        self.s = [float(self.share[k]) for k in self.keep]; self.grain = grain
    def pack(self):
        """The tiles that move as bytes, and which tile lies where."""
        n = len(self.keep); d = (self.d * self.grain[self.src][:, :, None]).round().short(); f = (self.f * 16).round().short(); k = (self.k * 15).round().int(); lv = torch.tensor([31., 63., 31.], device=D)[None, :, None, None]; c = (self.col * lv).round().int()
        w = torch.stack([d[:, 0, 0], d[:, 0, 1], d[:, 1, 0], d[:, 1, 1], f[:, 0], f[:, 1], f[:, 2], f[:, 3], (k[:, 0] | k[:, 1] << 4 | self.src[:, 0].int() << 8 | self.src[:, 1].int() << 10 | 15 << 12).to(torch.int32).short(), (c[:, 0] << 11 | c[:, 1] << 5 | c[:, 2]).to(torch.int32).short()], 1).cpu().numpy()
        live = self.live[:, ::TILE, ::TILE].cpu().numpy(); t = w.reshape(n, 10, self.h // TILE, TILE, self.w // TILE, TILE).transpose(0, 2, 4, 1, 3, 5)[live]; index = np.zeros(live.shape, np.uint16); index[live] = np.arange(1, live.sum() + 1); return t, index
    def painted(self, x, src, d, k, col):
        kind = "bicubic" if self.zoom > 1.01 else "bilinear"; out = 0; tot = k.sum(0)
        for i in (0, 1):
            p = x + d[i]
            for j, P in enumerate((self.A, self.B, self.P)):
                m = (src[i] == j) & (k[i] > 0)
                if m.any(): out = out + at(P, p, kind) * (k[i] * m)
        s = tot.clamp(min=1e-4); g = (tot * 3).clamp(0, 1); return out / s * g + col * (1 - g) if torch.is_tensor(out) else col
    def one(self, j, x, e):
        """What step j says of the places x: their colour, and how far that is from the colour that is to be there."""
        p = x / self.cell - .5; f0 = p.floor(); t = p - f0; V = []
        for dy in (0, 1):
            for dx in (0, 1):
                ix, iy = (f0[0] + dx).long().clamp(0, self.w - 1), (f0[1] + dy).long().clamp(0, self.h - 1); V.append(((t[0] if dx else 1 - t[0]) * (t[1] if dy else 1 - t[1]), self.src[j][:, iy, ix], self.d[j][:, :, iy, ix], self.k[j][:, iy, ix], self.col[j][:, iy, ix], self.live[j][iy, ix]))
        S = torch.stack([v[0] for v in V]); want = sum(v[0] * v[4] for v in V); cols = torch.stack([self.painted(x, v[1], v[2], v[3], v[4]) for v in V]); err = (torch.stack([tone(c) for c in cols]) - tone(want)[None]).norm(dim=1) / (want.mean(0) + .1); b = (err - .05 * S).argmin(0)
        pick = lambda i: torch.gather(torch.stack([v[i] for v in V]), 0, b.expand(1, *V[0][i].shape))[0]; src, d, k, c0 = pick(1), pick(2), pick(3), torch.gather(cols, 0, b.expand(1, 3, *b.shape))[0]
        tot = 1e-6; dd = kk = cc = 0; rest = 0; rs = 0
        for i, v in enumerate(V):
            same = (v[1] == src).all(0); a = ((1 - ((v[2] - d).norm(dim=1) - 1.5).clamp(min=0) / 2.5).clamp(0, 1) + (k == 0) * (v[3] == 0)).clamp(0, 1).amin(0) * (1 - ((v[3] - k).abs().amax(0) - .2) / .25).clamp(0, 1) * same * v[0]; a = torch.where(b == i, v[0].clamp(min=1e-3), a); tot = tot + a; dd = dd + v[2] * a; kk = kk + v[3] * a; u = (v[0] - a).clamp(min=0) * (1 - (cols[i] - c0).norm(dim=0) * 6 / (c0.mean(0) + .1)).clamp(0, 1); rest = rest + cols[i] * u; rs = rs + u
        ix, iy = [torch.gather(torch.stack([(f0[c_] + (q_ if c_ else q_)).long().clamp(0, (self.w, self.h)[c_] - 1) for q_ in ((0, 1, 0, 1) if c_ == 0 else (0, 0, 1, 1))]), 0, b[None])[0] for c_ in (0, 1)]; self.went = self.f[j][:2, iy, ix]
        out = (self.painted(x, src, dd / tot, kk / tot, want) * tot + rest) / (tot + rs); still = ~torch.stack([v[5] for v in V]).all(0); plain = at(self.A, x, "bicubic" if self.zoom > 1.01 else "bilinear") * (1 - e) + at(self.B, x, "bicubic" if self.zoom > 1.01 else "bilinear") * e
        return torch.where(still[None], plain, out), torch.where(still, 0., err.amin(0))
    def at(self, s, x):
        e = s * s * (3 - 2 * s); j = max(0, min(len(self.s) - 2, int(np.searchsorted(self.s, s, "right")) - 1)); t = (s - self.s[j]) / (self.s[j + 1] - self.s[j])
        if t < 1e-3: return self.one(j, x, e)[0]
        if t > .999: return self.one(j + 1, x, e)[0]
        W1, H1 = self.w - 1, self.h - 1
        def goes(p, even=False, both=False):
            """How the cell at a place goes by the next step; even: mixed with those round it that go as it does; both: and what else passes there."""
            ix, iy = (p[0] / self.cell).long().clamp(0, W1), (p[1] / self.cell).long().clamp(0, H1); g = self.f[j][:, iy, ix]
            if not even: return g if both else g[:2]
            g = g[:2]; q = p / self.cell - .5; f0 = q.floor(); t_ = q - f0; tot = 1e-6; sm = 0
            for dy in (0, 1):
                for dx in (0, 1): v = self.f[j][:2, (f0[1] + dy).long().clamp(0, H1), (f0[0] + dx).long().clamp(0, W1)]; w = (t_[0] if dx else 1 - t_[0]) * (t_[1] if dy else 1 - t_[1]) * (1 - ((v - g).norm(dim=0) - 1.5) / 1.5).clamp(0, 1) + 1e-6; sm = sm + v * w; tot = tot + w
            return sm / tot
        two = goes(x, both=True)
        best, out = torch.full_like(x[0], -9.), 0
        for g in (two[:2], two[2:]):
            for _ in range(2): near_ = goes(x - t * g, True); g = torch.where(((near_ - g).norm(dim=0) < 2 + .35 * g.norm(dim=0))[None], near_, g)
            a = x - t * g; ca, ea = self.one(j, a, e); there = (self.went - g).norm(dim=0) < 3; cb, eb = self.one(j + 1, a + g, e); m = ((tone(ca) - tone(cb)).norm(dim=0) / (ca.mean(0) + .1) * 3).clamp(0, 1); wa, wb = (1 - t) * torch.exp(-ea * 6), t * torch.exp(-eb * 6); u = wb / (wa + wb)
            u = torch.where(there, u * (1 - m), 1.); v = ca * (1 - u) + cb * u; quick = g.norm(dim=0) * .002; score = torch.where(there, 2 - m + quick, -quick); better = score > best; out = torch.where(better[None], v, out if torch.is_tensor(out) else v); best = torch.maximum(best, score)
        return out
if __name__ == "__main__":
    opt = dict(a.split("=") for a in sys.argv[1:] if "=" in a); gaps = [a for a in sys.argv[1:] if "=" not in a]; cell, zoom, far = int(opt.get("cell", 4)), float(opt.get("zoom", 1)), float(opt.get("far", 24))
    for d in gaps:
        r = torch.load(f"{ROOT}/raw/{d}.pt", map_location=D); f = Way(r, cell, far); f.zoom = zoom; t, ix = f.pack(); raw_ = t.nbytes + ix.nbytes; dl = np.diff(t.astype(np.int32), axis=-1, prepend=0).astype(np.int16)
        print(d, "cells of", cell, "steps kept", f.keep, "at", np.round(f.s, 2), "tiles", len(t), "of", ix.size, "bytes", raw_ // 1024, "KB, packed", min(len(zlib.compress(q.tobytes(), 9)) for q in (t, dl)) // 1024, "KB; patches", tuple(f.P.shape[1:]), flush=True)
        o, oi = f"{ROOT}/out/held/{d}{opt.get('tag', '')}_c{cell}", f"{ROOT}/out/held/{d}_ideal"; [os.makedirs(q, exist_ok=True) for q in (o, oi)]; u8 = lambda v: (v.clamp(0, 1).permute(1, 2, 0) * 255).round().byte().cpu().numpy(); np.savez(o + ".npz", tiles=t, index=ix, at=np.array(f.s), a=u8(f.A), b=u8(f.B), p=u8(f.P), cell=cell)
        x0, y0, w, h = map(float, opt["crop"].split(",")) if "crop" in opt else (0, 0, f.W, f.H); yy, xx = torch.meshgrid((torch.arange(int(h * zoom), device=D) + .5) / zoom + y0, (torch.arange(int(w * zoom), device=D) + .5) / zoom + x0, indexing="ij"); x = torch.stack([xx, yy]); save = lambda v, p: Image.fromarray(u8(v)).save(p, compress_level=1); n = len(r["g"]) - 1; kind = "bicubic" if zoom > 1.01 else "bilinear"
        for q in ([float(v) for v in opt["at"].split(",")] if "at" in opt else []): save(f.at(q, x), f"{o}/{q:05.2f}.png")
        # held against every frame of the guide, those that are kept and those that lie between
        for k in range(1, n) if "frames" in opt else []:
            s = float(f.share[k]); got = f.at(s, x); e = s * s * (3 - 2 * s); wa, wb = (at(r[q][k].float()[None], x)[0] for q in ("wa", "wb")); have = ((torch.maximum(wa, wb) - .12) / .4).clamp(0, 1); al = (wa * (1 - e) + wb * e).clamp(min=1e-5); m = (at(f.A, at(r["Ma"][k].float(), x), kind) * wa * (1 - e) + at(f.B, at(r["Mb"][k].float(), x), kind) * wb * e) / al; ideal = m * have + at(r["own"][k].float(), x, kind) * (1 - have); save(ideal, f"{oi}/{k:02d}.png"); save(got, f"{o}/f{k:02d}.png")
            v = (got - ideal).abs(); print("  frame", k, "at", round(s, 3), "kept" if k in f.keep else "    ", "off the ideal by", round(float(v.mean() * 255), 2), "of 255; the worst hundredth", round(float(v.mean(0).flatten().kthvalue(int(v[0].numel() * .99)).values * 255), 1), flush=True)
