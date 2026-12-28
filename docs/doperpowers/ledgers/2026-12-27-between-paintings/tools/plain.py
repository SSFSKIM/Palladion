"""The plain interpolator's own frames of every gap, as a guide set: plain.py wipe ... -> guide/<shot>_plain"""
import sys, os, numpy as np, torch, torch.nn.functional as F
from PIL import Image
from shots import *
torch.set_grad_enabled(False); sys.path.insert(0, f"{ROOT}/Practical-RIFE"); from train_log.RIFE_HDv3 import Model
m = Model(); m.load_model(f"{ROOT}/Practical-RIFE/train_log", -1); m.eval(); m.device()
for shot in sys.argv[1:]:
    box = dict(wipe=(0, 1024), girl=(640, 1536))[shot[:4]]; W = box[1] - box[0]
    for d in sorted(os.listdir(f"{ROOT}/guide/{shot}_gap16")):
        a, c = (torch.from_numpy(np.asarray(Image.open(f"{ROOT}/comp/{n}.png").convert("RGB"))[:, box[0]:box[1]].copy()).cuda().permute(2, 0, 1)[None].float() / 255 for n in d.split("__")); P = lambda x: F.pad(x, (0, -W % 64, 0, 32), mode="replicate"); o = f"{ROOT}/guide/{shot}_plain/{d}"; os.makedirs(o, exist_ok=True)
        for j in range(17): r = a if j == 0 else c if j == 16 else m.inference(P(a), P(c), j / 16, 1.0)[..., :864, :W]; Image.fromarray((r[0].clamp(0, 1).permute(1, 2, 0) * 255).round().byte().cpu().numpy()).save(f"{o}/{j:02d}.png", compress_level=1)
