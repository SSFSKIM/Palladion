"""The way itself, and no finished pictures: each of the two paintings is cut into the pieces that move as one, each piece goes on a coarse net of its own, and every place of a painting has one number, when it is handed over.
From these and the paintings alone the frames are made again; what neither shows is taken from the guide and counted. way.py <guide set>/<a>__<b>[:rife] ... -> out/way/<a>__<b>/%02d.png, way.json"""
import sys, os, io, json, zlib, time, numpy as np, torch, torch.nn.functional as F
from PIL import Image
from scipy import ndimage as N
from shots import *
torch.set_grad_enabled(False); D = "cuda"; CELL = 16
from romav2 import RoMaV2
roma = RoMaV2(); roma.apply_setting("precise"); roma.bidirectional = False
sys.path.insert(0, f"{ROOT}/Practical-RIFE"); from train_log.RIFE_HDv3 import Model
rife = Model(); rife.load_model(f"{ROOT}/Practical-RIFE/train_log", -1); rife.eval(); rife.device()
read = lambda p, box=None: torch.from_numpy(np.asarray(Image.open(p).convert("RGB"))[:, slice(*box) if box else slice(None)].copy()).to(D).permute(2, 0, 1).float() / 255
def at(f, p, mode="bilinear"): H, W = f.shape[1:]; return F.grid_sample(f[None], torch.stack([p[0] / W * 2 - 1, p[1] / H * 2 - 1], -1)[None], mode=mode, padding_mode="border", align_corners=False)[0]
def blur(x, s):
    if s > 6: k = int(s // 3); y = F.avg_pool2d(x[None], k, ceil_mode=True)[0]; return F.interpolate(blur(y, s / k)[None], x.shape[-2:], mode="bilinear", align_corners=False)[0]
    r = int(3 * s) + 1; k = torch.exp(-torch.arange(-r, r + 1, device=D).float() ** 2 / (2 * s * s)); k = k / k.sum(); n = len(x)
    x = F.conv2d(F.pad(x[None], (r, r, 0, 0), mode="replicate"), k.reshape(1, 1, 1, -1).repeat(n, 1, 1, 1), groups=n); return F.conv2d(F.pad(x, (0, 0, r, r), mode="replicate"), k.reshape(1, 1, -1, 1).repeat(n, 1, 1, 1), groups=n)[0]
tone = lambda x: torch.stack([x.mean(0), 1.5 * (x[0] - x[1]), 1.5 * (x[1] - x[2])]); box_ = lambda v, k=13: F.avg_pool2d(v[None], k, 1, k // 2, count_include_pad=False)[0]
def like(p, x):
    bp, bx = blur(p, 2.), blur(x, 2.); d = (tone(bp) - tone(bx)).norm(dim=0) / (blur(x.mean(0, keepdim=True), 6.)[0] + .07); t = 1 - ((d - .16) / .22).clamp(0, 1); lp, lx = bp.mean(0, keepdim=True), bx.mean(0, keepdim=True); mp, mx = box_(lp), box_(lx)
    vp, vx, c = box_(lp * lp) - mp * mp, box_(lx * lx) - mx * mx, box_(lp * lx) - mp * mx; fl = (.012 * (mx + .05)) ** 2 * 4; ncc = (c + fl) / ((vp + fl) * (vx + fl)).clamp(min=1e-12).sqrt(); return t * ((ncc[0] - .35) / .35).clamp(0, 1)
def filled(v, w):
    """v (.. x H x W) where w says it is known, carried on smoothly to where it isn't."""
    lv, lw = [v * w], [w]
    while min(lv[-1].shape[-2:]) > 2: lv.append(F.avg_pool2d(lv[-1], 2, ceil_mode=True)); lw.append(F.avg_pool2d(lw[-1], 2, ceil_mode=True))
    out = lv[-1] / lw[-1].clamp(min=1e-6)
    for a, b in zip(lv[-2::-1], lw[-2::-1]): up = F.interpolate(out, a.shape[-2:], mode="bilinear", align_corners=False); k = (b * 4).clamp(0, 1); out = up * (1 - k) + a / b.clamp(min=1e-6) * k
    return out
def guided(I, p, r, eps):
    """p (K x H x W) made to end where the painting I (its grey) has an edge."""
    m = lambda x: F.avg_pool2d(x[None], 2 * r + 1, 1, r, count_include_pad=False)[0]; I = I.mean(0, keepdim=True); mi, mp = m(I), m(p); a = (m(I * p) - mi * mp) / (m(I * I) - mi * mi + eps); return m(a) * I + m(mp - a * mi)
def pieces(P, X, c, G, only=None):
    """The painting's pieces and how each goes: labels (H x W), and for each a field on the coarse grid, steps x 2 x gh x gw."""
    n, H, W = len(X) - 1, *P.shape[1:]; Dp = X - G; half = lambda v: F.avg_pool2d(v, 2); w2 = half(c[:, None]); d2 = half(Dp * c[:, None]) / w2.clamp(min=1e-4); f = filled(d2, w2); edge = torch.zeros(H // 2, W // 2, device=D)
    for j in (n // 4, n // 2, 3 * n // 4, n):
        s = blur(f[j], 1.2); gx = F.pad((s[:, :, 1:] - s[:, :, :-1]).norm(dim=0), (0, 1)); gy = F.pad((s[:, 1:] - s[:, :-1]).norm(dim=0), (0, 0, 0, 1)); edge = torch.maximum(edge, torch.maximum(gx, gy) / 2)
    w2 = w2[:, 0]; js = [n // 6, n // 3, n // 2, 2 * n // 3, 5 * n // 6, n]; fd, fw = d2[js].flatten(2)[..., ::7], w2[js].flatten(1)[:, ::7]; kn = fw.sum(0) > 1.2; fd, fw = fd[..., kn], fw[:, kn]; cen = fd[..., :1].clone() * 0  # places that go alike, by all they are seen to do
    far = lambda x, y, c: ((x[..., None] - c[:, :, None]).norm(dim=1).clamp(max=60) * y[..., None]).sum(0) / (y.sum(0)[:, None] + .2)
    for _ in range(9):
        r = far(fd, fw, cen).amin(1); q = r.argsort()[int(len(r) * .985)]; cen = torch.cat([cen, fd[..., q:q + 1]], 2)
        for _ in range(12): l = far(fd, fw, cen).argmin(1); cen = torch.stack([(fd * fw[:, None] * (l == i)).sum(2) / (fw[:, None] * (l == i)).sum(2).clamp(min=1e-3) for i in range(cen.shape[2])], 2)
    l = torch.cat([far(p, q, cen).argmin(1) for p, q in zip(d2[js].flatten(2).split(60000, 2), w2[js].flatten(1).split(60000, 1))]).reshape(H // 2, W // 2); one = torch.stack([(l == i).float() for i in range(cen.shape[2])]); one = (blur(one, 2.5) == blur(one, 2.5).amax(0)).float(); one = one[one.flatten(1).sum(1) > 250]
    grid = lambda v: F.interpolate(v, (-(-H // CELL) + 1, -(-W // CELL) + 1), mode="bilinear", align_corners=True); small = lambda v: blur(v, CELL / 4)
    t = torch.exp(-torch.arange(-2, 3, device=D).float() ** 2 / (2 * .8 ** 2))
    def fit(m):
        k = w2 * m[None]; e = filled(d2, k[:, None]); e = torch.stack([small(x) for x in e]); known = k.flatten(1).sum(1).clamp(min=1e-3); y = torch.zeros_like(e)
        for j in range(n + 1): ks = [(q, t[q - j + 2] * known[q]) for q in range(max(0, j - 2), min(n, j + 2) + 1)]; y[j] = sum(e[q] * a for q, a in ks) / sum(a for _, a in ks)
        y[0] = 0; return grid(y)
    full = lambda g: F.interpolate(g, (H // 2, W // 2), mode="bicubic", align_corners=True)
    I2 = half(P[None])[0]
    for _ in range(4):
        fields = [fit(m) for m in one]; cost = []
        for g, m in zip(fields, one): r = (full(g) - d2).norm(dim=1).clamp(max=24); near = blur(m[None], 12.)[0]; cost.append((r * w2).sum(0) / (w2.sum(0) + .3) + 6 * (1 - (near * 3).clamp(0, 1)))
        cost = guided(I2, torch.stack(cost), 5, 4e-4); lab = cost.argmin(0); one = torch.stack([(lab == i).float() for i in range(len(fields))]); ok = [i for i in range(len(one)) if one[i].sum() > 250]; one = one[ok]
    fields = [fit(m) for m in one]; up = F.interpolate(cost[ok][None], (H, W), mode="bilinear", align_corners=False)[0]; lab = guided(P, up, 6, 2e-4).argmin(0); return lab, fields
class Side:
    def __init__(self, P, frames, G, only=None):
        """How a painting goes through the guide's frames, itself the first. `only`: the places of it that are wanted."""
        H, W = P.shape[1:]; roma.H_lr, roma.W_lr, roma.H_hr, roma.W_hr = 640, round(640 * W / H / 16) * 16, H, W; X, c = [G.clone()], [torch.ones(H, W, device=D)]
        for g in frames[1:]:
            r = roma.match(P[None], g[None]); w = F.interpolate(r["warp_AB"][0].permute(2, 0, 1).float()[None], (H, W), mode="bilinear", align_corners=False)[0]; o = F.interpolate(r["overlap_AB"][0].reshape(1, 1, *r["warp_AB"].shape[1:3]).float(), (H, W), mode="bilinear", align_corners=False)[0, 0]
            x = torch.stack([(w[0] + 1) * W / 2, (w[1] + 1) * H / 2]); X.append(x); c.append(o.clamp(0, 1) * like(P, at(g, x)))
        self.P, self.G, self.n = P, G, len(frames) - 1; self.lab, self.fields = pieces(P, torch.stack(X), torch.stack(c), G); mask = torch.stack([(self.lab == i).float() * (1 if only is None else only) for i in range(len(self.fields))]); self.mask = blur(mask, .6)
        seen = [torch.ones(H, W, device=D)]
        for j in range(1, self.n + 1): y = G + sum(m * self.on(f, j, G) for m, f in zip(mask, self.fields)); seen.append(blur(like(P, at(frames[j], y))[None], 2.5)[0])
        s = torch.stack(seen) > .45; s[1:-1] = s[1:-1] | s[2:] & s[:-2]; gone = (~s).float().cumsum(0) > 0; self.until = torch.where(gone.any(0), gone.float().argmax(0).float(), torch.full((H, W), self.n + 3., device=D)) - .5
        q = self.until[None]; self.until = -F.max_pool2d(-q[None], 3, 1, 1)[0, 0]
    def on(self, f, j, p):
        a = int(min(np.floor(j), self.n - 1)); g = f[a] * (1 - (j - a)) + f[a + 1] * (j - a); H, W = self.P.shape[1:]; return F.grid_sample(g[None], torch.stack([p[0] / W * 2 - 1, p[1] / H * 2 - 1], -1)[None], mode="bicubic", padding_mode="border", align_corners=True)[0]
    def shown(self, j):
        """The painting on its way after j steps, and how much of it there is at each place."""
        num, den, top = 0, 1e-6, torch.zeros_like(self.until)
        for m, f in zip(self.mask, self.fields):
            y = self.G - self.on(f, j, self.G)
            for _ in range(14): y = y + .7 * (self.G - self.on(f, j, y) - y)
            miss = (y + self.on(f, j, y) - self.G).norm(dim=0); a = at(m[None], y)[0] * (at(self.until[None], y)[0] - j + .5).clamp(0, 1) * (miss < 2); k = a ** 3; num = num + at(self.P, y, "bicubic") * k; den = den + k; top = torch.maximum(top, a)
        return num / den, top
    def size(self):
        """Bytes: the pieces' edges, when each place is handed over, the nets as columns with a weight a step (LinearTerm)."""
        b = io.BytesIO(); Image.fromarray(self.lab.byte().cpu().numpy()).save(b, "PNG", optimize=True); u = zlib.compress((self.until[::4, ::4] * 8).clamp(0, 255).round().byte().cpu().numpy().tobytes(), 9); nets = corners = 0; ks = []
        for i, f in enumerate(self.fields):
            near = F.interpolate(F.max_pool2d((self.lab == i).float()[None, None], CELL * 2 + 1, CELL, CELL), f.shape[-2:], mode="nearest")[0, 0] > 0
            v = f[:, :, near].reshape(len(f), -1).double().cpu().numpy(); U, S, V = np.linalg.svd(v, full_matrices=False); k = next(k for k in range(1, len(S) + 1) if np.abs(v - (U[:, :k] * S[:k]) @ V[:k]).max() < .75); ks.append(k); q = np.round((S[:k, None] * V[:k]) * np.abs(U[:, :k]).max(0)[:, None] * 8).astype(np.int16); nets += len(zlib.compress(np.diff(q, axis=1, prepend=0).astype(np.int16).tobytes(), 9)) + k * len(f) * 2; corners += int(near.sum())
        return dict(edges=len(b.getvalue()), hands=len(u), nets=nets, corners=corners, columns=ks, pieces=len(self.fields))
disc = lambda m: float(N.distance_transform_edt(m.cpu().numpy()).max())
if __name__ == "__main__":
    res = {}
    for a_ in sys.argv[1:]:
        a_, *by = a_.split(":"); s, d = a_.split("/"); shot = s.split("_")[0]; box = dict(wipe=(0, 1024), girl=(640, 1536))[shot[:4]]; W, H = box[1] - box[0], 864; Y, Xx = torch.meshgrid(torch.arange(H, device=D) + .5, torch.arange(W, device=D) + .5, indexing="ij"); G = torch.stack([Xx, Y]).float(); a, c = d.split("__"); P, Q = (read(f"{ROOT}/comp/{n}.png", box) for n in (a, c)); n = 16; t0 = time.time()
        if by: pad = lambda x: F.pad(x[None], (0, -W % 64, 0, 32), mode="replicate"); fr = [P] + [rife.inference(pad(P), pad(Q), j / n, 1.0)[0, :, :H, :W].clamp(0, 1) for j in range(1, n)] + [Q]
        else: fr = [P] + [read(f"{ROOT}/guide/{s}/{d}/{j:02d}.png") for j in range(1, n)] + [Q]
        A, B = Side(P, fr, G), Side(Q, fr[::-1], G); o = f"{ROOT}/out/way/{d}"; os.makedirs(o, exist_ok=True); rest, mix, outs, haves = [], [], [], []
        for j in range(n + 1):
            (x, ca), (y, cb) = A.shown(j), B.shown(n - j); s_ = j / n; e = s_ * s_ * (3 - 2 * s_); ka, kb = ca * (1 - e), cb * e; have = ((torch.maximum(ca, cb) - .1) / .5).clamp(0, 1); al = (ka + kb).clamp(min=1e-5); ka, kb = ka / al, kb / al; r = x * ka + y * kb
            un = torch.minimum(ka, kb) * 2 * (tone(box_(x, 7)) - tone(box_(y, 7))).norm(dim=0) / (box_(r.mean(0, keepdim=True), 21)[0] + .07) * have; near = blur(have[None], 24)[0]; off = blur((r - fr[j]) * have, 24) / near.clamp(min=.02); g = fr[j] + off * (near / .2).clamp(0, 1); out = r * have + g * (1 - have); rest.append((round(float((have < .5).float().mean()), 4), disc(have < .5))); mix.append((round(float((un > .15).float().mean()), 4), disc(un > .15)))
            outs.append((r, have, out, un)); haves.append(have)
        # what neither shows is cut out of the guide where there is most of it, and goes along on nets of its own, both ways; once more for what is still left
        left = [(h < .5).float() for h in haves]; patches, bytes_, was = [], 0, [round(float(x.mean()), 4) for x in left]
        for _ in range(3):
            j0 = max(range(n + 1), key=lambda j: float(left[j].sum())); 
            if disc(left[j0] > .5) < 6: break
            only = blur((F.max_pool2d(left[j0][None, None], 9, 1, 4)[0]), 1.)[0]; R = outs[j0][2]; fw = Side(R, fr[j0:], G, only) if n - j0 > 1 else None; bw = Side(R, fr[:j0 + 1][::-1], G, only) if j0 > 1 else None; b = io.BytesIO(); m = (only > .02).cpu().numpy(); ys, xs = np.nonzero(m); cut = np.dstack([(R.clamp(0, 1).permute(1, 2, 0) * 255).byte().cpu().numpy() * m[..., None], (only * 255).byte().cpu().numpy()])[ys.min():ys.max() + 1, xs.min():xs.max() + 1]; Image.fromarray(cut).save(b, "WEBP", quality=88, method=6); bytes_ += len(b.getvalue()) + sum(sum(v for k, v in x.size().items() if k in ("edges", "hands", "nets")) for x in (fw, bw) if x) // 3
            patches.append((j0, R, only, fw, bw)); last = None
            for j in range(n + 1):
                side, d_ = (fw, j - j0) if j > j0 else (bw, j0 - j) if j < j0 else (None, 0); x, a = (R, only) if j == j0 else side.shown(d_) if side else (R, only * 0); r, have, out, un = outs[j]; add = (1 - have) * a.clamp(0, 1); r = (r * have + x * add) / (have + add).clamp(min=1e-4); have = have + add; near = blur(have[None], 24)[0]; off = blur((r - fr[j]) * have, 24) / near.clamp(min=.02); g = fr[j] + off * (near / .2).clamp(0, 1); outs[j] = (r, have, r * have + g * (1 - have), un); left[j] = (have < .5).float()
        for j in range(n + 1): r, have, out, un = outs[j]; Image.fromarray((torch.cat([out, fr[j], torch.stack([(have < .5).float(), (un > .15).float(), ((haves[j] < .5) & (have >= .5)).float()])], 2).clamp(0, 1).permute(1, 2, 0) * 255).round().byte().cpu().numpy()).save(f"{o}/{j:02d}.png", compress_level=1)
        za, zb = A.size(), B.size(); res[d] = dict(by="interpolated" if by else "model", rest=max(rest, key=lambda v: v[1]), mix=max(mix, key=lambda v: v[1]), a=za, b=zb, bytes=sum(za[k] + zb[k] for k in ("edges", "hands", "nets")), patches=len(patches), patch_bytes=bytes_, left=(max(round(float(x.mean()), 4) for x in left), max(disc(x > .5) for x in left)))
        for i, S_ in enumerate((A, B)): Image.fromarray((S_.lab * 16).byte().cpu().numpy()).save(f"{o}/lab{i}.png"); Image.fromarray((S_.until * 12).clamp(0, 255).byte().cpu().numpy()).save(f"{o}/until{i}.png")
        print(d, json.dumps(res[d]), round(time.time() - t0, 1), "s", flush=True); json.dump(res, open(f"{ROOT}/way.json", "w"))
