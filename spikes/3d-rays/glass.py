"""glass.py FRAME...: the see-through layer from one view and from two (glass.sh's pictures) against 64 plain steps, by kind of tile."""
import os, sys, numpy as np
from look import apart, oklab, rms, worst, ROOT
H, W = 1080, 1920
def load(f, n): return np.fromfile(f'{ROOT}/glass/{f}.{n}', np.uint8).reshape(-1, H, W, 4)[0][..., :3].astype(np.float32)
for f in sys.argv[1:]:
    k = load(f, 'kinds') > 127; r, g, b = k[..., 0], k[..., 1], k[..., 2]
    kinds = {'several motions with glass': r & b & ~g, 'one motion with glass': g & b & ~r, 'several motions, no glass': r & ~g & ~b}
    truth = load(f, '64'); lab = oklab(truth)
    print(f, ', '.join(f'{n} {100 * m.mean():.1f}%' for n, m in kinds.items()))
    for n in ('8', '8v', '1v'):
        if not os.path.exists(f'{ROOT}/glass/{f}.{n}'): continue
        x = load(f, n); e = apart(x, lab)
        print(f'  {n:3s} whole {rms(x - truth):6.3f} / {worst(e):5.2f}   ' + '   '.join(f'{name}: {rms((x - truth)[m]):6.3f} / {worst(e[m]):5.2f}' for name, m in kinds.items() if m.any()))
