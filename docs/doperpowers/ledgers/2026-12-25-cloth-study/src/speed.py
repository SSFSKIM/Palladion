"""speed.py scene: seconds of the card for a second of film, at three sizes, with contact and without."""
import sys, time, numpy as np
from sim import Run
from scenes import scene
from card import Card
name = sys.argv[1]; area = dict(flag=6., drape=3.24, sleeve=.165)[name]; c = Card(); at = float(sys.argv[2]) if len(sys.argv) > 2 else .5
for n in (10000, 40000, 160000):
    h = (area / n / .866)**.5; P, F, X, r, v = scene(name, h); a = time.time(); R = Run(P, F, X, card=c, **r); b = time.time(); out = []
    for con in (False, True): R.contact = con; R.step(); g = [R.step() for _ in range(3)]; out.append(np.median(g) * R.fps)
    k = R.lastcount if R.read() is None else R.lastcount; print(f'{name} {R.n} points: made in {b - a:.1f} s; {R.per * R.subs * R.fps / 1e3:.0f} thousand steps a second of film; card {out[0]:.2f} s without contact, {out[1]:.2f} with; a step {out[0] / (R.per * R.subs * R.fps) * 1e6:.1f} and {out[1] / (R.per * R.subs * R.fps) * 1e6:.1f} us; hits {k[2]}', flush=True)
