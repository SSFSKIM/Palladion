"""The film look over arrays: (..., 3) light in linear Rec. 2020 to display-linear sRGB, and codes. film_look.py is the page's, one colour at a time."""
import numpy as np, film_look as f

A1, I, S, O1 = (np.array(m, np.float64) for m in (np.linalg.inv(f.A), f.I, f.S, np.linalg.inv(f.O)))
P6 = [-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857]


def curve(x):
    t = np.clip((np.log2(np.maximum(x, 1e-30)) + 12.969008) / 16.499999, 0, 1)
    return np.maximum(np.polyval(P6, t), 0) ** 2.64


def ease(x):
    u = np.clip(x, 0, 1)
    return u * u * (3 - 2 * u)


def film(L):
    L = np.asarray(L, np.float64)
    v = curve(np.maximum(np.maximum(L, 0) @ I.T, 1e-10)) ** (1 / 2.2)
    F = np.clip(np.maximum((v @ S.T) @ O1.T, 0) ** 2.2 @ A1.T, 0, 1)
    c = np.maximum(L @ A1.T, 0)
    m = np.maximum(c.max(-1), 1e-10)
    q = c / m[..., None]
    t, e = np.maximum(curve(m), F.max(-1)), 0.06 * np.maximum(m - 1, 0)
    G = t[..., None] * (q + (1 - q) * (e / (1 + e))[..., None])
    a = 0.75 - 0.25 * ease(m - 1)
    h = a * ease((t - 0.12) / 0.43)
    r, g, b = np.moveaxis(np.sqrt(q), -1, 0)
    hue = np.where((g > r) & (r > b), 2 - (r - b) / np.where(g > b, g - b, 1), (g - b) / np.maximum(r - b, 1e-9))
    skin = ease((hue - 0.06) / 0.30) * ease((1.3 - hue) / 0.8) * ease(b / 0.2)
    return F + (h * (1 - skin))[..., None] * (G - F)


def codes(linear):
    l = np.clip(linear, 0, 1)
    return 255 * np.where(l <= .0031308, 12.92 * l, 1.055 * np.maximum(l, 1e-9) ** (1 / 2.4) - .055)


def picture(told):
    """The engine's picture of a sum, in codes (without the finish: bloom, grade, grain, dither)."""
    return codes(told.held_quarters(film).mean(0))
