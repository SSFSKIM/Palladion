# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "torch"]
# ///
"""gather.py W H OUT MOVES K NAME...: films written with aux=1 and PLACES=1, each frame denoised by itself (NAME+d), then the noisy light of the K frames to each side laid on it, each place by the way it
moves or by the way what it mirrors moves, as far as the two denoised pictures agree there, and that denoised (NAME+gK). NEAR: how far apart they may lie, in codes (3). MEAN=1: the mean of the denoised ones instead. MARK: added to the name."""
import os, sys, time
from pathlib import Path
import numpy as np, torch
import torch.nn.functional as F
W, H, OUT, MOVES, K, *names = sys.argv[1:]; w, h, K = int(W), int(H), int(K); out = Path(OUT); near = float(os.environ.get("NEAR", "3")); MEAN = os.environ.get("MEAN")
os.environ["PLACES"] = "1"; sys.argv = ["denoise.py", W, H, OUT, "hdr1"]; sys.path.insert(0, str(Path(__file__).resolve().parent))
import denoise as dn
dn.took = []
D = "cuda"; gpu = lambda a: torch.as_tensor(a, device=D)
to2020, inset, satur, outset, to709 = (gpu(m) for m in (dn.to2020, dn.inset, dn.satur, dn.outset, dn.to709)); curve = gpu(dn.curve)
def shown(c):  # (h, w, 3) light -> encoded codes
    c = (c@to2020.T).clamp(min=0)@inset.T; c = ((c.clamp(min=1e-10).log2()+12.969008)/16.499999).clamp(0, 1)*(len(curve)-1); i = c.long().clamp(max=len(curve)-2); y = torch.lerp(curve[i], curve[i+1], c-i)
    c = ((y@satur.T@outset.T).clamp(min=0)**2.2@to709.T).clamp(0, 1); return 255*torch.where(c <= .0031308, 12.92*c, 1.055*c.clamp(min=1e-9)**(1/2.4)-.055)
gy, gx = torch.meshgrid(torch.arange(h, device=D), torch.arange(w, device=D), indexing="ij")
def moved(x, d, mode):  # x at this pixel + d
    at = torch.stack([(gx+d[..., 0]+.5)/w*2-1, (gy+d[..., 1]+.5)/h*2-1], -1)[None]
    inside = (at.abs() < 1).all(-1)[0]
    return F.grid_sample(x.permute(2, 0, 1)[None], at, mode=mode, padding_mode="border", align_corners=False)[0].permute(1, 2, 0), inside
def soft(x): return F.avg_pool2d(F.pad(x[None, None], (4,)*4, mode="replicate"), 9, 1)[0, 0]
for name in names:
    files = sorted((out/name).glob("*.sum")); raw, aux, clean = {}, {}, {}
    for p in files:
        s = np.fromfile(p, np.float32).reshape(h, w, 2, 4); a = np.fromfile(p.with_suffix(".aux"), np.float32).reshape(h, w, 2, 3); n = np.maximum(s[:, :, 1, 3:], 1)
        f = int(p.stem); raw[f] = s[:, :, 0, :3]/np.maximum(s[:, :, 0, 3:], 1); aux[f] = a[:, :, 0]/n, a[:, :, 1]/n, s[:, :, 0, 3:]/n, s[:, :, 1, :3]/n; clean[f] = dn.denoised(raw[f], aux[f][0], aux[f][1], True)
    one, many = out/f"{name}+d", out/f"{name}+g{K}{os.environ.get('MARK', '')}"; one.mkdir(exist_ok=True), many.mkdir(exist_ok=True); worth = []
    def put(d, f, light): o = aux[f][3]+aux[f][2]*dn.film(light); dn.enc(o).astype(np.float32).tofile(d/f"{f}.f32")
    for f in raw:
        put(one, f, clean[f]); mv = gpu(np.fromfile(out/MOVES/f"{f}.mov", np.float32).reshape(h, w, 2, -1, 4)); reach = mv.shape[3]
        mine = shown(gpu(clean[f])); sum_ = gpu(clean[f] if MEAN else raw[f]).clone(); weight = torch.ones(h, w, 1, device=D); square = weight.clone()
        for off in [o for o in range(-K, K+1) if o and f+o in raw]:
            m = mv[:, :, 0, reach+off] if off < 0 else mv[:, :, 1, off-1]; best = None
            for way in (m[..., :2], m[..., 2:]):
                other, inside = moved(shown(gpu(clean[f+off])), way, "bilinear"); apart = soft(((other-mine)**2).mean(-1)); apart = torch.where(inside, apart, 1e9)
                light, _ = moved(gpu(clean[f+off]) if MEAN else gpu(raw[f+off]), way, "bicubic" if MEAN else "nearest"); light = light.clamp(min=0)  # noise that is mixed between pixels would be taken for a drawing
                if best is None: best, at = light, apart
                else: best, at = torch.where((apart < at)[..., None], light, best), torch.minimum(at, apart)
            g = torch.exp(-at/near**2)[..., None]; sum_ += best*g; weight += g; square += g*g
        light = (sum_/weight).cpu().numpy(); put(many, f, light if MEAN else dn.denoised(light, aux[f][0], aux[f][1], True)); worth.append(float((weight**2/square).mean()))
    print(f"{name}+g{K}: frames that count together {np.mean(worth):.1f} of {2*K+1}; the denoiser {np.median(dn.took):.1f} ms a picture")
