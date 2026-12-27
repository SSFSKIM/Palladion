"""Which way between two paintings: the plain interpolator's or the video model's. The interpolator lays both paintings, each moved to its place, over each other; where the two then show unlike paint and it takes some of both, a limb is half clear or doubled.
pick.py wipe_gap16 girl_gap16 [much=.012] [model=a__b,c__d] -> guide/<shot>_mixed; the free way unless a patch a finger's length wide is such a mix. model= sets gaps by hand."""
import sys, os, shutil, numpy as np, torch, torch.nn.functional as F
from PIL import Image
from shots import *
torch.set_grad_enabled(False); sets = [a for a in sys.argv[1:] if "=" not in a]; opt = dict(a.split("=") for a in sys.argv[1:] if "=" in a); much, wide = float(opt.get("much", .012)), int(opt.get("wide", 9)); D = "cuda"; hand = opt.get("model", "").split(",")
sys.path.insert(0, f"{ROOT}/Practical-RIFE"); from train_log.RIFE_HDv3 import Model
m = Model(); m.load_model(f"{ROOT}/Practical-RIFE/train_log", -1); m.eval(); m.device()
def figure(shot, n):
    if shot.startswith("girl"): return np.asarray(Image.open(f"{ROOT}/comp/{n}_cut.png").convert("RGBA"))[..., 3] > 128
    a = np.asarray(Image.open(f"{ROOT}/matte/{n}.png")) > 128; a = a.copy(); a[570:] = False; return a
def box_(v, k=13): return F.avg_pool2d(v[None], k, 1, k // 2, count_include_pad=False)[0]
tone = lambda x: torch.stack([x.mean(0), 1.5 * (x[0] - x[1]), 1.5 * (x[1] - x[2])])
def mixed(A, C, t, fig):
    _, k, r = m.flownet(torch.cat([A, C], 1), t, [16, 8, 4, 2, 1]); k = torch.sigmoid(k)[0, 0]; a, c = r[3][0][0], r[3][1][0]; d = (tone(box_(a, 7)) - tone(box_(c, 7))).norm(dim=0) / (box_((a + c).mean(0, keepdim=True) / 2, 21)[0] + .07)
    q = (torch.minimum(k, 1 - k) * 2 * d)[:864, :fig.shape[1]]; q = ((q > .12) & fig).float()[None, None]; q = F.max_pool2d(-F.max_pool2d(-q, wide, 1, wide // 2), wide, 1, wide // 2); return float(q.sum() / fig.sum()), q[0, 0]
for s in sets:
    shot = s.split("_")[0]; box = dict(wipe=(0, 1024), girl=(640, 1536))[shot[:4]]; W = box[1] - box[0]; read = lambda p, crop=False: torch.from_numpy(np.asarray(Image.open(p).convert("RGB"))[:, slice(*box) if crop else slice(None)].copy()).to(D).permute(2, 0, 1).float() / 255; P_ = lambda x: F.pad(x[None], (0, -W % 64, 0, 32), mode="replicate")
    names = [n for _, n in keys(shot)[0]]; row = sorted(os.listdir(f"{ROOT}/guide/{s}")) if os.path.isdir(f"{ROOT}/guide/{s}") else [f"{a}__{c}" for a, c in zip(names, names[1:])]
    for d in row:
        a, c = d.split("__"); src, dst = next((f"{ROOT}/guide/{g}/{d}" for g in (s, "girl_gap16", "wipe_gap16") if os.path.isdir(f"{ROOT}/guide/{g}/{d}")), None), f"{ROOT}/guide/{shot}_mixed/{d}"; n = len([f for f in os.listdir(src) if f[:2].isdigit()]) - 1 if src else 16; A, C = P_(read(f"{ROOT}/comp/{a}.png", True)), P_(read(f"{ROOT}/comp/{c}.png", True))
        fig = torch.from_numpy((figure(shot, a) | figure(shot, c))[:, box[0]:box[1]].copy()).to(D); q = max(mixed(A, C, t, fig)[0] for t in (.3, .5, .7)); model = (q > much or d in hand) and src is not None
        print(f"{shot:5s} {a:9s} -> {c:9s} half clear {q:.4f}  {'the video model' if model else 'the interpolator'}{' (by hand)' if d in hand else ''}", flush=True)
        if "ask" in opt: Image.fromarray((torch.cat([(A * .5 + C * .5)[0, :, :864, :W], m.inference(A, C, .5, 1.0)[0, :, :864, :W], mixed(A, C, .5, fig)[1].expand(3, -1, -1)], 2).permute(1, 2, 0)[::3, ::3].clamp(0, 1) * 255).round().byte().cpu().numpy()).save(f"{ROOT}/pick_{d}.jpg"); continue
        shutil.rmtree(dst, ignore_errors=True); os.makedirs(dst)
        for j in range(n + 1):
            if model: shutil.copy(f"{src}/{j:02d}.png", dst)
            else: r = A if j == 0 else C if j == n else m.inference(A, C, j / n, 1.0); Image.fromarray((r[0, :, :864, :W].clamp(0, 1).permute(1, 2, 0) * 255).round().byte().cpu().numpy()).save(f"{dst}/{j:02d}.png", compress_level=1)
