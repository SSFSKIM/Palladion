"""What both forms are made from, once for every gap: the guide's frames, for each painting and each frame where in the painting its paint lies (smoothed along the motion) and how sure that is, the motion between frames, and patches
of what neither shows with their own places. raw.py <guide set>/<a>__<b>[:rife] ... -> raw/<a>__<b>.pt"""
import sys, os, time, numpy as np, torch, torch.nn.functional as F
from PIL import Image
from shots import *
torch.set_grad_enabled(False); D = os.environ.get("DEV", "cuda")
roma = raft = None
def models():
    global roma, raft
    from romav2 import RoMaV2
    from torchvision.models.optical_flow import raft_large, Raft_Large_Weights
    roma = RoMaV2(); roma.apply_setting("precise"); roma.bidirectional = False; raft = raft_large(weights=Raft_Large_Weights.DEFAULT).to(D).eval()
read = lambda p, box=None: torch.from_numpy(np.asarray(Image.open(p).convert("RGB"))[:, slice(*box) if box else slice(None)].copy()).to(D).permute(2, 0, 1).float() / 255
def at(f, p, mode="bilinear"): H, W = f.shape[1:]; return F.grid_sample(f[None], torch.stack([p[0] / W * 2 - 1, p[1] / H * 2 - 1], -1)[None], mode=mode, padding_mode="border", align_corners=False)[0]
def blur(x, s):
    if s > 6: k = int(s // 3); y = F.avg_pool2d(x[None], k, ceil_mode=True)[0]; return F.interpolate(blur(y, s / k)[None], x.shape[-2:], mode="bilinear", align_corners=False)[0]
    r = int(3 * s) + 1; k = torch.exp(-torch.arange(-r, r + 1, device=x.device).float() ** 2 / (2 * s * s)); k = k / k.sum(); n = len(x)
    x = F.conv2d(F.pad(x[None], (r, r, 0, 0), mode="replicate"), k.reshape(1, 1, 1, -1).repeat(n, 1, 1, 1), groups=n); return F.conv2d(F.pad(x, (0, 0, r, r), mode="replicate"), k.reshape(1, 1, -1, 1).repeat(n, 1, 1, 1), groups=n)[0]
tone = lambda x: torch.stack([x.mean(0), 1.5 * (x[0] - x[1]), 1.5 * (x[1] - x[2])]); box_ = lambda v, k=13: F.avg_pool2d(v[None], k, 1, k // 2, count_include_pad=False)[0]
def like(p, x):
    """Whether a painted place is what the guide shows there: its tone, against how bright it is there, and its pattern."""
    bp, bx = blur(p, 2.), blur(x, 2.); d = (tone(bp) - tone(bx)).norm(dim=0) / (blur(x.mean(0, keepdim=True), 6.)[0] + .07); t = 1 - ((d - .16) / .22).clamp(0, 1); lp, lx = bp.mean(0, keepdim=True), bx.mean(0, keepdim=True); mp, mx = box_(lp), box_(lx)
    vp, vx, c = box_(lp * lp) - mp * mp, box_(lx * lx) - mx * mx, box_(lp * lx) - mp * mx; fl = (.012 * (mx + .05)) ** 2 * 4; ncc = (c + fl) / ((vp + fl) * (vx + fl)).clamp(min=1e-12).sqrt(); return t * ((ncc[0] - .35) / .35).clamp(0, 1)
def match(g, p):
    H, W = g.shape[1:]; roma.H_lr, roma.W_lr, roma.H_hr, roma.W_hr = 640, round(640 * W / H / 16) * 16, H, W; r = roma.match(g[None].clamp(0, 1), p[None].clamp(0, 1)); w = r["warp_AB"][0].permute(2, 0, 1).float(); o = r["overlap_AB"][0].reshape(1, 1, *w.shape[1:]).float()
    w = F.interpolate(w[None], (H, W), mode="bilinear", align_corners=False)[0]; return torch.stack([(w[0] + 1) * W / 2, (w[1] + 1) * H / 2]), F.interpolate(o, (H, W), mode="bilinear", align_corners=False)[0, 0]
def flow(a, b): p = lambda v: F.pad(v[None] * 2 - 1, (0, -a.shape[2] % 8, 0, -a.shape[1] % 8), mode="replicate"); return raft(p(a), p(b))[-1][0][:, :a.shape[1], :a.shape[2]]
def swept(v, w, fw, bw, G, reach=2):
    n = len(v); out = []
    for j in range(n):
        s, t = v[j] * w[j], w[j].clone()
        for way, fl in ((1, fw), (-1, bw)):
            p = G.clone(); k = j
            for d in range(1, reach + 1):
                if not 0 <= k + way < n: break
                p = p + at(fl[k], p); k += way; c = at(w[k], p) * (.6 ** d); x = at(v[k], p); c = c * ((x - v[j]).norm(dim=0, keepdim=True) < 9 if len(v[j]) == 2 else 1); s = s + x * c; t = t + c
        out.append(s / t.clamp(min=1e-4))
    return out
def side(P, g, fw, bw, G):
    """Where in the picture P the paint of each frame lies, and how much it is that."""
    M, w = [], []
    for x in g: f, sure = match(x, P); M.append(f); w.append(blur((sure * like(at(P, f), x))[None], 1.5) + 1e-4)
    M = swept(M, w, fw, bw, G); q = [like(at(P, f), x) for f, x in zip(M, g)]; w = [blur(-F.max_pool2d(-(u * (v[0] * 1.6).clamp(0, 1))[None, None], 5, 1, 2)[0], 1.5) for u, v in zip(q, w)]
    steady = swept(w, [torch.ones_like(x) for x in w], fw, bw, G); return torch.stack(M), torch.stack([torch.minimum(u, v * 1.3)[0].clamp(0, 1) for u, v in zip(w, steady)])
if __name__ == "__main__":
    models(); sys.path.insert(0, f"{ROOT}/Practical-RIFE"); from train_log.RIFE_HDv3 import Model
    rife = Model(); rife.load_model(f"{ROOT}/Practical-RIFE/train_log", -1); rife.eval(); rife.device(); os.makedirs(f"{ROOT}/raw", exist_ok=True)
    for a_ in sys.argv[1:]:
        a_, *by = a_.split(":"); s, d = a_.split("/"); shot = s.split("_")[0]; box = dict(wipe=(0, 1024), girl=(640, 1536))[shot[:4]]; W, H = box[1] - box[0], 864; n = 16; t0 = time.time(); a, c = d.split("__"); A, B = (read(f"{ROOT}/comp/{m}.png", box) for m in (a, c))
        Y, X = torch.meshgrid(torch.arange(H, device=D) + .5, torch.arange(W, device=D) + .5, indexing="ij"); G = torch.stack([X, Y]).float(); pad = lambda x: F.pad(x[None], (0, -W % 64, 0, 32), mode="replicate")
        g = [A] + ([rife.inference(pad(A), pad(B), j / n, 1.0)[0, :, :H, :W].clamp(0, 1) for j in range(1, n)] if by else [read(f"{ROOT}/guide/{s}/{d}/{j:02d}.png") for j in range(1, n)]) + [B]
        # a clip gives the same frame twice, or jumps: those that stand still go, and where the fastest things go further than `FILL` pixels frames are put between
        fast = lambda u, v: float(flow(u, v).norm(dim=0).flatten().kthvalue(int(W * H * .995)).values); kept = [g[0]]
        for x in g[1:-1]:
            if fast(kept[-1], x) > 2.5: kept.append(x)
        if len(kept) > 1 and fast(kept[-1], g[-1]) < 2.5: kept.pop()
        kept.append(g[-1]); fill = float(os.environ.get("FILL", 14)); g = kept[:1]
        for u, v in zip(kept, kept[1:]): m = min(6, int(np.ceil(fast(u, v) / fill))); g += [rife.inference(pad(u), pad(v), q / m, 1.0)[0, :, :H, :W].clamp(0, 1) for q in range(1, m)] + [v]
        print(d, "frames", n + 1, "->", len(kept), "->", len(g), flush=True); n = len(g) - 1
        fw = [flow(g[j], g[j + 1]) for j in range(n)] + [None]; bw = [None] + [flow(g[j], g[j - 1]) for j in range(1, n + 1)]; Ma, wa = side(A, g, fw, bw, G); Mb, wb = side(B, g, fw, bw, G); Ma[0], wa[0], Mb[-1], wb[-1] = G, 1, G, 1
        # the guide's tone brought to the paintings', where they are
        t = [j / n for j in range(n + 1)]; e = [u * u * (3 - 2 * u) for u in t]; have = ((torch.maximum(wa, wb) - .12) / .4).clamp(0, 1); own = []
        for j in range(n + 1):
            ka, kb = wa[j] * (1 - e[j]), wb[j] * e[j]; al = (ka + kb).clamp(min=1e-5); m = (at(A, Ma[j], "bicubic") * ka + at(B, Mb[j], "bicubic") * kb) / al; near = blur(have[j][None], 24)[0]; off = blur((m - g[j]) * have[j], 24) / near.clamp(min=.02); own.append((g[j] + off * (near / .2).clamp(0, 1)).clamp(0, 1))
        left = [1 - h for h in have]; C = []
        for _ in range(int(os.environ.get("PATCHES", 8))):
            j0 = max(range(1, n), key=lambda j: float((left[j] > .5).float().sum()))
            if float((left[j0] > .5).float().mean()) < .0015: break
            Mc, wc = side(own[j0], own, fw, bw, G); Mc[j0], wc[j0] = G, 1; cut = blur(F.max_pool2d((left[j0] > .2).float()[None, None], 13, 1, 6)[0], 2.)[0]; wc = torch.stack([w * at(cut[None], m)[0] for w, m in zip(wc, Mc)]); C.append((j0, own[j0], cut, Mc, wc)); left = [(l * (1 - (w * 1.5).clamp(0, 1))) for l, w in zip(left, wc)]
        torch.save(dict(A=A, B=B, g=torch.stack(g).half(), own=torch.stack(own).half(), Ma=Ma, wa=wa.half(), Mb=Mb, wb=wb.half(), fw=torch.stack(fw[:-1] + [fw[-2] * 0]).half(), bw=torch.stack([bw[1] * 0] + bw[1:]).half(), C=[(j, p.half(), c.half(), m, w.half()) for j, p, c, m, w in C], left=[round(float((l > .5).float().mean()), 4) for l in left]), f"{ROOT}/raw/{d}.pt"); print(d, len(C), "patches, left", max(float((l > .5).float().mean()) for l in left), round(time.time() - t0, 1), "s", flush=True)
