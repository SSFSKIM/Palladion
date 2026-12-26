"""One strand's light in numbers: Chiang's function as the 3D light page states it, its mean over the strand's width, and the
short forms that the kernels use, each held against it."""
from functools import lru_cache

import numpy as np

ETA = 1.55


def widths(b):
    """v by lobe (R, TT, TRT, rest) and s of the logistic, for a roughness."""
    b = np.clip(b, .002 ** .5, 1)
    v = (.726 * b + .812 * b * b + 3.7 * b ** 20) ** 2
    s = np.sqrt(np.pi / 8) * (.265 * b + 1.194 * b * b + 5.372 * b ** 22)
    return np.array([v, v / 4, 4 * v, 4 * v]), s


def loss(colour, b):
    """sigma, by the colour that a full head of it has."""
    b = np.clip(b, .002 ** .5, 1)
    q = 5.969 + b * (-.215 + b * (2.532 + b * (-10.73 + b * (5.574 + b * .245))))
    return (np.log(np.clip(colour, .001, 1)) / q) ** 2


def i0e(x):
    from scipy.special import i0e as f
    return f(x)


def along(v, sin_o, cos_o, sin_i):
    """M: of the eye's leant angle and the light's."""
    cos_i = np.sqrt(np.maximum(1 - sin_i ** 2, 0))
    a = cos_i * cos_o / v
    return np.exp(a - (sin_i * sin_o + 1) / v) * i0e(a) / (v * -np.expm1(-2 / v))


def fresnel(c):
    c = np.clip(c, 0, 1)
    t = np.sqrt(1 - (1 - c * c) / ETA ** 2)
    a, b = (ETA * c - t) / (ETA * c + t), (c - ETA * t) / (c + ETA * t)
    return (a * a + b * b) / 2


def below(x, s):
    return 1 / (1 + np.exp(-x / s))


def shares(h, cos_o, sigma, specular=1.):
    """A_p at the place h across, for each p; and where about the strand each is brightest."""
    sin_o2 = 1 - cos_o ** 2
    cos_t = np.sqrt(1 - sin_o2 / ETA ** 2)
    sin_g = h * cos_o / np.sqrt(ETA ** 2 - sin_o2)
    cos_g = np.sqrt(1 - sin_g ** 2)
    go, gt = np.arcsin(h), np.arcsin(sin_g)
    f = np.minimum(specular * fresnel(cos_o * np.sqrt(np.maximum(1 - h * h, 0))), 1)
    T = np.exp(-sigma * 2 * cos_g / cos_t)
    a0 = f
    a1 = (1 - f) ** 2 * T
    a2 = a1 * T * f
    a3 = np.where(T * f < 1, a2 * f * T / np.maximum(1 - T * f, 1e-300), 0)
    return (a0, a1, a2, a3), (-2 * go, 2 * gt - 2 * go + np.pi, 4 * gt - 2 * go + 2 * np.pi)


@lru_cache
def gauss(n):
    return np.polynomial.legendre.leggauss(n)


def around(phi, cos_o, sigma, b, specular=1., n=4000):
    """The means over the width of A_p N_p at the angles phi between eye and light about the strand; [p, phi]; p = 3 without N."""
    _, s = widths(b)
    x, w = gauss(n)
    h = np.sin(x * np.pi / 2)
    w = w * np.pi / 2 * np.cos(x * np.pi / 2) / 2
    A, at = shares(h, cos_o, sigma, specular)
    trim = below(np.pi, s) - below(-np.pi, s)
    out = []
    for p in range(3):
        d = np.remainder(phi[:, None] - at[p][None] + np.pi, 2 * np.pi) - np.pi
        e = np.exp(-np.abs(d) / s)
        out.append((e / (s * (1 + e) ** 2) / trim * A[p] * w).sum(1))
    out.append(np.full(len(phi), (A[3] * w).sum()))
    return np.array(out)
