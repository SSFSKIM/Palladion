"""Pictures of the study: `png W H OUT.png A.f32...` puts them in a row; `folder W H DIR` writes NUMBER.png beside each NUMBER.f32; `apart W H A.f32 B.f32` says how far apart."""
import sys
from pathlib import Path
import numpy as np
from PIL import Image

def read(p, w, h):
    return np.fromfile(p, np.float32).reshape(h, w, 3)
def codes(a):
    return np.clip(np.round(a*255), 0, 255).astype(np.uint8)
def smooth(d, k):  # means of k x k blocks
    h, w = d.shape[0]//k*k, d.shape[1]//k*k
    return d[:h, :w].reshape(h//k, k, w//k, k, 3).mean((1, 3))
def apart(a, b):
    """In codes of 255: over all, and of what is left when blocks of 4, 8 and 16 are averaged, the part that shows as blotches; the same where the picture is under 40."""
    d = (a-b)*255
    out = dict(rms=np.sqrt((d**2).mean()), p99=np.quantile(np.abs(d), .99))
    dark = b.max(-1)*255 < 40
    out["dark_share"], out["dark_rms"] = dark.mean(), np.sqrt((d[dark]**2).mean()) if dark.any() else 0
    for k in (4, 8, 16):
        out[f"b{k}"] = np.sqrt((smooth(d, k)**2).mean())
        s = smooth(np.repeat(dark[..., None], 3, -1).astype(float), k) == 1
        out[f"dark_b{k}"] = np.sqrt((smooth(d, k)[s]**2).mean()) if s.any() else 0
    return {k: round(float(v), 3) for k, v in out.items()}
if __name__ == "__main__":
    what, w, h, *rest = sys.argv[1:]
    w, h = int(w), int(h)
    if what == "png": Image.fromarray(np.concatenate([codes(read(p, w, h)) for p in rest[1:]], 1)).save(rest[0])
    elif what == "folder":
        for p in Path(rest[0]).glob("*.f32"):
            q = p.with_suffix(".png")
            if not q.exists() or q.stat().st_mtime < p.stat().st_mtime: Image.fromarray(codes(read(p, w, h))).save(q)
    elif what == "apart": print(apart(read(rest[0], w, h), read(rest[1], w, h)))
