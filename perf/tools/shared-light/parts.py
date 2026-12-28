"""Where along a path its chance comes in (c12/parts-of-chance): of what a place of 8x8 pixels needs for 3 codes, how many samples each part asks for by itself."""
import sys, numpy as np
from told import Told
from look import film, codes
LUM = np.array([.2627, .6780, .0593], np.float32); OUT = np.array([.2126, .7152, .0722])
for p in sys.argv[1:]:
    t = Told(p)
    L = t.light.mean(0); l = L @ LUM
    h = .02
    slope = (codes(film(L * (1 + h)) @ OUT) - codes(film(L * (1 - h)) @ OUT)) / (2 * h * np.maximum(l, 1e-6))
    rest, both, lamp = (2 * getattr(t, k) ** 2 for k in ('near_matte', 'near_mirrored', 'mirrored_share'))
    whole = np.maximum(t.width ** 2 - l ** 2, 0)
    parts = {'in all': whole, 'the place': np.maximum(whole - both - lamp, 0), 'lamp and shadow there': lamp, 'the way on': np.maximum(both - rest, 0), 'after the first hit': rest}
    print(p.rsplit('/', 1)[-1], 'light', round(float(l.mean()), 4))
    H, W = l.shape[0] // 8, l.shape[1] // 8
    for k, v in parts.items():
        need = (v * slope ** 2)[:H * 8, :W * 8].reshape(H, 8, W, 8).mean((1, 3)) / 9
        print(f'   {k:24s} samples for 3 codes: mean {need.mean():7.1f}   half of the places {np.median(need):7.1f}   1 in 10 {np.quantile(need, .9):7.1f}   1 in 100 {np.quantile(need, .99):8.1f}', flush=True)
