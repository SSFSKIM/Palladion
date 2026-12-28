"""Light shared between neighbours in one frame (offline; C12-film-light, 2026-12-28).
The light of a quarter = glow + unblocked lamps x V + matte colour x E + mirrored colour x R; each ratio is a sum over a sum of a neighbourhood that grows by
steps (a trous, 5 x 5, steps 1 2 4 8 16), knows the edges of place, normal and roughness, and stops where the ratio differs by more than chance."""
import os, sys, time
import numpy as np
from numba import njit, prange
from told import Told
from look import film, codes

LUM = np.array([.2627, .6780, .0593], np.float32)
OUT = np.array([.2126, .7152, .0722])
ROOT = os.path.expanduser('~/film-light/traced/f10/') if os.path.exists(os.path.expanduser('~/film-light/traced/f10')) else os.path.expanduser('~/.local/share/palladion-film-light/told/')


def lum(a):
    return a @ LUM


if os.environ.get('TOLD'):
    ROOT = os.environ['TOLD'] + '/'


def there(f, kind, dirs=('.', 't', 'tB', 'tC', 'tD', 'tE')):
    return Told(next(p for p in (f'{ROOT}{d}/{f}-{kind}.told' for d in dirs) if os.path.exists(p)))


class Mean:
    """Several runs as one."""

    def __init__(s, *runs):
        n = sum(r.samples for r in runs)
        s.samples, s.cameras = n, runs[0].cameras
        for k in ('light', 'glint', 'base', 'lit', 'cover', 'glow', 'lamp_matte', 'lamp_mirrored', 'rest_matte', 'rest_mirrored', 'matte', 'mirrored', 'surfaces', 'shown', 'width'):
            setattr(s, k, sum(getattr(r, k) * (r.samples / n) for r in runs))
        s.normal = sum(r.normal * r.samples for r in runs) / n
        if hasattr(runs[0], 'b2'):
            for k in ('b2', 'l2', 'm2', 'c2', 'sky2', 'e2', 'r2', 'n2', 'hits2', 'width2'):
                setattr(s, k, sum(getattr(r, k) * (r.samples / n) for r in runs))
            w2 = [r.hits2 * r.samples for r in runs]
            t2 = np.maximum(sum(w2), 1e-9)
            s.at2 = sum(r.at2.astype(np.float64) * (x / t2)[..., None] for r, x in zip(runs, w2))
        for k in ('rms_base', 'rms_lit', 'rms_rest_matte', 'rms_rest_mirrored', 'rms_l2', 'rms_e2', 'rms_r2'):
            if hasattr(runs[0], k):
                setattr(s, k, np.sqrt(sum(getattr(r, k) ** 2 * (r.samples / n) for r in runs)))
        w = [r.surfaces * r.samples for r in runs]
        t = np.maximum(sum(w), 1e-9)
        s.at = sum(r.at.astype(np.float64) * (x / t)[..., None] for r, x in zip(runs, w))
        s.far = sum(r.far * (x / t) for r, x in zip(runs, w))


class Base:
    def __init__(s, t):
        s.t = t
        s.glow, s.matte, s.mirrored = t.glow, t.matte, t.mirrored
        s.n = (t.normal / np.maximum(np.linalg.norm(t.normal, axis=-1, keepdims=True), 1e-6)).astype(np.float32)
        s.at = (t.at - np.median(t.at.reshape(-1, 3), 0)).astype(np.float32)
        s.far, s.width = t.far.astype(np.float32), (t.width / np.maximum(t.surfaces, 1e-6)).astype(np.float32)
        s.unit = np.maximum(s.far, 1e-6) * float(t.cameras[0]['pixel'])
        s.logw = np.log(np.maximum(s.width, 1e-3))
        s.has = (t.surfaces > 0)


from look import A1, I, S as S_, O1, P6
A1_, I_, SO_ = A1.astype(np.float32), I.astype(np.float32), (O1 @ S_).astype(np.float32)
P_ = np.array(P6, np.float32)


@njit(fastmath=True)
def curve_(x):
    t = (np.log2(max(x, np.float32(1e-30))) + np.float32(12.969008)) / np.float32(16.499999)
    t = min(max(t, np.float32(0)), np.float32(1))
    p = P_[0]
    for k in range(1, 8):
        p = p * t + P_[k]
    return max(p, np.float32(0)) ** np.float32(2.64)


@njit(fastmath=True)
def ease_(x):
    u = min(max(x, np.float32(0)), np.float32(1))
    return u * u * (3 - 2 * u)


@njit(fastmath=True)
def film_(L0, L1, L2):
    """luminance of the look, display-linear"""
    v = np.empty(3, np.float32)
    for i in range(3):
        x = I_[i, 0] * max(L0, 0) + I_[i, 1] * max(L1, 0) + I_[i, 2] * max(L2, 0)
        v[i] = curve_(max(x, np.float32(1e-10))) ** np.float32(1 / 2.2)
    w = np.empty(3, np.float32)
    for i in range(3):
        w[i] = max(SO_[i, 0] * v[0] + SO_[i, 1] * v[1] + SO_[i, 2] * v[2], np.float32(0)) ** np.float32(2.2)
    F, c = np.empty(3, np.float32), np.empty(3, np.float32)
    for i in range(3):
        F[i] = min(max(A1_[i, 0] * w[0] + A1_[i, 1] * w[1] + A1_[i, 2] * w[2], np.float32(0)), np.float32(1))
        c[i] = max(A1_[i, 0] * L0 + A1_[i, 1] * L1 + A1_[i, 2] * L2, np.float32(0))
    m = max(c[0], c[1], c[2], np.float32(1e-10))
    q0, q1, q2 = c[0] / m, c[1] / m, c[2] / m
    t, e = max(curve_(m), F[0], F[1], F[2]), np.float32(.06) * max(m - 1, np.float32(0))
    e = e / (1 + e)
    h = (np.float32(.75) - np.float32(.25) * ease_(m - 1)) * ease_((t - np.float32(.12)) / np.float32(.43))
    r, g, b = np.sqrt(q0), np.sqrt(q1), np.sqrt(q2)
    if g > r and r > b:
        hue = 2 - (r - b) / (g - b)
    else:
        hue = (g - b) / max(r - b, np.float32(1e-9))
    h *= 1 - ease_((hue - np.float32(.06)) / np.float32(.30)) * ease_((np.float32(1.3) - hue) / np.float32(.8)) * ease_(b / np.float32(.2))
    G0, G1, G2 = t * (q0 + (1 - q0) * e), t * (q1 + (1 - q1) * e), t * (q2 + (1 - q2) * e)
    return np.float32(.2126) * (F[0] + h * (G0 - F[0])) + np.float32(.7152) * (F[1] + h * (G1 - F[1])) + np.float32(.0722) * (F[2] + h * (G2 - F[2]))


@njit(parallel=True, fastmath=True)
def picture_(glow, base, V, rest, glint, cover, light, shown):
    Q, H, W = cover.shape
    out = np.zeros((H, W), np.float32)
    for y in prange(H):
        for x in range(W):
            s = np.float32(0)
            for q in range(Q):
                a = np.empty(3, np.float32)
                for c in range(3):
                    a[c] = glow[y, x, c] + (base[q, y, x, c] - glow[y, x, c]) * V[y, x, c] + rest[y, x, c]
                share, bright = glint[q, y, x, 1], glint[q, y, x, 0]
                if share > 0 and cover[q, y, x] > share:
                    L = np.float32(.2627) * a[0] + np.float32(.6780) * a[1] + np.float32(.0593) * a[2]
                    was = np.float32(.2627) * light[q, y, x, 0] + np.float32(.6780) * light[q, y, x, 1] + np.float32(.0593) * light[q, y, x, 2]
                    hb = max(min(bright * L / max(was, np.float32(1e-6)), L), np.float32(0))
                    lo, hi = max(L - hb, np.float32(0)) / max(1 - share, np.float32(1e-6)) / max(L, np.float32(1e-12)), hb / share / max(L, np.float32(1e-12))
                    s += (1 - share) * film_(a[0] * lo, a[1] * lo, a[2] * lo) + share * film_(a[0] * hi, a[1] * hi, a[2] * hi)
                else:
                    s += film_(a[0], a[1], a[2])
            s = s / 4 + np.float32(.2126) * shown[y, x, 0] + np.float32(.7152) * shown[y, x, 1] + np.float32(.0722) * shown[y, x, 2]
            s = min(max(s, np.float32(0)), np.float32(1))
            out[y, x] = 255 * (np.float32(12.92) * s if s <= np.float32(.0031308) else np.float32(1.055) * s ** np.float32(1 / 2.4) - np.float32(.055))
    return out


F32 = lambda a: np.ascontiguousarray(a, np.float32)


def picture(base, V, E, R, mirrored=None):
    """codes of the picture's luminance; `mirrored`: the mirrored light itself instead of colour x R"""
    t = base.t
    rest = E * base.matte + (R * base.mirrored if mirrored is None else mirrored)
    return picture_(*map(F32, (base.glow, t.base, V, rest, t.glint, t.cover, t.light, t.shown)))


def raw(t):
    z = np.zeros_like(t.glow)
    return picture_(*map(F32, (z, t.light, z + 1, z, t.glint, t.cover, t.light, t.shown)))


def tiles(d):
    H, W = d.shape[0] // 8, d.shape[1] // 8
    return d[:H * 8, :W * 8].reshape(H, 8, W, 8).mean((1, 3))


class Judge:
    def __init__(s, A, B, paths, out=None):
        s.truth, s.noise, s.paths, s.out = (A + B) / 2, tiles((A - B) ** 2) / 4, paths, out

    def __call__(s, name, a, save=None):
        m = tiles((a - s.truth) ** 2)
        b = np.sqrt(np.maximum(m - s.noise.mean(), 0))
        need = s.paths * np.maximum((m - s.noise.mean()) / 9, 8 / s.paths).mean()
        print(f'  {name:58s} 1 in 1000 {np.quantile(b, .999):6.2f}  1 in 100 {np.quantile(b, .99):6.2f}  1 in 10 {np.quantile(b, .9):5.2f}  whole {np.sqrt((b ** 2).mean()):5.2f}  paths {need:6.1f}  mean {(a - s.truth).mean():+.2f}', flush=True)
        if save and s.out:
            np.save(f'{s.out}-{save}.npy', m.astype(np.float32))
        return need


@njit(parallel=True, fastmath=True, cache=True)
def step_of(num, den, l, v, n, at, unit, logw, has, step, k2, npow, ptol, rough, patch):
    H, W = l.shape
    k5 = np.array([1., 4., 6., 4., 1.], np.float32) / np.float32(16)
    N, D, Vn, S = np.zeros_like(num), np.zeros_like(den), np.zeros_like(v), np.zeros_like(v)
    for y in prange(H):
        for x in range(W):
            if not has[y, x]:
                N[y, x], D[y, x], Vn[y, x], S[y, x] = num[y, x], den[y, x], v[y, x], 1
                continue
            s = np.float32(0)
            for j in range(-2, 3):
                yy = y + j * step
                if yy < 0 or yy >= H:
                    continue
                for i in range(-2, 3):
                    xx = x + i * step
                    if xx < 0 or xx >= W or not has[yy, xx]:
                        continue
                    w = k5[j + 2] * k5[i + 2]
                    if i or j:
                        c = n[y, x, 0] * n[yy, xx, 0] + n[y, x, 1] * n[yy, xx, 1] + n[y, x, 2] * n[yy, xx, 2]
                        if c <= 0:
                            continue
                        off = abs((at[yy, xx, 0] - at[y, x, 0]) * n[y, x, 0] + (at[yy, xx, 1] - at[y, x, 1]) * n[y, x, 1] + (at[yy, xx, 2] - at[y, x, 2]) * n[y, x, 2])
                        e = npow[y, x] * (c - 1) - off / (ptol * unit[y, x] * step * max(abs(i), abs(j)))
                        if rough > 0:
                            e -= rough * abs(logw[yy, xx] - logw[y, x])
                        if e < -12:
                            continue
                        if k2 > 0:
                            m, q = np.float32(0), 0
                            for b in range(-patch, patch + 1):
                                for a in range(-patch, patch + 1):
                                    y1, x1, y2, x2 = y + b, x + a, yy + b, xx + a
                                    if y1 < 0 or y1 >= H or x1 < 0 or x1 >= W or y2 < 0 or y2 >= H or x2 < 0 or x2 >= W:
                                        continue
                                    vp, vq = v[y1, x1], v[y2, x2]
                                    d = l[y2, x2] - l[y1, x1]
                                    m += (d * d - vp - min(vp, vq)) / (np.float32(1e-8) + k2 * (vp + vq))
                                    q += 1
                            e -= max(m / q, 0)
                        w *= np.exp(e)
                    s += w
                    Vn[y, x] += w * w * v[yy, xx]
                    for c3 in range(3):
                        N[y, x, c3] += w * num[yy, xx, c3]
                        D[y, x, c3] += w * den[yy, xx, c3]
            S[y, x] = s
            for c3 in range(3):
                N[y, x, c3] /= s
                D[y, x, c3] /= s
            Vn[y, x] /= s * s
    return N, D, Vn, S


def box(a, r):
    for ax in (0, 1):
        c = np.cumsum(np.pad(a, [(r + 1, r) if k == ax else (0, 0) for k in range(a.ndim)], mode='edge'), axis=ax, dtype=np.float64)
        n = a.shape[ax]
        a = (np.take(c, np.arange(2 * r + 1, 2 * r + 1 + n), axis=ax) - np.take(c, np.arange(n), axis=ax)) / (2 * r + 1)
    return a.astype(np.float32)


def share(g, num, den, v, z, levels=5, k=1.0, npow=64, ptol=1.0, rough=0.0, patch=1, first=1):
    """The ratio num / den shared; v: the variance of the ratio's luminance at a pixel; z: what stands where there is nothing below."""
    num, den, v = num.astype(np.float32), den.astype(np.float32), v.astype(np.float32)
    npow = np.broadcast_to(np.float32(npow), v.shape).astype(np.float32)
    for level in range(levels):
        l = (lum(num) / np.maximum(lum(den), 1e-6)).astype(np.float32)
        num, den, v, S = step_of(num, den, l, v, g.n, g.at, g.unit, g.logw, g.has, first << level, k * k, npow, ptol, rough, patch)
    return ratio(num, den, z)


def ratio(n, d, z):
    c = 1e-6 if z else 1e-5
    return np.where(d > c, n / np.maximum(d, c), z).astype(np.float32)


def spread(t, rms, mean):
    return np.maximum(rms ** 2 - mean ** 2, 0) / (t.samples - 1)


def parts(t):
    """(sum above, sum below, what stands where there is nothing below)"""
    return ((np.maximum(t.lit.mean(0) - t.glow, 0), t.lamp_matte + t.lamp_mirrored, 1), (t.rest_matte, t.matte, 0), (t.rest_mirrored, t.mirrored, 0))


def chance(t, r=1):
    """variance of the luminance of each ratio at a pixel, from the samples' spread, evened over (2r+1)^2"""
    out = []
    for (n, d, z), rms in zip(parts(t), (t.rms_lit, t.rms_rest_matte, t.rms_rest_mirrored)):
        a, b = box(spread(t, rms, lum(n)), r), box(lum(d) ** 2, r)
        out.append(np.minimum(a / np.maximum(b, 1e-8), .25 if z else 1e6).astype(np.float32))
    return out


def chance2(A, B, r=3):
    """the same from two halves of the samples: what the ratios themselves differ by"""
    out = []
    for (n, d, z), (m, e, _) in zip(parts(A), parts(B)):
        a, b = lum(d), lum(e)
        diff = lum(n) - lum(m) - (lum(n) + lum(m)) / np.maximum(a + b, 1e-6) * (a - b)   # d(n/d) x d: each half's n off from the common ratio
        out.append(np.minimum(box(diff ** 2, r) / np.maximum(box((a + b) ** 2, r), 1e-8), .25 if z else 1e6).astype(np.float32))
    return out


class Rest:
    """What run N has beyond run N/2."""

    def __init__(s, whole, half):
        s.samples = whole.samples - half.samples
        for k in ('lit', 'glow', 'lamp_matte', 'lamp_mirrored', 'rest_matte', 'rest_mirrored', 'matte', 'mirrored'):
            setattr(s, k, 2 * getattr(whole, k) - getattr(half, k))


class Second:
    """What is known of the surface that is mirrored: from the paths themselves."""

    def __init__(s, t, g, wide=1.):
        h = np.maximum(t.hits2, 1e-6)
        s.n = (t.n2 / np.maximum(np.linalg.norm(t.n2, axis=-1, keepdims=True), 1e-6)).astype(np.float32)
        s.at = (t.at2 - np.median(t.at.reshape(-1, 3), 0)).astype(np.float32)
        on = np.linalg.norm(t.at2 - t.at, axis=-1).astype(np.float32)
        s.unit = ((g.far + on) * float(t.cameras[0]['pixel']) + wide * g.width ** 2 * on).astype(np.float32)
        s.logw = np.log(np.maximum(t.width2 / h, 1e-3)).astype(np.float32)
        s.has = t.hits2 > 0


def parts2(t):
    return ((t.l2, t.b2, 1, t.rms_l2), (t.e2, t.m2, 0, t.rms_e2), (t.r2, t.c2, 0, t.rms_r2))


def second(t, g2, k=2., levels=5, npow=16, ptol=1.):
    """V2, E2, R2: the ratios of the surface that is mirrored, shared along it"""
    out = []
    for i, (n, d, z, rms) in enumerate(parts2(t)):
        v = np.minimum(box(spread(t, rms, lum(n)), 1) / np.maximum(box(lum(d) ** 2, 1), 1e-10), .25 if z else 1e6)
        out.append(share(g2, n, d, v, z, levels=levels, k=k, npow=npow, ptol=ptol, rough=2. if i == 2 else 0.))
    return out


def mirrored_by(t, S2):
    V2, E2, R2 = S2
    return t.sky2 + t.b2 * V2 + t.m2 * E2 + t.c2 * R2


def mirrored_ratio(t, half, g, g2, k=2., k1=1., levels1=5, S2=None, **o):
    """what comes to the mirrored part of the first surface, over its colour: from the shared ratios behind it, then along the first surface where chance is left"""
    S2 = second(t, g2, k, **o) if S2 is None else S2
    M = mirrored_by(t, S2)
    if half is None or levels1 == 0:
        return ratio(M, t.mirrored, 0), S2
    A, B = mirrored_by(half, S2), None
    d = lum(A) - lum(M)                                        # half's off from the whole: var of the whole = var(half - whole) for nested halves
    da = lum(half.mirrored) - lum(t.mirrored)
    r = lum(M) / np.maximum(lum(t.mirrored), 1e-6)
    v = np.minimum(box((d - r * da) ** 2, 2) / np.maximum(box(lum(t.mirrored) ** 2, 2), 1e-10), 1e6)
    return share(g, M, t.mirrored, v, 0, levels=levels1, k=k1, rough=2., npow=np.clip(.4 / np.maximum(g.width, 1e-2) ** 2, 4, 1000), ptol=3.), S2


def body(g, r=2):
    import copy
    b = copy.copy(g)
    n = np.stack([box(g.n[..., c], r) for c in range(3)], -1)
    b.n = (n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)).astype(np.float32)
    return b


def need(ms, noise, floor=8):
    """paths for 3 codes in the mean over the blocks, from the error at the counts there are: straight in the logarithms between them, by halves for doubles beyond"""
    ns = sorted(ms)
    e = [np.maximum(ms[n] - noise, 1e-6) for n in ns]
    out = ns[-1] * e[-1] / 9
    for i in range(len(ns) - 2, -1, -1):
        s = np.clip(np.log(np.maximum(e[i], 9.) / 9) / np.maximum(np.log(np.maximum(e[i] / np.maximum(e[i + 1], 1e-9), 1.0001)), 1e-6), 0, 1)
        out = np.where(e[i + 1] <= 9, ns[i] * (ns[i + 1] / ns[i]) ** s, out)
    out = np.where(e[0] <= 9, ns[0] * e[0] / 9, out)
    return np.maximum(out, floor)
