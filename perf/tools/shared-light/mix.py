"""How many looks beside how many paths: from the blocks' errors with a base known (maps1), over 64 real looks (maps3), and the prices (ms for one a pixel, 1080p, L4)"""
import numpy as np
A, C = '../maps1/', '../maps3/'
price = {'music_ne-157': (25.2, 4.5), 'music_ne-250': (25.2, 4.5), 'music_ne-400': (25.2, 4.5), 'container_port_ne-700': (28.6, 4.6), 'drawn_and_strange_ne-200': (41.5, 7.)}
TRACED = 10.9
Ns = np.array([4, 8, 12, 16, 20, 24, 32, 40, 48, 64, 80, 96, 128, 192, 256, 384, 512, 768, 1024, 2048, 4096], float)
Ls = np.array([0, 8, 16, 32, 64, 128, 192, 256, 384, 512, 768, 1024, 2048, 4096], float)
def at(m, noise):
    """a block's error for each N: straight in logarithms between 16, 32, 64, chance beyond"""
    e = {n: np.maximum(m[n] - noise, 1e-4) for n in (16, 32, 64)}
    out = []
    for n in Ns:
        if n <= 16: v = e[16] * 16 / n
        elif n >= 64: v = e[64] * 64 / n
        else:
            a, b = (16, 32) if n <= 32 else (32, 64)
            v = e[a] * (e[b] / e[a]) ** (np.log(n / a) / np.log(b / a))
        out.append(v)
    return np.stack(out)
print('seconds a frame for 3 codes in the mean over the blocks')
for f, (path, look) in price.items():
    noise = np.load(f'{A}{f}-noise.npy')
    M = {k: {n: np.load(f'{d}{f}-s1-{n}-{k}.npy') for n in (16, 32, 64)} for k, d in (('raw', A), ('own', A), ('known', A), ('looks', C))}
    E = {k: at(m, noise) for k, m in M.items()}
    B = np.maximum(np.mean([M['looks'][n] - M['known'][n] for n in (16, 32, 64)], 0), 0)       # of a base of 64 looks
    cost = lambda e: (Ns[:, None, None] * np.where(e <= 9, 1, 1e9)).min(0)
    t = {k: cost(E[k]).mean() * path / 1000 for k in ('raw', 'own')}
    best = None
    for L in Ls:                                                                                   # the same looks everywhere, by raster; the paths' own looks count
        e = E['known'] + B * 64 / (L + Ns[:, None, None])
        s = (cost(e).mean() * path + L * look) / 1000
        if best is None or s < best[0]: best = (s, L, cost(e).mean())
    each = np.stack([Ns[:, None, None] * path + L * TRACED + np.where(E['known'] + B * 64 / (L + Ns[:, None, None]) <= 9, 0, 1e9) for L in Ls]).min((0, 1)).mean() / 1000
    print(f'{f:26s} today {t["raw"]:5.2f} | own base {t["own"]:5.2f} | best looks by raster, everywhere alike: {best[1]:.0f} looks, {best[2]:.0f} paths: {best[0]:5.2f} | traced looks, as many as each block needs: {each:5.2f} | error of a base of 64 looks {np.sqrt(B.mean()):.2f} codes')
