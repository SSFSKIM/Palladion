"""calm.py OUT WxH FROM TO: FROM's frames with each clear pixel brought down to the brightest of its eight neighbours, as TO."""
import sys, shutil
import numpy as np
from pathlib import Path
o, size, a, b = sys.argv[1:]; w, h = map(int, size.split("x")); d = Path(o); shutil.rmtree(d/b, ignore_errors=True); (d/b).mkdir()
for p in (d/a).iterdir():
    if p.suffix != ".f32": shutil.copy(p, d/b/p.name); continue
    v = np.fromfile(p, np.float32).reshape(h, w, 3); s = d/"exact"/(p.stem + ".share"); on = np.fromfile(s, np.float32).reshape(h, w) > .5
    y = v @ np.float32([.2, .7, .1]); m = np.max([np.roll(y, (i, j), (0, 1)) for i in (-1, 0, 1) for j in (-1, 0, 1) if i or j], 0)
    v[on] *= np.minimum(1, m / np.maximum(y, 1e-6))[on][:, None]; v.tofile(d/b/p.name)
