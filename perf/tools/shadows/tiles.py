"""tiles.py SCENE FRAMES [WAY]: what tracing the other rays only where first rays disagree does to a moving picture: the way beside itself with every ray in every tile.
In codes of 8 bits, by the worst channel: how far the two are apart, and how much that changes from a frame to the next at a pixel; inside tiles and on their borders."""
from study import *

if __name__ == '__main__':
    a = sys.argv; S = Study(a[1]); n = int(a[2]); w = a[3] if len(a) > 3 else 'Z4'; W, A = WAYS[w], WAYS[w + 'a']; old = None; D, C, B, n4, tn = [], [], [], [], []; worst = (0,); y, x = np.mgrid[0:S.h, 0:S.w]; edge = (x % 8 == 0) | (x % 8 == 7) | (y % 8 == 0) | (y % 8 == 7)
    for f in range(n):
        r = S.picture(f / 60, [W, A], spp=32, amb=64); d = (r[w] - r[w + 'a']) * 255; e = np.abs(d).max(2); D.append([e.mean(), np.quantile(e[::2], .9999), e.max(), (e > 1).mean() * 1e6])
        if old is not None: c = np.abs(d - old).max(2); C.append([c.mean(), np.quantile(c[::2], .9999), c.max(), (c > 1).mean() * 1e6]); B.append([c[edge].mean(), c[~edge].mean()])
        if e.max() > worst[0]: worst = (float(e.max()), f, *[int(v) for v in np.unravel_index(e.argmax(), e.shape)][::-1]); [save(f'{ROOT}/try/{a[1][:2]}-tiles-{k}.png', v) for k, v in r.items()]
        old = d
    f = lambda v: '  '.join(f'{q:.4f}' for q in v); D, C, B = map(np.array, (D, C, B)); print(a[1], w, 'apart: mean, 99.99th, most, pixels in a million by more than a code | the same of the change from frame to frame'); print('  mean over frames', f(D.mean(0)), '|', f(C.mean(0))); print('  worst frame     ', f(D.max(0)), '|', f(C.max(0))); print('  change at tile borders', f(B.mean(0)[:1]), 'inside', f(B.mean(0)[1:]), 'worst pixel: codes, frame, x, y', worst, flush=True)
