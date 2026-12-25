"""means.py OUT EXACT NAME...: the mean of the clear pixels in each frame, in codes, less the exact one's: does a stand-in light jump?"""
import sys, numpy as np
from pathlib import Path
o, e, *names = sys.argv[1:]; o = Path(o); f = sorted((o/e).glob("*.f32"), key=lambda p: int(p.stem)); r = lambda n, p: np.fromfile(o/n/p.name, np.float32).reshape(-1, 3)*255
on = [np.fromfile(p.with_suffix(".share"), np.float32) > .5 for p in f]
for n in names: print(f"{n:6}", *(f"{(r(n, p)-r(e, p))[k].mean():6.2f}" for p, k in zip(f, on)))
