"""What boils or crawls in a film's frames: steps.py DIR [OTHER_DIR] --out sheet.png
Of three frames in a row, how far the middle one lies from the mean of its neighbours, in OKLab x 100 over 5 pixels: light that glides gives
little of it, light that crawls much. With another directory of the same frames (exact ones) that is what is in the light itself."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

from beside import mean, oklab

a = argparse.ArgumentParser()
a.add_argument("dirs", nargs="+"), a.add_argument("--out"), a.add_argument("--wide", type=int, default=5)
o = a.parse_args()
sheets = []
for d in o.dirs:
    f = [oklab(np.asarray(Image.open(p).convert("RGB")) / 255.) for p in sorted(Path(d).glob("*.png"))]
    s = np.stack([np.linalg.norm(mean(f[k] - (f[k - 1] + f[k + 1]) / 2, o.wide), axis=-1) for k in range(1, len(f) - 1)])
    m = s.mean(0)
    print(d, f"mean {m.mean():.3f}, 99 % {np.percentile(m, 99):.2f}, worst {m.max():.2f} at {np.unravel_index(m.argmax(), m.shape)[::-1]}")
    p = np.asarray(Image.open(sorted(Path(d).glob("*.png"))[len(f) // 2]).convert("RGB"))
    sheets.append(np.concatenate([p, np.uint8(np.clip(np.repeat(m[..., None], 3, 2) * 60, 0, 255))], 1))
if o.out:
    Image.fromarray(np.concatenate(sheets)).save(o.out)
