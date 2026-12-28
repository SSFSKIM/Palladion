"""What the measured step from 64 to 128 paths does to the count: need() with and without the 128 point, pairs' `first`, by frame; and the factor for blocks over 64"""
from wide import *
d = '../maps2/s/'
for f in ('music_ne-157', 'drawn_and_strange_ne-200', 'music_ne-250', 'container_port_ne-700', 'music_ne-400'):
    noise = np.load(f'{d}{f}-noise.npy')
    for k in ('raw', 'own', 'first'):
        a = {n: np.mean([np.load(f'{d}{f}-{s}-{n}-{k}.npy') for s in ('s1', 's2')], 0) for n in (16, 32, 64)}
        without = need(a, noise).mean()
        over = need(a, noise) > 64
        a[128] = np.load(f'{d}{f}-s12-128-{k}.npy')
        e64, e128 = np.maximum(a[64] - noise, 1e-6)[over].mean(), np.maximum(a[128] - noise, 1e-6)[over].mean()
        print(f'{f:26s} {k:6s} paths by 16, 32, 64: {without:6.1f}; with 128: {need(a, noise).mean():6.1f}  x{need(a, noise).mean() / without:.2f};  error over 64 paths falls by {e64 / e128:.2f} from 64 to 128 (chance: 2)')
