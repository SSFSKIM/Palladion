"""How much the error of a block changes from one frame to the next: motion.py DIR NAME FRAME… (consecutive) ; signed mean error of 8 x 8 blocks"""
import sys, glob, os, numpy as np
d, name, frames = sys.argv[1], sys.argv[2], [int(k) for k in sys.argv[3:]]
def tiles(a):
    H, W = a.shape[0] // 8, a.shape[1] // 8
    return a[:H * 8, :W * 8].reshape(H, 8, W, 8).mean((1, 3))
for n in (16, 32, 64):
    for k in ('raw', 'own', 'looks', 'first', 'known', 'known2'):
        e = []
        for f in frames:
            p = f'{d}/{name}-{f}-s1-{n}-{k}.pic.npy'
            if os.path.exists(p):
                e.append((f, tiles(np.load(p).astype(np.float32) - np.load(f'{d}/{name}-{f}-ref.pic.npy').astype(np.float32))))
        c = [b - a for (i, a), (j, b) in zip(e, e[1:]) if j == i + 1]
        if c:
            c = np.abs(np.stack(c))
            print(f'{name} {n:3d} {k:7s} the change of a block\'s error from frame to frame: rms {np.sqrt((c ** 2).mean()):5.2f}  1 in 100 {np.quantile(c, .99):5.2f}  1 in 1000 {np.quantile(c, .999):5.2f}   the error itself: rms {np.sqrt(np.mean([x[1] ** 2 for x in e])):5.2f}')
