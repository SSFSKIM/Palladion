"""How one picture stands against another, exact one."""
import numpy as np

Y = np.array([.2627, .6780, .0593])


def beside(a, z, cell=12):
    """of light a held against the exact z, over squares of so many pixels that strands cover well"""
    H, W = z.shape[0] // cell * cell, z.shape[1] // cell * cell
    f = lambda x: x[:H, :W].reshape(H // cell, cell, W // cell, cell, -1).mean((1, 3))
    m = f(z[..., 3:])[..., 0] > .3
    p, q = f(a[..., :3])[m] @ [.2627, .6780, .0593], f(z[..., :3])[m] @ [.2627, .6780, .0593]
    r = p / np.maximum(q, 1e-9)
    c = f(a[..., :3])[m].sum(0) / f(z[..., :3])[m].sum(0)
    if not len(p): return "none"
    return f"sum {p.sum() / q.sum():.3f} (by colour {c[0]:.3f} {c[1]:.3f} {c[2]:.3f}), rms over the mean {np.sqrt(((p - q) ** 2).mean()) / q.mean():.3f}, ratio's 5, 50, 95% {np.percentile(r, 5):.2f} {np.percentile(r, 50):.2f} {np.percentile(r, 95):.2f}"



def box(x, n):
    H, W = x.shape[0] // n * n, x.shape[1] // n * n
    return x[:H, :W].reshape(H // n, n, W // n, n, -1).mean((1, 3))


def grain(a, b=None):
    """how much a picture changes from place to place, by size (1, 2, 4, 8 px): the rms of the difference between means over squares of
    n and of 2 n px, over the picture's mean, where strands cover well. With a second picture of the same but for its noise, without that."""
    b, out = a if b is None else b, []
    H, W = a.shape[0] // 16 * 16, a.shape[1] // 16 * 16
    on = np.repeat(np.repeat(box(a[:H, :W], 16)[..., 3] > .9, 16, 0), 16, 1)
    x, y = (p[:H, :W, :3] @ Y for p in (a, b))
    mean = x[on].mean()
    for n in (1, 2, 4, 8):
        d = [box(p[..., None], n)[..., 0] - np.repeat(np.repeat(box(p[..., None], 2 * n)[..., 0], 2, 0), 2, 1) for p in (x, y)]
        w = box(on[..., None].astype(float), n)[..., 0] > .5
        out.append(np.sqrt(max((d[0] * d[1])[w].mean(), 0)) / mean)
    return out


def alike(a, z):
    """of the same bands, how far their patterns agree: 1 the same, 0 nothing of each other"""
    H, W = a.shape[0] // 16 * 16, a.shape[1] // 16 * 16
    on = np.repeat(np.repeat(box(a[:H, :W], 16)[..., 3] > .9, 16, 0), 16, 1)
    out = []
    for n in (1, 2, 4, 8):
        d = [box(p[:H, :W, :3] @ Y[:, None], n)[..., 0] - np.repeat(np.repeat(box(p[:H, :W, :3] @ Y[:, None], 2 * n)[..., 0], 2, 0), 2, 1) for p in (a, z)]
        w = box(on[..., None].astype(float), n)[..., 0] > .5
        out.append((d[0] * d[1])[w].mean() / np.sqrt((d[0][w] ** 2).mean() * (d[1][w] ** 2).mean()))
    return out
