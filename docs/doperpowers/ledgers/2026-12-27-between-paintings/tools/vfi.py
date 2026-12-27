"""Learned interpolators, each pair of neighbouring paintings by itself: out/<shot>_<which>[_keys]/%04d.png at 60 a second. vfi.py rife|gimm wipe|girl [keys]"""
import sys, os, numpy as np, torch, time
from shots import *
from PIL import Image
which, shot, only = sys.argv[1], sys.argv[2], len(sys.argv) > 3
b = beats(shot, not only); end = SHOTS[shot][1]; out = f"{ROOT}/out/{shot}_{which}{'_keys' if only else ''}"; os.makedirs(out, exist_ok=True)
img = {n: torch.from_numpy(np.asarray(Image.open(f"{ROOT}/comp/{n}.png").convert("RGB")).copy()).permute(2, 0, 1)[None].cuda().float() / 255 for n in dict.fromkeys(n for _, n in b)}
torch.set_grad_enabled(False)
if which == "rife":
    sys.path.insert(0, f"{ROOT}/Practical-RIFE"); from train_log.RIFE_HDv3 import Model
    m = Model(); m.load_model(f"{ROOT}/Practical-RIFE/train_log", -1); m.eval(); m.device()
    pad = lambda x: torch.nn.functional.pad(x, (0, 0, 0, 32))
    def go(a, c, ts): return [m.inference(pad(a), pad(c), t, 1.0)[..., :864, :] for t in ts]
else:
    os.chdir(f"{ROOT}/GIMM-VFI"); sys.path.insert(0, "src"); from models import create_model; from omegaconf import OmegaConf
    from utils.utils import InputPadder
    from utils.config import config_setup
    import argparse
    try: cfg = config_setup(argparse.Namespace(model_config="configs/gimmvfi/gimmvfi_r_arb.yaml", result_path="/tmp/c2b", load_path="", eval=True, seed=0), [])
    except Exception as e: print("cfg", e); cfg = OmegaConf.load("configs/gimmvfi/gimmvfi_r_arb.yaml")
    m, _ = create_model(cfg.arch); m = m.cuda(); m.load_state_dict(torch.load("pretrained_ckpt/gimmvfi_r_arb_lpips.pt", map_location="cpu", weights_only=False)["state_dict"], strict=True); m.eval()
    p = InputPadder((1, 3, 864, 1536), 32)
    def go(a, c, ts):
        A, C = p.pad(a, c); xs = torch.stack([A, C], 2); out = []
        for t in ts:
            r = m(xs, [(m.sample_coord_input(1, xs.shape[-2:], [t], device=xs.device, upsample_ratio=1.0), None)], t=[t * torch.ones(1).cuda()], ds_factor=1.0)
            out.append(p.unpad(r["imgt_pred"][0]))
        return out
t0, k = time.time(), 0
frames = np.arange(0, end, 1 / 60)
for f, t in enumerate(frames):
    i = max(j for j, (s, _) in enumerate(b) if s <= t + 1e-6); a = b[i]
    c = b[i + 1] if i + 1 < len(b) else a
    tau = 0 if c[0] <= a[0] else (t - a[0]) / (c[0] - a[0])
    r = img[a[1]] if a[1] == c[1] or tau < 1e-3 else go(img[a[1]], img[c[1]], [float(tau)])[0]
    Image.fromarray((r[0].clamp(0, 1).permute(1, 2, 0) * 255).round().byte().cpu().numpy()).save(f"{out}/{f:04d}.png", compress_level=1)
print(which, shot, len(frames), "frames", round(time.time() - t0, 1), "s", round(torch.cuda.max_memory_allocated() / 1e9, 1), "GB")
