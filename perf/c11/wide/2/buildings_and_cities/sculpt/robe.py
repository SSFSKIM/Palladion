"""The copper robe as a function: how far the sheet stands from the statue's axis, by the angle round it and the height.

`phi` is 0 straight ahead of her (-y) and grows towards her left (+x). `z` is metres above her feet.
"""
import numpy as np
from scipy.interpolate import PchipInterpolator

D = np.pi/180
#            z     a(x)  front back
PROFILE = np.array([
    (-0.5, 5.5, 5.15, 5.4), (0.0, 5.4, 5.05, 5.3), (1.5, 5.05, 4.7, 5.0), (5.0, 4.6, 4.4, 4.6), (9.0, 4.55, 4.4, 4.45),
    (13., 4.65, 4.3, 4.3), (17., 4.75, 4.05, 4.1), (19.5, 4.6, 3.75, 3.9), (22.0, 4.25, 3.6, 3.4), (23.6, 4.05, 3.35, 3.1),
    (24.8, 3.85, 2.85, 2.75), (25.7, 3.45, 2.35, 2.35), (26.4, 2.85, 1.95, 2.05), (27.0, 2.05, 1.7, 1.75), (27.6, 1.6, 1.5, 1.55),
    (28.6, 1.45, 1.4, 1.45)])
_a, _f, _b = (PchipInterpolator(PROFILE[:, 0], PROFILE[:, k]) for k in (1, 2, 3))


def smooth(a, b, x):
    t = np.clip((x - a)/(b - a), 0, 1)
    return t*t*(3 - 2*t)


def bump(x, w):
    return np.exp(-(x/w)**2)


def smax(a, b, k):
    h = np.clip(.5 + .5*(a - b)/k, 0, 1)
    return b + (a - b)*h + k*h*(1 - h)


def wave(x, seed):
    """Slow noise of one number."""
    r = np.random.default_rng(seed)
    return sum(np.sin(x*f*r.uniform(.8, 1.2) + r.uniform(0, 7))/f**.8 for f in (1, 2.1, 4.3))/2


_grid = np.linspace(-60, 60, 6001)


def slow_wave(x, seed):
    """`wave` read from a table."""
    return np.interp(x, _grid, wave(_grid, seed))


def pleats(u, v, edges, height, seed, skew=.0, sharp=2.4, wob=.25, sub=.35, slow=.25):
    """Tubes of cloth side by side along `v`: each is round on top and meets the next in a sharp valley. 0 to about 1 high."""
    r = np.random.default_rng(seed)
    n = len(edges) - 1
    w = np.diff(edges)
    u, v = (np.ascontiguousarray(q).ravel() for q in np.broadcast_arrays(u, v))
    b = [e + wob*np.mean(w)*slow_wave(v*slow + 3.1*i, seed + 50 + i) for i, e in enumerate(edges)]
    out = np.zeros(len(u))
    for i in range(n):
        c0, c1 = r.uniform(-.35, .35), r.uniform(.2, 1)
        at = np.nonzero((u >= b[i]) & (u < b[i + 1]))[0]
        if not len(at):
            continue
        lo, hi, y = b[i][at], b[i + 1][at], v[at]
        t = np.clip(2*(u[at] - lo)/(hi - lo) - 1, -1, 1)
        t = t + skew*(1 - t*t)
        h = height[i]*(1 + .3*slow_wave(y*slow*1.3 + 9*i, seed + 90 + i))
        tube = np.clip(1 - np.abs(t)**sharp, 0, 1)**.62
        c = c0 + .18*slow_wave(y*slow + i, seed + 130 + i)
        crease = np.exp(-((t - c)/.17)**2)*sub*c1*smooth(-.4, .5, slow_wave(y*slow*.8 + 5*i, seed + 170 + i))
        out[at] = h*(tube - crease*(1 - t*t))
    return out


def random_edges(a, b, n, seed, spread=.45):
    w = np.random.default_rng(seed).uniform(1 - spread, 1 + spread, n)
    return a + (b - a)*np.r_[0, np.cumsum(w)/w.sum()]


_rs = np.random.default_rng(11)
STOLA = random_edges(-180, 180, 27, 5)
STOLA_H = _rs.uniform(.55, 1.15, 27)
FAN = random_edges(-34, 128, 15, 21, .4)
FAN_H = _rs.uniform(.6, 1.15, 15)
ARM = random_edges(50, 150, 7, 31, .35)
ARM_H = _rs.uniform(.7, 1.2, 7)


def base(phi, z):
    a, f, b = _a(z), _f(z), _b(z)
    s, c = np.abs(np.sin(phi)), np.cos(phi)
    y = np.where(c > 0, f, b)
    n = 2.25
    return (s**n/a**n + np.abs(c)**n/y**n)**(-1/n)


def robe(phi, z):
    phi, z = np.broadcast_arrays(np.asarray(phi, float), np.asarray(z, float))
    shape = phi.shape
    phi, z = phi.ravel(), z.ravel()
    phi = (phi + np.pi) % (2*np.pi) - np.pi
    deg = phi/D
    r0 = base(phi, z)

    # The leg that she walks on: cloth lies taut over thigh and knee, and falls free from there.
    knee = bump(deg + 24 - .5*(z - 9), 17)*bump(z - 9.8, 5.2)
    taut = 1 - .72*bump(deg + 24 - .5*(z - 9), 15)*bump(z - 10.5, 4.6)

    # The long under-robe: upright pleats, deeper toward the feet, gathered at the waist.
    deep = (.24 + .36*smooth(17, 3, z))*smooth(27.2, 24.5, z)
    st = pleats(deg + .35*np.sin(z*.21)*4, z, STOLA, STOLA_H, 5, skew=.12)
    spread = 1 + .035*smooth(3, 0, z)                                   # it breaks on the ground
    stola = r0*spread + .62*knee + (st - .45)*deep*taut

    # The cloak: gathered on her left shoulder, it fans over the breast and the belly to her right hip.
    s = 4.55*phi
    gs, gz = 4.55*66*D, 26.6
    ds, dz = gs - s, gz - z
    rho = np.hypot(ds, dz)
    alpha = np.arctan2(ds, dz)/D
    sag = alpha + 9*np.sin(np.clip(rho/19, 0, 1)*np.pi)*smooth(5, 60, alpha)      # the folds hang through
    fan = pleats(sag, rho, FAN, FAN_H, 21, skew=.18, sharp=2.2, slow=.3, wob=.3)
    high = np.clip(.10 + .034*rho, 0, .62)*smooth(0, 3, rho)
    phase = pleats(sag, rho, FAN, np.ones(15), 21, skew=.18, slow=.3, wob=.3, sub=0)
    hem = 18.2 + 1.1*np.sin(sag*D*3.1) + .85*(phase - .5) + .55*np.sin(sag*D*17)
    on = smooth(hem + .10, hem - .10, rho)*smooth(-112, -100, deg)*smooth(80, 66, deg)
    lip = .22*bump(rho - hem + .32, .28)                                             # the edge of the cloth rolls out
    palla = r0 + .42 + .5*knee + (fan - .35)*high*(1 - .45*(1 - taut)) + lip
    palla = np.where(z > 25.2, palla - .42*smooth(25.2, 27.2, z), palla)

    # What falls from her left arm.
    drop = 8.6 + 1.5*np.abs(((deg - 52)/13.5) % 2 - 1) + .9*np.sin(deg*.13)
    af = pleats(deg, z, ARM, ARM_H, 31, skew=-.15)
    where = smooth(50, 64, deg)*smooth(152, 128, deg)
    out = (.35 + 1.45*bump(deg - 88, 34)*smooth(25.6, 21.5, z)*(.72 + .28*smooth(8, 20, z)))
    sleeve = r0 + out + (af - .4)*.62*smooth(25.8, 22, z)
    onarm = where*smooth(drop - .1, drop + .1, z)

    r = stola + (np.maximum(palla, stola + .16) - stola)*on
    r = r + (np.maximum(sleeve, r + .1) - r)*onarm

    # The neckline: low before the throat, high on the shoulders. Above it the cloth turns in and is gone.
    line = 26.05 + 1.0*smooth(8, 62, np.abs(deg - 6)) + .10*np.sin(deg*.21)
    r = r + .16*bump(z - line + .16, .17)
    r = r + (.95 - r)*smooth(line - .02, line + .30, z)

    # Beaten copper is never quite even.
    r = r + .016*np.sin(3.1*deg*D*4.6 + 1.7*z)*np.sin(2.3*z - 1.1*deg*D*4.6)
    return r.reshape(shape)


def point(phi, z, r):
    return np.stack([r*np.sin(phi), -r*np.cos(phi), z], -1)
