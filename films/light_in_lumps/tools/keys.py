"""Figures cut out of their room: what differs from the picture without them, closed, without crumbs, soft at the rim."""
from px import *
from scipy import ndimage as N
def key(name, base, lo=.045, close=5, least=2500, grow=1.2, region=None, reach=2):
    a, b = load(name), load(base)
    A, B = (N.gaussian_filter(v, (.8, .8, 0)) for v in (a, b))
    d = np.full(A.shape[:2], 9., np.float32)
    for dy in range(-reach, reach+1):          # what only sits a pixel or two beside its place has not changed
        for dx in range(-reach, reach+1): d = np.minimum(d, np.abs(A-np.roll(B, (dy, dx), (0, 1))).max(2))
    if region is not None: d = d*region
    m = d > lo
    m = N.binary_closing(np.pad(m, 20, mode="edge"), iterations=close)[20:-20, 20:-20]
    m = N.binary_opening(m, iterations=1)
    lab, n = N.label(m); size = N.sum_labels(m, lab, range(n+1)); m = size[lab] >= least; m &= lab > 0
    m = N.binary_fill_holes(m)
    return a, np.clip(N.gaussian_filter(N.binary_dilation(m, iterations=1).astype(np.float32), grow)*1.35-.15, 0, 1)
def green(a, al): return a*al[..., None]+(1-al[..., None])*np.array([0, .9, .3], np.float32)
def small(a, k): h, w = a.shape[0]//k*k, a.shape[1]//k*k; return a[:h, :w].reshape(h//k, k, w//k, k, -1).mean((1, 3))
def wall(ims, cols, name):
    """A sheet to look at: out/<name>.png."""
    ims = list(ims)+[np.zeros_like(ims[0])]*(-len(ims) % cols)
    write((OUT or D/"out")/f"{name}.png", np.vstack([np.hstack(ims[i:i+cols]) for i in range(0, len(ims), cols)]))
