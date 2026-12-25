import sys, time
import numpy as np
from PIL import Image
import body as B, glb, seen as S, wrap as W
from body import OURS
from people import Mesh, Person
t = time.time()
m = glb.static(sys.argv[1], float(sys.argv[3]))
f = W.Face(m); print("face", round(time.time() - t, 1))
def dots(im, v, X, c):
    q = v.pixels(X)[:, :2].astype(int)
    for a in (-1, 0, 1):
        for b in (-1, 0, 1):
            im[np.clip(q[:, 1] + a, 0, 1023), np.clip(q[:, 0] + b, 0, 1023)] = c
b = B.Body(age=float(sys.argv[4]) if len(sys.argv) > 4 else 30, gender=float(sys.argv[5]) if len(sys.argv) > 5 else .5)
P, k = W.laid_on(OURS(b.P), f); print("laid", round(time.time() - t, 1))
P, eyes = W.balls_in(P, f); print("balls", round(time.time() - t, 1))
c, w = np.median(f.at[W.OVAL], 0), np.ptp(f.at[W.OVAL], axis=0)[[0, 2]].max() * 1.7
F = W.skin_faces()
ours = Mesh(P, F, np.zeros((len(F), 4, 2)), {}, {}, dict(color=(.55, .42, .36), rough=.5))
g = B.base()[2]; balls = [Mesh(P, g[x][..., 0], np.zeros((len(g[x]), 4, 2)), {}, {}, dict(color=(.1, .4, .8), rough=.5)) for x in ("helper-l-eye", "helper-r-eye")]
rows = []
for turn in (0, 35, 80):
    a = S.View([m], c, w, turn=turn); one = a.picture.copy(); dots(one, a, f.at[:468], (0, 255, 0)); dots(one, a, f.at[W.LIDS["L"] + W.LIDS["R"]], (255, 0, 0))
    grey = S.View([Mesh(m.P, m.F, m.uv, {}, {}, dict(color=(.5, .5, .5), rough=.5))], c, w, turn=turn, light=.8).picture
    v = S.View([ours, *balls], c, w, turn=turn, light=.8); two = v.picture.copy()
    rows.append(np.concatenate([one, grey, two], 1)[::2, ::2])
Image.fromarray(np.concatenate(rows, 0)).save(sys.argv[2], quality=88); print("done", round(time.time() - t, 1))
