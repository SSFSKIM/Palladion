"""The way as pieces on nets, its edges done better: small islands go to what is round them, each piece reaches a few pixels under its neighbours, and where two of them claim a pixel, the one counts whose paint is the colour that is to be there (a picture
of cells of 8, for each step). nets2.py <guide set>/<gap>[:rife] zoom=2.5 crop=x,y,w,h steps=... [plain=1] -> out/nets/<gap>/<step>.png"""
import sys
from way import *
import way as W_
opt = dict(a.split("=") for a in sys.argv[1:] if "=" in a); zoom = float(opt.get("zoom", 1)); REACH, SMALL = 4, 400; plain = "plain" in opt
def clean(lab, k):
    """No island smaller than SMALL, no thread thinner than some 3 pixels."""
    one = torch.stack([(lab == i).float() for i in range(k)]); lab = blur(one, 1.6).argmax(0).cpu().numpy(); ids = np.zeros_like(lab); bad = np.zeros(lab.shape, bool)
    for i in range(k): l, n = N.label(lab == i); size = np.bincount(l.ravel()); bad |= (l > 0) & (size[l] < SMALL)
    if bad.any(): ix = N.distance_transform_edt(bad, return_distances=False, return_indices=True); lab = lab[tuple(ix)]
    return torch.from_numpy(lab).to(D)
class Pieces(Side):
    def __init__(self, P, frames, G):
        super().__init__(P, frames, G); k = len(self.fields)
        if not plain: self.lab = clean(self.lab, k)
        one = torch.stack([(self.lab == i).float() for i in range(k)]); self.mask = blur(one, .6); self.reach = self.mask if plain else torch.stack([blur(F.max_pool2d(m[None, None], 2 * REACH + 1, 1, REACH)[0], .8)[0] for m in one])
        # how long each place is seen, asked anew along its own piece's way and evened over some pixels inside it
        seen = [torch.ones_like(one[0])]
        for j in range(1, self.n + 1): y = G + sum(m * self.on(f, j, G) for m, f in zip(one, self.fields)); q = like(P, at(frames[j], y)); seen.append(sum(m * (blur(torch.stack([q * m, m]), 4.)[0] / blur(m[None], 4.)[0].clamp(min=1e-3)) for m in one))
        s = torch.stack(seen) > .42; s[1:-1] = s[1:-1] | s[2:] & s[:-2]; gone = (~s).float().cumsum(0) > 0; self.until = torch.where(gone.any(0), gone.float().argmax(0).float(), torch.full_like(one[0], self.n + 3.)) - .5; self.until = sum(m * (blur(self.until[None] * m, 3.)[0] / blur(m[None], 3.)[0].clamp(min=1e-3)) for m in one)
    def shown(self, j, x, want):
        """At places x: the painting's paint, how much it counts, and how far it is from the colour that is to be there."""
        P = self.P; C, A_, E = [], [], []
        for m, f, own in zip(self.reach, self.fields, self.mask):
            y = x - self.on(f, j, x)
            for _ in range(14): y = y + .7 * (x - self.on(f, j, y) - y)
            miss = (y + self.on(f, j, y) - x).norm(dim=0); a = at(m[None], y)[0] * (at(self.until[None], y)[0] - j + .5).clamp(0, 1) * (miss < 2); c = at(P, y, "bicubic"); C.append(c); A_.append(a); E.append((tone(c) - tone(want)).norm(dim=0) / (want.mean(0) + .1) + .25 * (1 - at(own[None], y)[0]))
        C, A_, E = torch.stack(C), torch.stack(A_), torch.stack(E); w = (A_ ** 3 if plain else A_ * torch.exp(-8 * (E - E.masked_fill(A_ < .3, 9).amin(0)).clamp(min=0))); s = w.sum(0).clamp(min=1e-5); return (C * w[:, None]).sum(0) / s, A_.amax(0), (E * w).sum(0) / s
if __name__ == "__main__":
    for a_ in [a for a in sys.argv[1:] if "=" not in a]:
        a_, *by = a_.split(":"); s, d = a_.split("/"); r = torch.load(f"{ROOT}/raw/{d}.pt", map_location=D); P, Q = r["A"], r["B"]; H, W = P.shape[1:]; n = len(r["g"]) - 1; Y, X = torch.meshgrid(torch.arange(H, device=D) + .5, torch.arange(W, device=D) + .5, indexing="ij"); G = torch.stack([X, Y]).float(); g = [x.float() for x in r["g"]]; own = [x.float() for x in r["own"]]
        t0 = time.time(); A, B = Pieces(P, g, G), Pieces(Q, g[::-1], G); print(d, len(A.fields), len(B.fields), "pieces;", A.size(), B.size(), round(time.time() - t0, 1), "s", flush=True)
        x0, y0, w, h = map(float, opt["crop"].split(",")) if "crop" in opt else (0, 0, W, H); yy, xx = torch.meshgrid((torch.arange(int(h * zoom), device=D) + .5) / zoom + y0, (torch.arange(int(w * zoom), device=D) + .5) / zoom + x0, indexing="ij"); x = torch.stack([xx, yy]); o = f"{ROOT}/out/nets/{d}{'_plain' if plain else ''}"; os.makedirs(o, exist_ok=True)
        for k in map(float, opt["steps"].split(",")):
            j = int(k); u = k - j; low = lambda i: F.avg_pool2d(own[i][None], 8)[0]; sm = low(j) if u < 1e-3 else low(j) * (1 - u) + low(j + 1) * u; ow = own[j] if u < 1e-3 else own[j] * (1 - u) + own[j + 1] * u; at_ = lambda v: F.grid_sample(v[None], torch.stack([x[0] / W * 2 - 1, x[1] / H * 2 - 1], -1)[None], mode="bilinear", padding_mode="border", align_corners=False)[0]; want = at_(sm)
            (ca, a, ea), (cb, b, eb) = A.shown(k, x, want), B.shown(n - k, x, want); s_ = k / n; e = s_ * s_ * (3 - 2 * s_); ka, kb = a * (1 - e), b * e
            if not plain: ka, kb = ka * torch.exp(-6 * (ea - torch.minimum(ea, eb))), kb * torch.exp(-6 * (eb - torch.minimum(ea, eb)))
            have = ((torch.maximum(a, b) - .1) / .5).clamp(0, 1); al = (ka + kb).clamp(min=1e-5); m = (ca * ka + cb * kb) / al; red = (have < .5).float(); got = m * have + at_(ow) * (1 - have); Image.fromarray((got.clamp(0, 1).permute(1, 2, 0) * 255).round().byte().cpu().numpy()).save(f"{o}/{k:05.2f}.png", compress_level=1); print("  step", k, "neither shows", round(float(red.mean()), 4), flush=True)
