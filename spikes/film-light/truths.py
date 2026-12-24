"""truths.py W H OUT TO: converged pictures of OUT/*/FRAME.{f32,sum} (truth: with LINEAR=1, PLACES as told) as TO/SCENE-FRAME.png (8 bits) and .npy (the light before the look, 32-bit floats, after the
exposure: a mean over the pixel; what is shown as stated, the background, counts as light)."""
import os, sys
from pathlib import Path
import numpy as np
from PIL import Image
w, h, out, to = int(sys.argv[1]), int(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4]); n = int(os.environ.get("PLACES", "4")); to.mkdir(parents=True, exist_ok=True)
for p in sorted(out.glob("*/*.sum")):
    s = np.fromfile(p, np.float32).reshape(h, w, n*n, 2, 4).sum(2); light = (s[:, :, 0, :3]+s[:, :, 1, :3])/s[:, :, 1, 3:]
    name = f"{p.parent.name}-{p.stem}"; np.save(to/f"{name}.npy", light); Image.fromarray((np.clip(np.fromfile(p.with_suffix(".f32"), np.float32).reshape(h, w, 3), 0, 1)*255+.5).astype(np.uint8)).save(to/f"{name}.png")
    print(name, "mean light", light.mean((0, 1)).round(4))
