"""same.py: the first frames of a small sleeve in parts, in numbers that a card and a processor must agree on closely."""
import sys, numpy as np
from sim import Run
from scenes import scene
P, F, X, r, v = scene('sleeve', .02)
def show(tag, R): x, w = R.read(); k = R.lastcount; bx = R.b['boxes'].get(); print(f'{tag}: places sum {np.abs(x).sum():.4f} speeds rms {(w**2).sum(1).mean()**.5:.5f} most {np.abs(w).max():.4f}; pairs {k[1]} hits {k[2]}; boxes finite {np.isfinite(bx[:, :12]).all()} sum {np.abs(bx[:, :12]).sum():.3f}; room {(R.b["room"].get(R.n) != 0xffffffff).sum()} many {R.b["many"].get(R.n).sum()}', flush=True)
R = Run(P, F, X, **r); R.contact = False; R.step(); show('no contact, 1 frame', R)
R = Run(P, F, X, card=R.c, verbose=False, **r); R.step(); show('contact, 1 frame', R); [R.step() for _ in range(5)]; show('contact, 6 frames', R)
