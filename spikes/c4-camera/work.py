"""What a frame of shot 3 asks of a graphics card: pixels laid down (each layer's box, times its instants), and pixels blurred by the lens."""
import sys, numpy as np
from pathlib import Path
import syene as Y
from lens import draw_layer
import lens
Y.SHOT = S = Y.Shot(Path(sys.argv[1])); w, h = 1920, 1080; F = 1/24; rows = []
seen = []; real = lens._warp
def count(src, out, m, k): seen.append(out.shape[0]*out.shape[1])
lens._warp = count; conv = lens.convolve; blurred = []
lens.convolve = lambda a, k: (blurred.append((a.shape[0]*a.shape[1], (k.shape[0] - 1)//2)), a)[1]
for n in range(0, 192, 6):
    t = n*F; seen.clear(); blurred.clear(); fl = 0
    for l in S.layers(n, "scenery"):
        if l.ground is not None: fl += 1; continue
        draw_layer(l, S.camera, n, t - F/4, t + F/4, w, h)
    P = w*h; rows.append((n, sum(seen)/P, sum(a for a, _ in blurred)/P, sum(a*min(r, 8)**2*3 for a, r in blurred)/P/100, len(seen)))
r = np.array(rows); print("frame, screens laid down, screens blurred, hundreds of taps a pixel, passes"); print(np.round(r[::4], 2)); print("mean", np.round(r.mean(0), 2), "max", np.round(r.max(0), 2))
