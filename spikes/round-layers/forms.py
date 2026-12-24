"""Closed forms of round layers against brute force, in numpy (study 3 of the 3D picture).

    tools/env python3 spikes/round-layers/forms.py [densities|order|scatter|shaded|outline|blur ...]

A density lives in a unit space that an affine map puts into the world, and a ray enters that space as o + s d with s the
depth along the view, so what a form returns is already in the unit that solids are compared in. Every form gives the
integral between any two depths, not only through the whole thing: that is what lets a solid, a pane or another cloud cut it.
"""
import sys

import numpy as np

rng = np.random.default_rng(3)
F = np.float64


def dot(a, b):
    return (a * b).sum(-1)


# ---------------------------------------------------------------- the ray's two numbers in a ball: its middle and half its chord
def chord(o, d):
    """Where the ray is nearest the middle, what is left of the radius there (squared), and units of the ball a unit of s."""
    a = dot(d, d)
    mid = -dot(o, d) / a
    near = o + mid[..., None] * d
    return mid, 1 - dot(near, near), np.sqrt(a)


SOFT = {1: lambda h2, u: h2 * u - u**3 / 3,
        2: lambda h2, u: h2 * h2 * u - 2 * h2 * u**3 / 3 + u**5 / 5,
        3: lambda h2, u: h2**3 * u - h2**2 * u**3 + 3 * h2 * u**5 / 5 - u**7 / 7}


def soft_ball(o, d, s0, s1, n=2):
    """(1 - r^2)^n."""
    mid, h2, k = chord(o, d)
    h = np.sqrt(np.maximum(h2, 0))
    u0, u1 = np.clip(k * (s0 - mid), -h, h), np.clip(k * (s1 - mid), -h, h)
    return np.maximum(SOFT[n](h2, u1) - SOFT[n](h2, u0), 0) / k


def halo(o, d, s0, s1, a=.08):
    """Light in the air round a lamp: 1/(r^2 + a^2), less what that is at the rim."""
    mid, h2, k = chord(o, d)
    h = np.sqrt(np.maximum(h2, 0))
    u0, u1 = np.clip(k * (s0 - mid), -h, h), np.clip(k * (s1 - mid), -h, h)
    p = np.sqrt(1 - h2 + a * a)
    f = lambda u: np.arctan(u / p) / p - u / (1 + a * a)
    return np.maximum(f(u1) - f(u0), 0) / k


GL = {n: (lambda x, w: ((x + 1) / 2, w / 2))(*np.polynomial.legendre.leggauss(n)) for n in range(1, 9)}


def tube_cut(o, d, s0, s1, slope=0.):
    """The part of [s0, s1] inside the tube or cone r <= 1 (or r <= z) between z = 0 and 1."""
    z0, m = o[..., 2], d[..., 2]
    if slope:
        a = d[..., 0]**2 + d[..., 1]**2 - m * m
        b = o[..., 0] * d[..., 0] + o[..., 1] * d[..., 1] - z0 * m
        c = o[..., 0]**2 + o[..., 1]**2 - z0 * z0
    else:
        a = d[..., 0]**2 + d[..., 1]**2
        b = o[..., 0] * d[..., 0] + o[..., 1] * d[..., 1]
        c = o[..., 0]**2 + o[..., 1]**2 - 1
    D = b * b - a * c
    root = np.sqrt(np.maximum(D, 0))
    q = -(b + np.where(b < 0, -1, 1) * root)              # no difference of near numbers
    with np.errstate(all="ignore"):
        t0, t1 = np.where(np.abs(a) > 1e-12, q / a, -np.inf), np.where(np.abs(q) > 1e-12, c / q, np.inf)
    lo, hi = np.minimum(t0, t1), np.maximum(t0, t1)
    with np.errstate(all="ignore"):
        zs = np.stack([(-z0 + (slope and .02)) / m, (1 - z0) / m])
    zlo, zhi = zs.min(0), zs.max(0)
    if slope:                                              # a cone has two halves; the one with z > 0 is wanted
        a_neg = a < 0                                      # the ray runs inside both halves at its ends
        e0, e1 = np.where(a_neg, np.where(m > 0, hi, -np.inf), lo), np.where(a_neg, np.where(m > 0, np.inf, lo), hi)
        ok = np.where(a_neg, True, D > 0)
    else:
        e0, e1, ok = lo, hi, D > 0
    e0, e1 = np.maximum(np.maximum(e0, zlo), s0), np.minimum(np.minimum(e1, zhi), s1)
    ok = ok & (e1 > e0)
    return np.where(ok, e0, 0), np.where(ok, e1, 0)


def beam(o, d, s0, s1, nodes=4):
    """A soft-edged tube of light that fades along its way: (1 - r^2)^2 (1 - z). Degree 5 along the ray: three places are exact."""
    e0, e1 = tube_cut(o, d, s0, s1)
    out = 0
    for x, w in zip(*GL[nodes]):
        p = o + (e0 + (e1 - e0) * x)[..., None] * d
        out = out + w * np.maximum(1 - p[..., 0]**2 - p[..., 1]**2, 0)**2 * (1 - p[..., 2])
    return out * (e1 - e0)


def cone(o, d, s0, s1, nodes=3, fade=False):
    """A lamp's cone: (1 - (r/z)^2)^2 / z^2, the light falling as the square. In 1/z it is of degree 4: three places, set in
    perspective, are exact. `fade` ends it softly at z = 1, which is no longer a polynomial."""
    e0, e1 = tube_cut(o, d, s0, s1, slope=1.)
    z0, z1 = o[..., 2] + e0 * d[..., 2], o[..., 2] + e1 * d[..., 2]
    z0, z1 = np.where(e1 > e0, z0, 1), np.where(e1 > e0, z1, 1)
    out = 0
    for x, w in zip(*GL[nodes]):
        near, far = (1 - x) / z0, x / z1
        s = (near * e0 + far * e1) / (near + far)
        p = o + s[..., None] * d
        v = np.maximum(1 - (p[..., 0]**2 + p[..., 1]**2) / p[..., 2]**2, 0)**2
        out = out + w * v * ((1 - p[..., 2]**2)**2 if fade else 1)
    return out * (e1 - e0) / (z0 * z1)


def haze(o, d, s0, s1):
    """exp(-z), over any stretch, level rays too."""
    z0, dz = o[..., 2] + s0 * d[..., 2], d[..., 2] * (s1 - s0)
    with np.errstate(all="ignore"):
        g = np.where(np.abs(dz) < 1e-4, 1 - dz / 2, -np.expm1(-dz) / dz)
    return np.exp(-z0) * g * (s1 - s0)


def shaft(o, d, s0, s1, soft=(.25, .25), nodes=3):
    """A window's light: a box with soft sides, min of the two ramps, that fades along z. Along a ray that is a hill of
    straight lines: up, level, down. The level part is the box inside the soft sides, exact; up and down get `nodes` places
    each. Where the ray meets no level part they meet at the hill's top, which lies between the two middles."""
    soft = np.asarray(soft)
    with np.errstate(all="ignore"):
        za, zb = -o[..., 2] / d[..., 2], (1 - o[..., 2]) / d[..., 2]
        lo, hi = np.maximum(np.minimum(za, zb), s0), np.minimum(np.maximum(za, zb), s1)
        at, k = -o[..., :2] / d[..., :2], np.abs(d[..., :2])

        def box(half):
            r = half / k
            return np.maximum((at - r).max(-1), lo), np.minimum((at + r).min(-1), hi)

        e0, e1 = box(1 + soft / 2)
        i0, i1 = box(1 - soft / 2)
        lean = k / soft                                     # the ramps' slopes, and their heights over the middle
        tall = 1 / soft + .5
        turn = np.sign(at[..., 1] - at[..., 0])
        top = ((lean * at).sum(-1) + turn * (tall[1] - tall[0])) / lean.sum(-1)
        top = np.clip(np.clip(top, at.min(-1), at.max(-1)), e0, e1)
    level = i1 > i0
    i0, i1 = np.where(level, i0, top), np.where(level, i1, top)

    def M(s):
        x = np.abs(o[..., :2] + s[..., None] * d[..., :2])
        return np.clip(((1 + soft / 2 - x) / soft).min(-1), 0, 1) * (1 - (o[..., 2] + s * d[..., 2]))

    out = (i1 - i0) * (1 - (o[..., 2] + d[..., 2] * (i0 + i1) / 2))
    for x, w in zip(*GL[nodes]):
        out = out + w * ((i0 - e0) * M(e0 + x * (i0 - e0)) + (e1 - i1) * M(i1 + x * (e1 - i1)))
    return np.where(e1 > e0, out, 0)


# ---------------------------------------------------------------- the same by brute force
def field(kind, p, **k):
    r2 = p[..., 0]**2 + p[..., 1]**2
    if kind.startswith("soft"):
        return np.maximum(1 - r2 - p[..., 2]**2, 0)**int(kind[-1])
    if kind == "halo":
        q = r2 + p[..., 2]**2
        return np.where(q < 1, 1 / (q + .08**2) - 1 / (1 + .08**2), 0)
    z = p[..., 2]
    if kind == "beam":
        return np.where((z > 0) & (z < 1), np.maximum(1 - r2, 0)**2 * (1 - z), 0)
    if kind.startswith("cone"):
        with np.errstate(all="ignore"):
            v = np.where((z > .02) & (z < 1), np.maximum(1 - r2 / z**2, 0)**2 / z**2, 0)
        return v * (1 - z * z)**2 if kind == "cone, ended softly" else v
    if kind == "haze":
        return np.exp(-z)
    if kind == "shaft":
        ramp = lambda x: np.clip((1 + .125 - np.abs(x)) / .25, 0, 1)
        return np.where((z > 0) & (z < 1), np.minimum(ramp(p[..., 0]), ramp(p[..., 1])) * (1 - z), 0)
    raise ValueError(kind)


def march(kind, o, d, s0, s1, steps=20000):
    out = np.zeros(o.shape[:-1])
    for i in range(0, len(o), 64):
        t = (np.arange(steps) + .5) / steps
        s = s0[i:i + 64, None] + (s1 - s0)[i:i + 64, None] * t
        p = o[i:i + 64, None] + s[..., None] * d[i:i + 64, None]
        out[i:i + 64] = field(kind, p).mean(-1) * (s1 - s0)[i:i + 64]
    return out


def rays(n, far=6., aim=1.15, z=0.):
    """Rays through the neighbourhood of the unit thing from all sides, some starting within it, some ended by a solid."""
    eye = rng.normal(size=(n, 3))
    eye *= (far * rng.random(n) ** .5 / np.linalg.norm(eye, axis=1))[:, None]
    eye[:, 2] += z
    to = rng.uniform(-aim, aim, (n, 3))
    to[:, 2] += z
    d = to - eye
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    reach = np.linalg.norm(eye, axis=1) + 2.5
    s1 = np.where(rng.random(n) < .4, reach * rng.random(n), reach)
    return eye, d, np.zeros(n), s1


KINDS = {
    "soft ball, power 1": ("soft1", lambda *r: soft_ball(*r, n=1), 0),
    "soft ball, power 2": ("soft2", lambda *r: soft_ball(*r, n=2), 0),
    "soft ball, power 3": ("soft3", lambda *r: soft_ball(*r, n=3), 0),
    "lamp's halo": ("halo", halo, 0),
    "beam": ("beam", lambda *r: beam(*r, nodes=3), .5),
    "cone": ("cone", lambda *r: cone(*r, nodes=3), .5),
    "cone, ended softly, 3 places": ("cone, ended softly", lambda *r: cone(*r, nodes=3, fade=True), .5),
    "cone, ended softly, 4 places": ("cone, ended softly", lambda *r: cone(*r, nodes=4, fade=True), .5),
    "cone, ended softly, 5 places": ("cone, ended softly", lambda *r: cone(*r, nodes=5, fade=True), .5),
    "height haze": ("haze", haze, 0),
    "window's shaft, 2 places a side": ("shaft", lambda *r: shaft(*r, nodes=2), .5),
    "window's shaft, 3 places a side": ("shaft", lambda *r: shaft(*r, nodes=3), .5),
}


def densities(n=1500):
    print("| form | against 20,000 steps: RMS, worst (share of the largest) | the same in 32-bit floats: worst | from 300 radii away, 32-bit |")
    print("|---|---|---|---|")
    for name, (kind, form, z) in KINDS.items():
        r = rays(n, z=z)
        true, got = march(kind, *r), form(*r)
        top = np.percentile(true, 99.9)
        single = form(*(x.astype(np.float32) for x in r))
        o, d, s0, s1 = r
        away = o - 300 * d                                  # the same line from far away
        f = form(away.astype(np.float32), d.astype(np.float32), np.float32(300 + 0 * s0), np.float32(s1 + 300))
        e = np.abs(got - true) / top
        print(f"| {name} | {np.sqrt((e**2).mean()):.1e}, {e.max():.1e} | {np.abs(single - got).max() / top:.1e} | {np.abs(f - got).max() / top:.1e} |")


# ---------------------------------------------------------------- things among one another
def profile(t):
    """How much of a soft ball's chord lies before the part t of it. The same for every chord: it doesn't know its length."""
    x = np.clip(2 * t - 1, -1, 1)
    return (8 + x * (15 + x * x * (3 * x * x - 10))) / 16


def seen():
    """The rational curve that the kernel uses for seen_middle."""
    from scipy.optimize import curve_fit
    f = lambda t, a, b, c: (.5 + a * t) / (1 + b * t + c * t * t)
    k = SEEN_TAU < 25
    p, _ = curve_fit(f, SEEN_TAU[k], SEEN[k], (.1, .3, .001))
    print(p, np.abs(f(SEEN_TAU[k], *p) - SEEN[k]).max(), SEEN[::10], SEEN_TAU[::10])


def inverse():
    """The curve that gives the place on a soft ball's chord before which a share y of it lies: profile's inverse."""
    from scipy.optimize import curve_fit
    t = np.linspace(1e-3, .5, 2000)
    c = np.cbrt(profile(t))
    f = lambda c, a, b, e: c * (a + c * (b + c * e))
    p, _ = curve_fit(f, c, t)
    print(p, np.abs(f(c, *p) - t).max())


def order():
    """Two to six soft balls that overlap, each with its colour and thickness: four ways to put them together."""
    n, steps = 4000, 3000
    for count in (2, 3, 6):
        for thick in (.3, 1.5, 5.):
            o = np.zeros((n, 3))
            d = np.tile([0., 0, 1], (n, 1))
            mid = rng.uniform(3, 6, (n, count))
            h = rng.uniform(.3, 1., (n, count))
            tau = rng.uniform(.2, 1, (n, count)) * thick
            colour = rng.random((n, count, 3))
            s0, s1 = mid - h, mid + h
            s = np.linspace(1.9, 7.1, steps + 1)
            part = profile((s[None, :, None] - s0[:, None]) / (s1 - s0)[:, None]) * tau[:, None]
            dt = np.diff(part, axis=1)
            all_ = dt.sum(2)
            T = np.exp(-np.concatenate([np.zeros((n, 1)), np.cumsum(all_, 1)], 1))
            with np.errstate(all="ignore"):
                mix = np.where(all_[..., None] > 1e-12, np.einsum("nsk,nkc->nsc", dt, colour) / all_[..., None], 0)
            true = ((T[:, :-1] - T[:, 1:])[..., None] * mix).sum(1)
            total = tau.sum(1)

            def sorted_over():
                at = np.argsort(mid, 1)
                t, c = np.take_along_axis(tau, at, 1), np.take_along_axis(colour, at[..., None], 1)
                before = np.concatenate([np.zeros((n, 1)), np.cumsum(t, 1)[:, :-1]], 1)
                return ((np.exp(-before) * -np.expm1(-t))[..., None] * c).sum(1)

            def mixed():
                return (tau[..., None] * colour).sum(1) / total[:, None] * -np.expm1(-total)[:, None]

            def asked(where):
                """Each asks what lies before the middle of what is seen of it."""
                t = {"middle": np.full_like(tau, .5), "seen": np.interp(tau, SEEN_TAU, SEEN)}[where]
                z = s0 + t * (s1 - s0)
                before = profile((z[:, :, None] - s0[:, None]) / (s1 - s0)[:, None]) * tau[:, None]
                before[:, np.arange(count), np.arange(count)] = 0
                w = np.exp(-before.sum(2)) * -np.expm1(-tau)
                w *= (-np.expm1(-total) / w.sum(1))[:, None]
                return (w[..., None] * colour).sum(1)

            def asked_twice():
                """The same, each at two places of what is seen of it: a quarter and three quarters."""
                w = 0
                for share in (.2113, .7887):
                    p = -np.log1p(-share * -np.expm1(-tau)) / tau
                    z = s0 + np.interp(p, profile(T_GRID), T_GRID) * (s1 - s0)
                    before = profile((z[:, :, None] - s0[:, None]) / (s1 - s0)[:, None]) * tau[:, None]
                    before[:, np.arange(count), np.arange(count)] = 0
                    w = w + .5 * np.exp(-before.sum(2)) * -np.expm1(-tau)
                w = w * (-np.expm1(-total) / w.sum(1))[:, None]
                return (w[..., None] * colour).sum(1)

            def cut():
                """Cut at every beginning and end; what shares a stretch is mixed in it."""
                c = np.sort(np.concatenate([s0, s1], 1), 1)
                p = profile((c[:, :, None] - s0[:, None]) / (s1 - s0)[:, None]) * tau[:, None]
                dt = np.diff(p, axis=1)
                a = dt.sum(2)
                T = np.exp(-np.concatenate([np.zeros((n, 1)), np.cumsum(a, 1)], 1))
                with np.errstate(all="ignore"):
                    m = np.where(a[..., None] > 1e-12, np.einsum("nsk,nkc->nsc", dt, colour) / a[..., None], 0)
                return ((T[:, :-1] - T[:, 1:])[..., None] * m).sum(1)

            code = lambda x: 255 * np.where(x > .0031308, 1.055 * np.maximum(x, 1e-9)**(1 / 2.4) - .055, 12.92 * x)
            row = []
            for got in (sorted_over(), mixed(), asked("middle"), asked("seen"), asked_twice(), cut()):
                e = np.abs(code(got) - code(true)).max(1)
                row.append(f"{np.sqrt((e**2).mean()):.1f} / {np.percentile(e, 99):.0f}")
            print(f"| {count} | {thick} | " + " | ".join(row) + " |")


def seen_middle():
    """The mean of t under what is seen of a soft ball of thickness tau."""
    t = np.linspace(0, 1, 4001)
    p = profile(t)
    out = []
    for tau in SEEN_TAU:
        w = -np.diff(np.exp(-tau * p))
        out.append((w * (t[1:] + t[:-1]) / 2).sum() / w.sum())
    return np.array(out)


SEEN_TAU = np.concatenate([[1e-4], np.geomspace(.01, 60, 60)])
SEEN = seen_middle()


# ---------------------------------------------------------------- a cloud under a lamp
def scatter():
    """One soft ball lit from one side, its light dimmed on the way in and on the way out: a few places along the ray, with
    the way to the lamp in closed form, against 4,000 steps."""
    n = 3000
    for thick in (.5, 2, 6, 12):
        o, d, s0, s1 = rays(n)
        lamp = rng.normal(size=(n, 3))
        lamp /= np.linalg.norm(lamp, axis=1, keepdims=True)
        mid, h2, k = chord(o, d)
        h = np.sqrt(np.maximum(h2, 0)) / k
        a, b = np.clip(mid - h, 0, s1), np.clip(mid + h, 0, s1)
        ok = b - a > 1e-3
        o, d, a, b, lamp, s0 = (x[ok] for x in (o, d, a, b, lamp, s0))
        rho = thick / (16 / 15)                             # so thick through the middle
        far = np.full(len(o), 9.)

        def light(s):
            p = o + s[..., None] * d
            return np.exp(-rho * soft_ball(p, lamp, 0 * far, far))

        true, out = 0, np.zeros(len(o))
        steps = 2000
        for i in range(steps):
            s = a + (b - a) * (i + .5) / steps
            p = o + s[:, None] * d
            dt = rho * np.maximum(1 - dot(p, p), 0)**2 * (b - a) / steps
            true = true + np.exp(-out - dt / 2) * dt * light(s)
            out += dt
        whole = rho * soft_ball(o, d, a, b)
        row = []
        for nodes in (1, 2, 3, 4, 6):
            # places at even shares of what is seen: invert T by the profile's inverse
            got = 0
            x, w = GL[nodes]
            for xi, wi in zip(x, w):
                share = -np.log1p(-xi * -np.expm1(-whole)) / np.maximum(whole, 1e-9)       # of tau
                lo, hi = profile_at(o, d, a, b)
                t = np.interp(lo + share * (hi - lo), profile(T_GRID), T_GRID)
                m, hh, kk = chord(o, d)
                half = np.sqrt(np.maximum(hh, 0)) / kk
                got = got + wi * light(m - half + 2 * half * t)
            got = got * -np.expm1(-whole)
            e = np.abs(got - true)
            row.append(f"{np.sqrt((e**2).mean()):.4f} / {np.percentile(e, 99.9):.3f}")
        for nodes in (2, 3, 4):                             # places set on the chord, each with its share of what is seen
            got, all_ = 0, 0
            for xi, wi in zip(*GL[nodes]):
                s = a + (b - a) * xi
                p = o + s[:, None] * d
                w = wi * np.maximum(1 - dot(p, p), 0)**2 * np.exp(-rho * soft_ball(o, d, a, s))
                got, all_ = got + w * light(s), all_ + w
            e = np.abs(got / all_ * -np.expm1(-whole) - true)
            row.append(f"{np.sqrt((e**2).mean()):.4f} / {np.percentile(e, 99.9):.3f}")
        print(f"| {thick} | " + " | ".join(row) + " |")


def shaded():
    """A soft ball or a haze through which shadows of solids lie: its light read from a grid of slices in depth that says how
    much of the lamp arrives in each. At two places of what is seen, or slice by slice with the closed form between."""
    n, fine = 4000, 6144
    t = (np.arange(fine) + .5) / fine
    a, b = rng.uniform(0, 1, (n, 2)), rng.uniform(.03, .35, (n, 2))
    V = 1 - ((np.abs(t[None, None] - a[..., None]) < b[..., None] / 2).any(1)).astype(float)
    print("| thick | at 2 places | at 4 | 8 slices | 16 | 32 | 64 |\n|---|---|---|---|---|---|---|")
    for kind in ("soft ball", "haze"):
        for thick in (.3, 1.5, 5.):
            if kind == "haze":
                cum = lambda x: np.broadcast_to(x, (n, np.shape(x)[-1]))
            else:
                s0, w = rng.uniform(0, .6, (n, 1)), rng.uniform(.2, .8, (n, 1))
                cum = lambda x: profile((x - s0) / w)
            edges = np.linspace(0, 1, fine + 1)
            T = np.exp(-thick * cum(edges[None]))
            true = (V * (T[:, :-1] - T[:, 1:])).sum(1)
            row = []
            for places in (2, 4):
                got = 0
                for x, wi in zip(*GL[places]):
                    # the place before which a share x of what is seen lies
                    k = np.argmax((1 - T) >= x * (1 - T[:, -1:]), 1).clip(0, fine - 1)
                    got = got + wi * V[np.arange(n), k]
                row.append(got * (1 - T[:, -1]))
            for slices in (8, 16, 32, 64):
                c = T[:, ::fine // slices]
                row.append((V.reshape(n, slices, -1).mean(2) * (c[:, :-1] - c[:, 1:])).sum(1))
            print(f"| {kind}, {thick} | " + " | ".join(f"{np.sqrt(((g - true)**2).mean()):.3f} / {np.percentile(np.abs(g - true), 99):.3f}" for g in row) + " |")


T_GRID = np.linspace(0, 1, 2001)


def profile_at(o, d, a, b):
    m, hh, kk = chord(o, d)
    half = np.sqrt(np.maximum(hh, 1e-12)) / kk
    return profile((a - m + half) / (2 * half)), profile((b - m + half) / (2 * half))


# ---------------------------------------------------------------- outlines
def outline():
    """Coverage of a ball's outline, from its discriminant: distance to the outline in pixels, clamped; and by samples."""
    print("| radius, px | clamp of D over its slope | the same, with the circle's bend | small balls by their area | 4 samples | 8 | 16 |")
    print("|---|---|---|---|---|---|---|")
    grid = (np.arange(64) + .5) / 64 - .5
    gx, gy = np.meshgrid(grid, grid)
    grids = {4: [(-.125, -.375), (.375, -.125), (-.375, .125), (.125, .375)]}
    grids[8] = [((i + .5) / 8 - .5, (int(f"{i:03b}"[::-1], 2) + .5) / 8 - .5) for i in range(8)]
    grids[16] = [((i + .5) / 16 - .5, (int(f"{i:04b}"[::-1], 2) + .5) / 16 - .5) for i in range(16)]
    for r in (.2, .4, .7, 1, 2, 5, 20, 200):
        n = 1500
        at = r + rng.uniform(-1.2, 1.2, n)
        at = np.abs(at)
        turn = rng.uniform(0, 2 * np.pi, n)
        x, y = at * np.cos(turn), at * np.sin(turn)
        true = ((x[:, None] + gx.ravel())**2 + (y[:, None] + gy.ravel())**2 < r * r).mean(1)
        D = r * r - x * x - y * y
        slope = 2 * np.hypot(x, y)
        c1 = np.clip(.5 + D / np.maximum(slope, 1e-9), 0, 1)
        dist = 2 * D / (slope + np.sqrt(np.maximum(slope**2 + 4 * D, 0)))
        c2 = np.clip(.5 + dist, 0, 1)
        full = min(1., np.pi * r * r)
        c3 = np.clip((.5 + dist) if r > .5 else full * np.clip(1.5 - np.hypot(x, y) - .0 * r, 0, 1), 0, 1)
        row = [np.sqrt(((c - true)**2).mean()) for c in (c1, c2, c3)]
        for k in (4, 8, 16):
            c = np.mean([((x + a)**2 + (y + b)**2 < r * r) for a, b in grids[k]], 0)
            row.append(np.sqrt(((c - true)**2).mean()))
        print(f"| {r} | " + " | ".join(f"{e:.3f}" for e in row) + " |")


def blur():
    """A soft ball that moves m of its radii within the shutter, seen at k moments (middles of their stretches), against 512."""
    print("| moved, radii | 1 moment | 2 | 4 | 8 | 1 of a longer ball |")
    print("|---|---|---|---|---|---|")
    x = np.linspace(-3, 3, 1201)
    see = lambda c: np.maximum(1 - (x - c)**2, 0)**2.5
    for m in (.1, .25, .5, 1, 2, 4):
        at = lambda k: np.mean([see(m * ((i + .5) / k - .5)) for i in range(k)], 0)
        true = at(512)
        row = [np.abs(at(k) - true).max() for k in (1, 2, 4, 8)]
        # a longer ball that spreads as far (second moment kept) and holds as much
        L = np.sqrt(1 + 8 * m * m / 12)                     # (1-x^2)^2.5 has the second moment 1/8
        row.append(np.abs(np.maximum(1 - (x / L)**2, 0)**2.5 / L - true).max())
        print(f"| {m} | " + " | ".join(f"{100 * e:.2f}%" for e in row) + " |")


if __name__ == "__main__":
    for name in sys.argv[1:] or ("densities", "order", "scatter", "shaded", "outline", "blur"):
        print(f"\n## {name}")
        globals()[name]()
