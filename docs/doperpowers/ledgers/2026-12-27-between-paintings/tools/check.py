"""Is every thing in one place? For a guide frame G between paintings P and Q: a place p of P is found in G (P to G), and so is its partner in Q (P to Q, Q to G). In a true in-between both are the same spot. Where they are apart, one thing stands in two places: a third leg, a doubled hand.
Where a place that both paintings show is in G at neither, something is missing. check.py <guide set>[:rife] ... -> one line a gap, the worst of its frames"""
import sys, os, json, numpy as np, torch, torch.nn.functional as F
from PIL import Image
from shots import *
torch.set_grad_enabled(False); D = "cuda"
from romav2 import RoMaV2
roma = RoMaV2(); roma.apply_setting("precise"); roma.bidirectional = False
sys.path.insert(0, f"{ROOT}/Practical-RIFE"); from train_log.RIFE_HDv3 import Model
rife = Model(); rife.load_model(f"{ROOT}/Practical-RIFE/train_log", -1); rife.eval(); rife.device()
def figure(shot, n):
    if shot.startswith("girl"): return np.asarray(Image.open(f"{ROOT}/comp/{n}_cut.png").convert("RGBA"))[..., 3] > 128
    a = np.asarray(Image.open(f"{ROOT}/matte/{n}.png")) > 128; a = a.copy(); a[570:] = False; return a
box_ = lambda v, k=13: F.avg_pool2d(v[None], k, 1, k // 2, count_include_pad=False)[0]
tone = lambda x: torch.stack([x.mean(0), 1.5 * (x[0] - x[1]), 1.5 * (x[1] - x[2])])
at = lambda v, w: F.grid_sample(v[None].float(), w.permute(1, 2, 0)[None], align_corners=False, padding_mode="border")[0]
def match(a, b):
    H, W = a.shape[1:]; roma.H_lr, roma.W_lr, roma.H_hr, roma.W_hr = 640, round(640 * W / H / 16) * 16, H, W; r = roma.match(a[None], b[None]); s = r["warp_AB"].shape[1:3]
    w = F.interpolate(r["warp_AB"][0].permute(2, 0, 1).float()[None], (H, W), mode="bilinear", align_corners=False)[0]; o = F.interpolate(r["overlap_AB"][0].reshape(1, 1, *s).float(), (H, W), mode="bilinear", align_corners=False)[0, 0]
    x = at(b, w); bp, bx = box_(a, 7), box_(x, 7); d = (tone(bp) - tone(bx)).norm(dim=0) / (box_(a.mean(0, keepdim=True), 21)[0] + .07); lp, lx = bp.mean(0, keepdim=True), bx.mean(0, keepdim=True); mp, mx = box_(lp), box_(lx)
    vp, vx, c = box_(lp * lp) - mp * mp, box_(lx * lx) - mx * mx, box_(lp * lx) - mp * mx; fl = (.012 * (mp + .05)) ** 2 * 4; ncc = ((c + fl) / ((vp + fl) * (vx + fl)).clamp(min=1e-12).sqrt())[0]
    return w, (o > .15) & (d < .3) & (ncc > .45)
def wide(q, k): q = q.float()[None, None]; return F.max_pool2d(-F.max_pool2d(-q, k, 1, k // 2), k, 1, k // 2)[0, 0]
read = lambda p, box=None: torch.from_numpy(np.asarray(Image.open(p).convert("RGB"))[:, slice(*box) if box else slice(None)].copy()).to(D).permute(2, 0, 1).float() / 255
res = {}
for s in sys.argv[1:]:
    s, *by = s.split(":"); shot = s.split("_")[0]; box = dict(wipe=(0, 1024), girl=(640, 1536))[shot[:4]]; W = box[1] - box[0]; H = 864; names = [n for _, n in keys(shot)[0]]; row = sorted(os.listdir(f"{ROOT}/guide/{s}")) if os.path.isdir(f"{ROOT}/guide/{s}") else [f"{a}__{c}" for a, c in zip(names, names[1:])]
    for d in row:
        a, c = d.split("__"); P, Q = (read(f"{ROOT}/comp/{n}.png", box) for n in (a, c)); fp, fq = (torch.from_numpy(figure(shot, n)[:, box[0]:box[1]].copy()).to(D) for n in (a, c)); pq, spq = match(P, Q); qp, sqp = match(Q, P); worst = [0, 0, 0]
        for t in (.25, .5, .75):
            if by: pad = lambda x: F.pad(x[None], (0, -W % 64, 0, 32), mode="replicate"); G = rife.inference(pad(P), pad(Q), t, 1.0)[0, :, :H, :W].clamp(0, 1)
            else: n = len([f for f in os.listdir(f"{ROOT}/guide/{s}/{d}") if f[:2].isdigit()]) - 1; G = read(f"{ROOT}/guide/{s}/{d}/{round(t * n):02d}.png")
            v, (pg, spg), (qg, sqg) = [], match(P, G), match(Q, G)
            for ag, sag, bg, sbg, ab, sab, fig in ((pg, spg, qg, sqg, pq, spq, fp), (qg, sqg, pg, spg, qp, sqp, fq)):
                via = at(bg, ab); svia = at(sbg[None], ab)[0] > .5; far = torch.hypot((via[0] - ag[0]) * W / 2, (via[1] - ag[1]) * H / 2); both = sab & fig
                v.append((float(wide(both & sag & svia & (far > 22), 9).sum() / fig.sum()), float(wide(both & ~sag & ~svia, 9).sum() / fig.sum()), float(wide(fig & ~sab, 9).sum() / fig.sum())))
            worst = [max(w, max(x[i] for x in v)) for i, w in enumerate(worst)]
        res[f"{s}{'_rife' if by else ''} {d}"] = worst; print(f"{s + ('_rife' if by else ''):18s} {a:9s} -> {c:9s} in two places {worst[0]:.3f}  missing {worst[1]:.3f}  no partner {worst[2]:.3f}", flush=True)
json.dump(res, open(f"{ROOT}/check.json", "w"))
