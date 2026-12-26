"""strip.py OUT WxH @X,Y,W,H,TIMES NAME...: a part of the picture in all frames beside each other, a row for each name, as PNG on standard output; on standard error how much each boils:
the mean over clear pixels of |before - 2 now + after| in codes, which a smooth motion keeps small; and its dots: pixels 40 codes brighter than each of their eight neighbours."""
import io, sys
import numpy as np
from pathlib import Path
from PIL import Image
o, size, at, *names = sys.argv[1:]; w, h = map(int, size.split("x")); X, Y, cw, ch, k = map(int, at[1:].split(","))
f = sorted((int(p.stem) for p in (Path(o)/names[0]).glob("*.f32"))); read = lambda n: np.stack([np.fromfile(f"{o}/{n}/{t}.f32", np.float32).reshape(h, w, 3) for t in f])
on = np.stack([np.fromfile(f"{o}/{names[0]}/{t}.share", np.float32).reshape(h, w) for t in f]).min(0) > .5; rows = []
for n in names:
    v = read(n)*255; d = np.abs(v[:-2]-2*v[1:-1]+v[2:]).mean((0, 3)); print(f"{n:8} boils {d[on].mean():6.2f}, the worst twentieth from {np.percentile(d[on], 95):6.2f}", file=sys.stderr)
    y = v.mean(3); m = np.max([np.roll(y, (i, j), (1, 2)) for i in (-1, 0, 1) for j in (-1, 0, 1) if i or j], 0); g = (y - m > 40) & on; print(f"{'':8} dots a frame {g.sum()/len(v):6.1f}", file=sys.stderr)
    rows.append(np.concatenate([x[Y:Y+ch, X:X+cw] for x in v], 1))
im = np.clip(np.concatenate(rows, 0), 0, 255).astype(np.uint8).repeat(k, 0).repeat(k, 1); b = io.BytesIO(); Image.fromarray(im).save(b, "PNG"); sys.stdout.buffer.write(b.getvalue())
