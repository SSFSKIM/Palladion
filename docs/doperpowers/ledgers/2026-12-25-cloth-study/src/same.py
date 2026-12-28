"""same.py: the first frames of a small sleeve in parts, in numbers that a card and a processor must agree on closely."""
import sys, numpy as np
from sim import Run
from scenes import scene
P, F, X, r, v = scene('sleeve', .02)
def show(tag, R): x, w = R.read(); k = R.lastcount; bx = R.b['boxes'].get(); print(f'{tag}: places sum {np.abs(x).sum():.4f} speeds rms {(w**2).sum(1).mean()**.5:.5f} most {np.abs(w).max():.4f}; pairs {k[1]} hits {k[2]}; boxes finite {np.isfinite(bx[:, :12]).all()} sum {np.abs(bx[:, :12]).sum():.3f}; room {(R.b["room"].get(R.n) != 0xffffffff).sum()} many {R.b["many"].get(R.n).sum()}', flush=True)
R = Run(P, F, X, **r); R.contact = False; R.step(); show('no contact, 1 frame', R)
R = Run(P, F, X, card=R.c, verbose=False, **r); R.step(); show('contact, 1 frame', R); [R.step() for _ in range(5)]; show('contact, 6 frames', R)
# every dispatch by itself, with the card's own clock: which kernel holds the card longest. Then a sleeve of the size that failed
def timed(name, s, frames, t0=0.):
    P, F, X, r, v = scene(name, s); R = Run(P, F, X, card=C, verbose=False, t0=t0, **r); inv = {b: a for a, b in R.k.items()}; most = {}; plain = C.go
    def each():
        todo = C.list; C.list = []; t = 0.
        for z in todo:
            C.list = [z]; q = plain(); k = inv.get(int(z['pipe'][0]), 'fill'); t += q; m = most.setdefault(k, [0., 0., 0]); m[0] = max(m[0], q); m[1] += q; m[2] += 1
            if q > .1: print(f'{k} HELD THE CARD {q:.3f} s', flush=True)
        return t
    C.go = each
    try: [R.step() for _ in range(frames)]
    finally: C.go = plain; print(f'{name} {R.n} points, dispatch by dispatch, ms at most and all: ' + ', '.join(f'{k} {a * 1e3:.3f} {b * 1e3:.0f}' for k, (a, b, n) in most.items()), flush=True)
    show(f'{name} {R.n}', R)
C = R.c; timed('sleeve', .02, 2); timed('sleeve', .0055, 2)
