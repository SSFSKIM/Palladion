"""Dense matches both ways between neighbouring paintings: match/<a>__<b>.npz, places of a in b as pixels of 1536 x 864 on a grid of 768 x 432, how sure. roma.py [setting]"""
import sys, os, numpy as np, torch, time
from shots import *
from romav2 import RoMaV2
import torch.nn.functional as F
m = RoMaV2(); m.apply_setting("precise"); m.H_lr, m.W_lr, m.H_hr, m.W_hr = 576, 1024, 864, 1536
os.makedirs(f"{ROOT}/match", exist_ok=True); pairs = {}
for shot in SHOTS:
    for ib in (True, False):
        b = [n for _, n in beats(shot, ib)]
        for a, c in zip(b, b[1:]):
            if a != c and (c, a) not in pairs: pairs[a, c] = 1
t0 = time.time()
for a, c in pairs:
    if os.path.exists(f"{ROOT}/match/{a}__{c}.npz"): continue
    p = m.match(f"{ROOT}/comp/{a}.png", f"{ROOT}/comp/{c}.png")
    out = {}
    for way in ("AB", "BA"):
        w = F.interpolate(p[f"warp_{way}"].permute(0, 3, 1, 2).float(), (432, 768), mode="bilinear", align_corners=False)[0].cpu().numpy()
        o = F.interpolate(p[f"overlap_{way}"].float().reshape(1, 1, *p[f"warp_{way}"].shape[1:3]), (432, 768), mode="area")[0, 0].cpu().numpy()
        out[way] = np.stack([(w[0] + 1) * 768, (w[1] + 1) * 432]).astype(np.float32); out["sure" + way] = o.astype(np.float16)
    np.savez_compressed(f"{ROOT}/match/{a}__{c}.npz", **out)
print(len(pairs), "pairs", round(time.time() - t0, 1), "s", round(torch.cuda.max_memory_allocated() / 1e9, 1), "GB")
