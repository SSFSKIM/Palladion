"""The way as a small field: for each cell and step where in either painting and in the patches its paint lies, how much each counts, the colour that is to be there and the motion to the next step. A pixel asks its four cells and keeps to those that bring
the colour that is to be there. field.py <gap> cell=4 every=1 [zoom=2.5] [crop=x,y,w,h] steps=2,5.5,... -> out/field/<gap>_c<cell>_e<every>/<step>.png (the picture alone), with ideal: out/field/<gap>_ideal/<step>.png"""
import sys, os, io, zlib, time
from raw import *
opt = dict(a.split("=") for a in sys.argv[1:] if "=" in a); gaps = [a for a in sys.argv[1:] if "=" not in a]; cell, every, zoom = int(opt.get("cell", 4)), int(opt.get("every", 1)), float(opt.get("zoom", 1)); tag = opt.get("tag", "")
def paint_at(P, a, W): return F.grid_sample(P[None], torch.stack([a[0] / P.shape[2] * 2 - 1, a[1] / P.shape[1] * 2 - 1], -1)[None], mode="bicubic" if zoom > 1.01 else "bilinear", padding_mode="border", align_corners=False)[0]
class Field:
    def __init__(self, r, cell, every):
        n = len(r["g"]) - 1; self.n, self.cell, self.every = n, cell, every; self.A, self.B = r["A"], r["B"]; H, W = self.A.shape[1:]; self.H, self.W = H, W; Y, X = torch.meshgrid(torch.arange(H, device=D) + .5, torch.arange(W, device=D) + .5, indexing="ij"); G = torch.stack([X, Y]).float(); ks = list(range(0, n + 1, every)); self.ks = ks
        cy, cx = torch.meshgrid((torch.arange((H + cell - 1) // cell, device=D) + .5) * cell, (torch.arange((W + cell - 1) // cell, device=D) + .5) * cell, indexing="ij"); C = torch.stack([cx, cy]).float().clamp(max=W); self.C = C; near = lambda v: at(v.float(), C, "nearest"); soft = lambda v: at(blur(v.float(), cell / 3.2), C)
        self.patch = torch.cat([p.float() for _, p, c, _, _ in r["C"]] + [self.A * 0] * (3 - len(r["C"])), 1) if r["C"] else torch.zeros(3, H, W, device=D); rows = []
        for k in ks:
            s = k / n; e = s * s * (3 - 2 * s); wa, wb = r["wa"][k].float(), r["wb"][k].float(); have = ((torch.maximum(wa, wb) - .12) / .4).clamp(0, 1); al = (wa * (1 - e) + wb * e).clamp(min=1e-5); ka, kb = wa * (1 - e) / al * have, wb * e / al * have
            wc, mc = torch.zeros(H, W, device=D), G.clone()
            for q, (_, _, _, m, w) in enumerate(r["C"]): better = w[k].float() > wc; wc = torch.where(better, w[k].float(), wc); mc = torch.where(better[None], m[k] + torch.tensor([0., q * H], device=D)[:, None, None], mc)
            i, j = (ks[min(len(ks) - 1, ks.index(k) + 1)], ks[max(0, ks.index(k) - 1)]); f, b = G.clone(), G.clone()
            for q in range(k, i): f = f + at(r["fw"][q].float(), f)
            for q in range(k, j, -1): b = b + at(r["bw"][q].float(), b)
            rows.append(torch.cat([near(r["Ma"][k]) - C, near(ka[None]), near(r["Mb"][k]) - C, near(kb[None]), near(mc) - C, near(wc[None]), near(f - G), near(b - G), soft(r["own"][k])]))
        self.v = torch.stack(rows)  # steps x 16 x h x w: dA 2, ka, dB 2, kb, dC 2, kc, forward 2, back 2, colour 3
        q = self.v.clone(); q[:, [0, 1, 3, 4, 6, 7, 9, 10, 11, 12]] = (q[:, [0, 1, 3, 4, 6, 7, 9, 10, 11, 12]] * 8).round() / 8; q[:, [2, 5, 8]] = (q[:, [2, 5, 8]] * 15).round() / 15; q[:, 13:] = (q[:, 13:] * 63).round() / 63; self.v = q
    def size(self):
        q = self.v; u = torch.cat([(q[:, [0, 1, 3, 4, 6, 7, 9, 10, 11, 12]] * 8).round(), (q[:, [2, 5, 8]] * 15).round(), (q[:, 13:] * 63).round()], 1).short().cpu().numpy(); d = np.diff(u, axis=3, prepend=0); d = np.concatenate([d[:1], d[1:] - d[:-1]]); return zlib.compress(u.astype(np.int16).tobytes(), 9).__len__(), zlib.compress(d.astype(np.int16).tobytes(), 9).__len__(), u.size * 2
    def one(self, i, x):
        """What the field's step i says of places x (2 x h x w): their colour and how sure it is."""
        v, c = self.v[i], self.cell; h, w = v.shape[1:]; p = x / c - .5; f0 = p.floor(); t = p - f0; want = at(v[13:], x * torch.tensor([w * c / self.W * 0 + 1, 1.], device=D)[:, None, None] / torch.tensor([w * c, h * c], device=D)[:, None, None] * torch.tensor([w, h], device=D)[:, None, None]) if False else F.grid_sample(v[None, 13:], torch.stack([(x[0] / c) / w * 2 - 1, (x[1] / c) / h * 2 - 1], -1)[None], mode="bilinear", padding_mode="border", align_corners=False)[0]
        S, E, V = [], [], []
        for dy in (0, 1):
            for dx in (0, 1):
                ix, iy = (f0[0] + dx).long().clamp(0, w - 1), (f0[1] + dy).long().clamp(0, h - 1); q = v[:, iy, ix]; V.append(q); b = (t[0] if dx else 1 - t[0]) * (t[1] if dy else 1 - t[1]); col = self.mixed(q, x, .5); e = (tone(col) - tone(want)).norm(dim=0) / (want.mean(0) + .1); S.append(b); E.append(e)
        S, E, V = torch.stack(S), torch.stack(E), torch.stack(V); best = (E - .05 * S).argmin(0); ref = torch.gather(V, 0, best[None, None].expand(1, V.shape[1], -1, -1))[0]
        def alike(k): return (1 - ((V[:, k] - ref[k][None]).norm(dim=1) - 1.5).clamp(min=0) / 2.5).clamp(0, 1) * S + 1e-6
        out = ref.clone()
        for k in ([0, 1], [3, 4], [6, 7]): g = alike(k); out[k] = (V[:, k] * g[:, None]).sum(0) / g.sum(0)
        g = (alike([0, 1]) * alike([3, 4])).sqrt() + 1e-6
        for k in (2, 5, 8): out[k] = (V[:, k] * g).sum(0) / g.sum(0)
        out[13:16] = want; return self.mixed(out, x, 1.), E.amin(0)
    def mixed(self, q, x, _):
        ka, kb, kc = q[2], q[5], q[8] * (1 - (q[2] + q[5]).clamp(0, 1)); s = (ka + kb + kc).clamp(min=1e-4); own = 0
        return (paint_at(self.A, x + q[0:2], self.W) * ka + paint_at(self.B, x + q[3:5], self.W) * kb + paint_at(self.patch, x + q[6:8], self.W) * kc) / s * (s * 3).clamp(0, 1) + q[13:16] * (1 - (s * 3).clamp(0, 1))
    def at(self, k, x):
        j = min(int(k // self.every), len(self.ks) - 2); s = (k - self.ks[j]) / self.every
        if s < 1e-3: return self.one(j, x)[0]
        if s > .999: return self.one(j + 1, x)[0]
        near = lambda i, ch, p: F.grid_sample(self.v[i][None, ch], torch.stack([p[0] / (self.v.shape[3] * self.cell) * 2 - 1, p[1] / (self.v.shape[2] * self.cell) * 2 - 1], -1)[None], mode="nearest", padding_mode="border", align_corners=False)[0]
        a, b = x, x
        for _ in range(3): a = x - s * near(j, [9, 10], a); b = x - (1 - s) * near(j + 1, [11, 12], b)
        ca, ea = self.one(j, a); cb, eb = self.one(j + 1, b); wa, wb = (1 - s) * torch.exp(-ea * 6), s * torch.exp(-eb * 6); return (ca * wa + cb * wb) / (wa + wb)
if __name__ == "__main__":
    from raw import read as _r
    for d in gaps:
        r = torch.load(f"{ROOT}/raw/{d}.pt", map_location=D); f = Field(r, cell, every); a, b, raw = f.size(); print(d, "cell", cell, "every", every, "numbers", raw // 1024, "KB, packed", min(a, b) // 1024, "KB", flush=True)
        x0, y0, w, h = map(float, opt["crop"].split(",")) if "crop" in opt else (0, 0, f.W, f.H); yy, xx = torch.meshgrid((torch.arange(int(h * zoom), device=D) + .5) / zoom + y0, (torch.arange(int(w * zoom), device=D) + .5) / zoom + x0, indexing="ij"); x = torch.stack([xx, yy]); o, oi = f"{ROOT}/out/field/{d}{tag}_c{cell}_e{every}", f"{ROOT}/out/field/{d}{tag}_ideal"; [os.makedirs(q, exist_ok=True) for q in (o, oi)]
        save = lambda v, p: Image.fromarray((v.clamp(0, 1).permute(1, 2, 0) * 255).round().byte().cpu().numpy()).save(p, compress_level=1); n = f.n
        for k in map(float, opt["steps"].split(",")):
            t0 = time.time(); got = f.at(k, x); torch.cuda.synchronize(); save(got, f"{o}/{k:05.2f}.png")
            if k == int(k):
                k = int(k); s = k / n; e = s * s * (3 - 2 * s); wa, wb = (at(r[q][k].float()[None], x)[0] for q in ("wa", "wb")); have = ((torch.maximum(wa, wb) - .12) / .4).clamp(0, 1); al = (wa * (1 - e) + wb * e).clamp(min=1e-5); m = (paint_at(f.A, at(r["Ma"][k], x), f.W) * wa * (1 - e) + paint_at(f.B, at(r["Mb"][k], x), f.W) * wb * e) / al; ideal = m * have + paint_at(r["own"][k].float(), x, f.W) * (1 - have); save(ideal, f"{oi}/{k:05.2f}.png"); print("  step", k, "off the ideal by", round(float((got - ideal).abs().mean() * 255), 2), "of 255; the worst hundredth", round(float((got - ideal).abs().mean(0).flatten().kthvalue(int(got[0].numel() * .99)).values * 255), 1), flush=True)
