"""Between neighbouring paintings by the dense match: every place of the one goes on an arc to its place in the other, what is seen in both lies over what is covered or uncovered, and the paint goes over in register.
carry.py wipe|girl [keys] [f0:f1] [tag=..] [exchange=..]  -> out/<shot>_carry[_keys]/"""
import sys, os, time, numpy as np, torch, torch.nn.functional as F
from shots import *
from PIL import Image
torch.set_grad_enabled(False); D = "cuda" if torch.cuda.is_available() else "cpu"; W, H = 1536, 864
shot, *more = sys.argv[1:]; only = "keys" in more; opt = dict(a.split("=") for a in more if "=" in a); span = next((a for a in more if ":" in a), None)
b = beats(shot, not only); end = SHOTS[shot][1]; out = f"{ROOT}/out/{shot}_carry{'_keys' if only else ''}{opt.get('tag', '')}"; os.makedirs(out, exist_ok=True)
gy, gx = torch.meshgrid(torch.arange(H, device=D, dtype=torch.float32) + .5, torch.arange(W, device=D, dtype=torch.float32) + .5, indexing="ij"); G = torch.stack([gx, gy])
paint = {}
def image(n):
    if n not in paint: paint[n] = torch.from_numpy(np.asarray(Image.open(f"{ROOT}/comp/{n}.png").convert("RGB")).copy()).to(D).permute(2, 0, 1).float()[None] / 255
    return paint[n]
def at(field, p, mode="bilinear"): return F.grid_sample(field[None] if field.dim() == 3 else field, torch.stack([p[0] / W * 2 - 1, p[1] / H * 2 - 1], -1)[None], mode=mode, padding_mode="border", align_corners=False)[0]
def lab(im): im = F.avg_pool2d(im, 5, 1, 2)[0]; l = im.mean(0); return torch.stack([l * 1.0, (im[0] - im[1]) * 1.6, (im[1] - im[2]) * 1.6])
def match(a, c):
    """Places of a in c, on every pixel, how sure, and whether both ways agree."""
    p = f"{ROOT}/match/{a}__{c}.npz"; z, k = (np.load(p), ("AB", "BA")) if os.path.exists(p) else (np.load(f"{ROOT}/match/{c}__{a}.npz"), ("BA", "AB"))
    up = lambda v: F.interpolate(torch.from_numpy(v.astype(np.float32)).to(D)[None], (H, W), mode="bilinear", align_corners=False)[0]
    return [(up(z[w]), up(z["sure" + w][None])[0]) for w in k]
S = 6  # the coarse grid on which motion is filled in and turned
def coarse(v): return F.avg_pool2d(v[None], S)[0]
def fill(M, good, col):
    """The motion of what has no partner: that of what is near and of its colour. And how far the place turns, by its surroundings of the same motion."""
    g = coarse(good[None].float())[0]; m = coarse(M * good) / g.clamp(min=1e-3); c = coarse(col); h, w = g.shape
    xy = coarse(G); ok = (g > .6).flatten(); X = xy.flatten(1).T; V = m.flatten(1).T; C = c.flatten(1).T
    Xk, Vk, Ck = X[ok], V[ok], C[ok]; full, turn = torch.zeros_like(V), torch.zeros(len(X), device=D)
    for i in range(0, len(X), 1024):
        x, cc = X[i:i + 1024], C[i:i + 1024]
        d = torch.cdist(x, Xk) ** 2; dc = torch.cdist(cc, Ck) ** 2
        lw = -d / (2 * 45. ** 2) - dc / (2 * .07 ** 2); wgt = torch.softmax(lw, 1); v = wgt @ Vk
        full[i:i + 1024] = v
        mine = torch.where(ok[i:i + 1024, None], V[i:i + 1024], v)
        # turned as what goes with it: a rigid fit over 30 px of what moves alike
        lw = -d / (2 * 26. ** 2) - (torch.cdist(mine, Vk) / 26) ** 2 / 2; wgt = torch.exp(lw) + 1e-9; s = wgt.sum(1, keepdim=True)
        mx, mv = wgt @ Xk / s, wgt @ Vk / s; q = Xk; r = Xk + Vk
        sxx = wgt @ (q * r).sum(1, keepdim=True) / s - (mx * (mx + mv)).sum(1, keepdim=True)
        cr = wgt @ (q[:, :1] * r[:, 1:] - q[:, 1:] * r[:, :1]) / s - (mx[:, :1] * (mx + mv)[:, 1:] - mx[:, 1:] * (mx + mv)[:, :1])
        turn[i:i + 1024] = torch.atan2(cr, sxx)[:, 0]
    up = lambda v: F.interpolate(v.T.reshape(1, -1, h, w), (H, W), mode="bicubic" if v.shape[1] > 2 else "bilinear", align_corners=False)[0]
    return up(full), up(turn[:, None])[0]
def side(a, c):
    (f, sure), (r, _) = match(a, c)
    M = f - G; back = at(r - G, f) + M; good = (back.norm(dim=0) < 3 + .06 * M.norm(dim=0)) & (sure > .02)
    if shot == "girl": pass
    good = (F.avg_pool2d(good[None, None].float(), 5, 1, 2)[0, 0] > .72) & good
    filled, turn = fill(M, good, lab(image(a)))
    return dict(M=torch.where(good, M, filled), turn=turn, good=good, name=a)
cache = {}
def gap(a, c):
    if (a, c) not in cache: cache.clear() if len(cache) > 3 else None; cache[a, c] = side(a, c), side(c, a)
    return cache[a, c]
def arc(M, turn, s):
    """How far along its way: an arc that turns by `turn` in all."""
    h = torch.where(turn.abs() < 1e-3, torch.full_like(turn, 1e-3), turn) / 2; k = torch.sin(s * 2 * h / 2 * 1.0) / torch.sin(h); t = -(1 - s) * h
    co, si = torch.cos(t), torch.sin(t); return torch.stack([k * (co * M[0] - si * M[1]), k * (si * M[0] + co * M[1])])
def splat(p, keep, z, src, area):
    """The places src of a painting that are seen where p lands: nearest first; and how much of each pixel they cover."""
    x, y = p[0][keep] - .5, p[1][keep] - .5; x0, y0 = x.floor(), y.floor(); fx, fy = x - x0, y - y0; zz = z[keep]; S_ = src[:, keep]; ar = area[keep]
    n = H * W; top = torch.full((n,), -1e9, device=D); acc = torch.zeros(4, n, device=D)
    corners = []
    for dx in (0, 1):
        for dy in (0, 1):
            xi, yi = (x0 + dx).long(), (y0 + dy).long(); w = (fx if dx else 1 - fx) * (fy if dy else 1 - fy); on = (xi >= 0) & (xi < W) & (yi >= 0) & (yi < H) & (w > 1e-4)
            i = yi[on] * W + xi[on]; corners.append((i, w[on], on)); top.scatter_reduce_(0, i[w[on] > .2], zz[on][w[on] > .2], "amax")
    for i, w, on in corners:
        front = zz[on] > top[i] - 10 - .25 * top[i].clamp(min=0); i, w = i[front], w[front]; a = ar[on][front]
        acc[0].index_add_(0, i, w * a); acc[3].index_add_(0, i, w); acc[1].index_add_(0, i, w * S_[0][on][front]); acc[2].index_add_(0, i, w * S_[1][on][front])
    cov = acc[0].reshape(H, W); s = (acc[1:3] / acc[3].clamp(min=1e-6)).reshape(2, H, W); return s, cov.clamp(0, 1), acc[3].reshape(H, W) > 1e-3
def grow(s, have, n=2):
    """Small gaps between places take those of their neighbours."""
    for _ in range(n):
        h = have[None, None].float(); a = F.avg_pool2d(h, 3, 1, 1)[0, 0]; v = F.avg_pool2d((s * have)[None], 3, 1, 1)[0] / a.clamp(min=1e-6)
        s = torch.where(have, s, v); have = have | (a > .34)
    return s, have
def area(M, turn, s):
    p = G + arc(M, turn, s); dx = p[:, :, 2:] - p[:, :, :-2]; dy = p[:, 2:] - p[:, :-2]; dx = F.pad(dx[None], (1, 1, 0, 0), mode="replicate")[0] / 2; dy = F.pad(dy[None], (0, 0, 1, 1), mode="replicate")[0] / 2
    return p, (dx[0] * dy[1] - dx[1] * dy[0]).abs().clamp(.05, 4)
def frame(a, c, s):
    A, B = gap(a, c); lay = {}
    rel = lambda d: d["M"].norm(dim=0)
    for k, d, t in (("a", A, s), ("b", B, 1 - s)):
        p, ar = area(d["M"], d["turn"], t)
        for part, keep in (("v", d["good"]), ("o", ~d["good"])):
            src, cov, have = splat(p, keep, rel(d), G, ar); src, have = grow(src, have, 2); lay[k + part] = at(image(d["name"]), src, "bicubic"), (F.max_pool2d(-F.max_pool2d(-cov[None, None], 3, 1, 1), 3, 1, 1)[0, 0] if False else torch.maximum(cov, F.max_pool2d(-F.max_pool2d(-cov[None, None], 3, 1, 1), 3, 1, 1)[0, 0])) * have
    e = s * s * (3 - 2 * s)
    (va, ca), (vb, cb), (oa, da), (ob, db) = (lay[k] for k in ("av", "bv", "ao", "bo"))
    wa, wb = (1 - e) * ca, e * cb; seen = torch.maximum(ca * (1 - e) + cb * e, torch.minimum(ca, cb)); seen = torch.where(torch.maximum(ca, cb) > .98, torch.maximum(ca, cb), seen); top = mix(va, vb, wa, wb)
    qa, qb = (1 - e) * da + 1e-4 * da, e * db + 1e-4 * db; low = (oa * qa + ob * qb) / (qa + qb).clamp(min=1e-6); have = (qa + qb) > 1e-5
    low = torch.where(have, low, (image(a)[0] * (1 - e) + image(c)[0] * e))
    return top * seen + low * (1 - seen), lay
def blur(x, s=3.):
    r = int(3 * s); k = torch.exp(-torch.arange(-r, r + 1, device=D, dtype=torch.float32) ** 2 / (2 * s * s)); k = k / k.sum(); n = x.shape[0]
    x = F.conv2d(F.pad(x[None], (r, r, 0, 0), mode="reflect"), k.reshape(1, 1, 1, -1).repeat(n, 1, 1, 1), groups=n); return F.conv2d(F.pad(x, (0, 0, r, r), mode="reflect"), k.reshape(1, 1, -1, 1).repeat(n, 1, 1, 1), groups=n)[0]
def mix(x, y, wx, wy):
    """Two paintings that lie in register: their tones go over into one another, and the strokes keep their strength on the way."""
    n = (wx + wy).clamp(min=1e-5); wx, wy = wx / n, wy / n; m = x * wx + y * wy
    if opt.get("strokes", "1") == "0": return m
    bx, by = blur(x), blur(y); hx, hy = x - bx, y - by; hm = hx * wx + hy * wy
    ex, ey, em = (blur((h * h).mean(0, keepdim=True), 4.) for h in (hx, hy, hm)); want = ex.sqrt() * wx + ey.sqrt() * wy
    return m - hm + hm * (want / em.sqrt().clamp(min=2e-3)).clamp(1, 1.8)
if __name__ == "__main__":
    t0 = time.time(); fs = range(int(np.ceil(end * 60 - 1e-6))); fs = range(*map(int, span.split(":"))) if span else fs
    for f in fs:
        t = f / 60; i = max(j for j, (s, _) in enumerate(b) if s <= t + 1e-6); a = b[i]; c = b[i + 1] if i + 1 < len(b) else a
        s = 0 if c[0] <= a[0] else (t - a[0]) / (c[0] - a[0])
        r = image(a[1])[0] if a[1] == c[1] or s < 1e-3 else frame(a[1], c[1], s)[0]
        Image.fromarray((r.clamp(0, 1).permute(1, 2, 0) * 255).round().byte().cpu().numpy()).save(f"{out}/{f:04d}.png", compress_level=1)
    print(shot, len(fs), "frames", round(time.time() - t0, 1), "s", round(torch.cuda.max_memory_allocated() / 1e9, 1) if D == "cuda" else "", "GB")
