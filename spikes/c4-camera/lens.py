"""The camera and finish of C4's study: layers at depths, seen through one lens, finished as light.

Light is linear over sRGB's primaries, white at 1, not clamped. A layer is a premultiplied picture on a plane that faces
down +Z at a depth in metres. The camera stands at (x, y, z), looks along +Z, and has a focal length, an aperture and a
focus distance as a real one has. Each layer is moved, blurred along its motion and blurred by the lens by itself, and
only then laid over what is behind it: what a sharp layer hides is still there where a blurred one shows it.
"""
import math
from dataclasses import dataclass, field, replace
import numpy as np
from numba import njit
from scipy import fft

SENSOR = 0.036  # metres across


@dataclass
class Cam:
    x: float = 0.0
    y: float = 0.0
    z: float = 0.0
    focal: float = 0.050
    stop: float = 2.0
    focus: float = 10.0
    roll: float = 0.0
    rise: float = 0.0    # the lens shifted down: how far the horizon stands above the middle, in frame heights
    side: float = 0.0    # and sideways, in frame widths

    def px(self, depth, w):  # output pixels a metre at that distance
        return self.focal / SENSOR * w / depth

    def coc(self, depth, w):  # radius of the circle of confusion, in output pixels
        s, f = max(self.focus, self.focal * 1.01), self.focal
        return 0.5 * f * f / self.stop * abs(depth - s) / (depth * (s - f)) / SENSOR * w


@njit(cache=True, fastmath=True)
def _warp(src, out, m, weight):
    """Adds weight * src at (m0 x + m1 y + m2, m3 x + m4 y + m5) to out, bilinear, clear outside."""
    h, w, _ = src.shape
    H, W, _ = out.shape
    for y in range(H):
        for x in range(W):
            u = m[0] * x + m[1] * y + m[2]
            v = m[3] * x + m[4] * y + m[5]
            if u <= -1 or v <= -1 or u >= w or v >= h:
                continue
            i, j = int(math.floor(u)), int(math.floor(v))
            a, b = u - i, v - j
            for dj in range(2):
                jj = j + dj
                if jj < 0 or jj >= h:
                    continue
                wy = b if dj else 1 - b
                for di in range(2):
                    ii = i + di
                    if ii < 0 or ii >= w:
                        continue
                    k = weight * wy * (a if di else 1 - a)
                    if k == 0:
                        continue
                    for c in range(4):
                        out[y, x, c] += k * src[jj, ii, c]


def mips(img):
    out = [np.ascontiguousarray(img, np.float32)]
    while min(out[-1].shape[:2]) > 8 and len(out) < 7:
        a = out[-1]
        h, w = a.shape[0] // 2 * 2, a.shape[1] // 2 * 2
        a = a[:h, :w]
        out.append(((a[0::2, 0::2] + a[1::2, 0::2]) + (a[0::2, 1::2] + a[1::2, 1::2])) * 0.25)
    return out


@dataclass
class Layer:
    name: str
    depth: float                      # metres in front of the world's origin
    mpp: float                        # metres a pixel of the picture
    axis: tuple                       # the pixel that lies on x = y = 0
    levels: list = None               # mips of one picture, or
    frame: object = None              # frame -> mips, for a sequence
    motion: object = None             # time -> (dx, dy) in metres
    lit: float = 1.0
    blend: str = "over"           # or "add", "multiply": how it is laid on what is behind it, as light
    shutter: bool = True          # False: a drawn figure, sharp while it and the camera move
    figure: bool = False
    drift: tuple = (0.0, 0.0, 0.0, 0.0)   # metres a second along x, y and depth about the time drift[3], while the shutter is open
    ground: float = None          # a height: the picture lies flat there, x to the right and depth up from `depth`

    def at(self, n):
        return self.levels if self.frame is None else self.frame(n)


def _matrix(layer, cam, t, w, h, pad, scale, level):
    v = layer.drift; d = layer.depth + v[2] * (t - v[3]) - cam.z
    if d <= 0.02:
        return None
    px = cam.px(d, w) * scale              # target pixels a metre
    dx, dy = layer.motion(t) if layer.motion else (v[0] * (t - v[3]), v[1] * (t - v[3]))
    c, s = math.cos(cam.roll), math.sin(cam.roll)
    cx, cy = w * scale * (0.5 + cam.side) + pad - 0.5, h * scale * (0.5 - cam.rise) + pad - 0.5
    k = 1.0 / px / layer.mpp / 2 ** level  # picture pixels a target pixel
    # target -> metres on the plane -> the picture's pixels (its y goes down)
    ax = ((cam.x - dx) / layer.mpp + layer.axis[0] + 0.5) / 2 ** level - 0.5
    ay = (-(cam.y - dy) / layer.mpp + layer.axis[1] + 0.5) / 2 ** level - 0.5
    return np.array([k * c, k * s, ax - k * (c * cx + s * cy), -k * s, k * c, ay - k * (-s * cx + c * cy)], np.float64)


def aperture(radius, blades=9, turn=0.3):
    n = int(math.ceil(radius)) + 1
    ss = 8 if radius < 12 else 4
    g = (np.arange((2 * n + 1) * ss) + 0.5) / ss - n - 0.5
    X, Y = np.meshgrid(g, g)
    r, th = np.hypot(X, Y), np.arctan2(Y, X) + turn
    step = 2 * math.pi / blades
    edge = radius * math.cos(step / 2) / np.cos((th % step) - step / 2)
    edge = 0.65 * radius + 0.35 * edge                 # blades that are curved, as in most lenses
    k = ((r <= edge) * (1 + 0.25 * (r / radius) ** 4)).astype(np.float32)
    k = k.reshape(2 * n + 1, ss, 2 * n + 1, ss).sum((1, 3))
    return k / k.sum()


def convolve(img, kernel):
    H, W, C = img.shape
    n = kernel.shape[0]
    sh = (fft.next_fast_len(H + n - 1, True), fft.next_fast_len(W + n - 1, True))
    K = fft.rfft2(kernel, sh)
    out = np.empty_like(img)
    o = n // 2
    for c in range(C):
        out[..., c] = fft.irfft2(fft.rfft2(img[..., c], sh) * K, sh)[o:o + H, o:o + W]
    return out


def upsample2(a, H, W):
    out = np.zeros((H, W, a.shape[2]), np.float32)
    _warp4(a, out)
    return out


@njit(cache=True, fastmath=True)
def _warp4(src, out):
    h, w, C = src.shape
    H, W, _ = out.shape
    for y in range(H):
        v = min(max((y + 0.5) * 0.5 - 0.5, 0.0), h - 1.001)
        j = int(v)
        b = v - j
        for x in range(W):
            u = min(max((x + 0.5) * 0.5 - 0.5, 0.0), w - 1.001)
            i = int(u)
            a = u - i
            for c in range(C):
                out[y, x, c] = (1 - b) * ((1 - a) * src[j, i, c] + a * src[j, i + 1, c]) + b * ((1 - a) * src[j + 1, i, c] + a * src[j + 1, i + 1, c])


def draw_layer(layer, cam_at, n, t0, t1, w, h, lens=True, steps=None):
    """The layer over the shutter [t0, t1] through the lens: premultiplied light, h x w x 4, and what it took."""
    if layer.ground is not None: return draw_floor(layer, cam_at, n, t0, t1, w, h, lens, steps)
    mid = cam_at((t0 + t1) / 2)
    d = layer.depth - mid.z
    if d <= NEAR[1]:
        return None, {}
    r = min(mid.coc(d, w), 0.16 * h) if lens else 0.0
    half = r > 10
    scale = 0.5 if half else 1.0
    R = r * scale
    pad = int(math.ceil(R)) + 2 if R > 0.35 else 0
    W, H = int(w * scale) + 2 * pad, int(h * scale) + 2 * pad
    texel = 1.0 / (mid.px(d, w) * scale) / layer.mpp
    levels = layer.at(n)
    level = int(min(max(math.floor(math.log2(max(texel, 1e-6)) + 0.35), 0), len(levels) - 1))
    a, b = (_matrix(layer, cam_at(t), t, w, h, pad, scale, level) for t in (t0, t1))
    if a is None or b is None:
        return None, {}
    corners = np.array([[0, 0, 1], [W, 0, 1], [0, H, 1], [W, H, 1]], float).T
    move = np.abs((a - b).reshape(2, 3) @ corners).max() / max(abs(a[0]), 1e-9)
    if not layer.shutter: steps = 1
    if steps is None:
        steps = int(min(max(math.ceil(move / 1.25), 1), 96))
    # only the part of the frame the picture can reach
    lh, lw = levels[level].shape[:2]; e = int(math.ceil(R)) + 3 if R > 0.35 else 2
    box = []
    for m in (a, b):
        q = np.array([[m[0], m[1]], [m[3], m[4]]]); p = np.linalg.solve(q, np.array([[-1, lw, -1, lw], [-1, -1, lh, lh]]) - np.array([[m[2]], [m[5]]]))
        box.append((p[0].min(), p[1].min(), p[0].max(), p[1].max()))
    box = np.array(box); x0, y0 = max(int(box[:, 0].min()) - e, 0) // 2 * 2, max(int(box[:, 1].min()) - e, 0) // 2 * 2
    x1, y1 = min(int(box[:, 2].max()) + e + 1, W), min(int(box[:, 3].max()) + e + 1, H)
    if x1 - x0 < 1 or y1 - y0 < 1 or x1 <= pad or y1 <= pad or x0 >= W - pad or y0 >= H - pad: return None, {}
    out = np.zeros((y1 - y0, x1 - x0, 4), np.float32)
    for k in range(steps):
        t = t0 + (t1 - t0) * (k + 0.5) / steps if steps > 1 else (t0 + t1) / 2
        m = _matrix(layer, cam_at(t), t, w, h, pad, scale, level); m[2] += m[0] * x0 + m[1] * y0; m[5] += m[3] * x0 + m[4] * y0
        _warp(levels[level], out, m, 1.0 / steps)
    if R > 0.35:
        out = np.maximum(convolve(out, aperture(R)), 0)
    x2, y2, x3, y3 = max(x0, pad), max(y0, pad), min(x1, W - pad), min(y1, H - pad)
    out = np.ascontiguousarray(out[y2 - y0:y3 - y0, x2 - x0:x3 - x0]); at = (x2 - pad, y2 - pad)
    if half:
        out = upsample2(out, out.shape[0] * 2, out.shape[1] * 2) if min(out.shape[:2]) > 1 else np.repeat(np.repeat(out, 2, 0), 2, 1); at = (at[0] * 2, at[1] * 2)
    if d < NEAR[0]: out *= (d - NEAR[1]) / (NEAR[0] - NEAR[1])
    if layer.lit != 1.0:
        out[..., :3] *= layer.lit
    return out, dict(name=layer.name, at=at, radius=round(r, 1), move=round(float(move / scale), 1), steps=steps)


def over(front, back, blend="over"):
    a = np.clip(front[..., 3:4], 0, 1)
    if blend == "add": return front[..., :3] + back
    if blend == "multiply": return (front[..., :3] + 1 - a) * back
    return front[..., :3] + (1 - a) * back


NEAR = (0.20, 0.08)  # metres before the lens over which a layer fades


@njit(cache=True, fastmath=True)
def _floor(srcs, sizes, starts, out, dist, cam, f, cx, cy, mpp, axis, z0, height, weight):
    """Adds the picture that lies at `height`, seen by the camera: each row of the screen is at one distance."""
    H, W, _ = out.shape
    for y in range(H):
        s = (y - cy) / f
        if s <= 1e-5: continue
        d = (cam[1] - height) / s
        dist[y] = d
        cell = d / f / mpp
        deep = d * d / (f * (cam[1] - height)) / mpp       # texels a pixel covers in depth
        level = min(max(int(math.floor(math.log2(max(cell, 1e-6)) + 0.4)), 0), len(sizes) - 1)
        k = 2.0 ** level; h, w = sizes[level]; at = starts[level]
        taps = int(min(max(math.ceil(deep / k), 1), 24))
        for q in range(taps):
            v = (axis[1] - ((cam[2] + d - z0) / mpp + deep * ((q + 0.5) / taps - 0.5)) + 0.5) / k - 0.5
            j = int(math.floor(v)); b = v - j
            for x in range(W):
                u = (((x - cx) / f * d + cam[0]) / mpp + axis[0] + 0.5) / k - 0.5
                i = int(math.floor(u)); a = u - i
                for dj in range(2):
                    jj = j + dj
                    if jj < 0 or jj >= h: continue
                    for di in range(2):
                        ii = i + di
                        if ii < 0 or ii >= w: continue
                        g = weight / taps * (b if dj else 1 - b) * (a if di else 1 - a)
                        o = at + (jj * w + ii) * 4
                        for c in range(4): out[y, x, c] += g * srcs[o + c]


RUNGS = (0.0, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0)


def draw_floor(layer, cam_at, n, t0, t1, w, h, lens=True, steps=None, until=None):
    """A layer that lies flat: its blur changes from row to row, mixed between the rungs of a ladder of blurred ones."""
    mid = cam_at((t0 + t1) / 2); levels = layer.at(n)
    srcs = np.concatenate([l.ravel() for l in levels]); sizes = np.array([l.shape[:2] for l in levels], np.int64)
    starts = np.concatenate([[0], np.cumsum([l.size for l in levels])[:-1]]).astype(np.int64)
    pad = 48; H, W = h + 2 * pad, w + 2 * pad; f = mid.focal / SENSOR * w
    a, b = cam_at(t0), cam_at(t1); near = f * (mid.y - layer.ground) / (h * (0.5 + mid.rise)) if mid.y > layer.ground else 1
    move = (abs(a.x - b.x) + abs(a.z - b.z)) * f / max(near, .3) + h * (abs(a.rise - b.rise) + abs(a.side - b.side))
    if steps is None: steps = int(min(max(math.ceil(move / 1.5), 1), 48))
    out, dist = np.zeros((H, W, 4), np.float32), np.full(H, 1e9)
    for k in range(steps):
        c = cam_at(t0 + (t1 - t0) * (k + .5) / steps)
        _floor(srcs, sizes, starts, out, dist, np.array([c.x, c.y, c.z]), c.focal / SENSOR * w, w * (.5 + c.side) + pad - .5, h * (.5 - c.rise) + pad - .5, layer.mpp, np.array(layer.axis, np.float64), layer.depth, layer.ground, 1.0 / steps)
    if until is not None:                # only what lies before a standing layer, to be laid over its feet again
        out[(dist > 1e8) | (dist > until)] = 0
    if lens:
        r = np.array([min(mid.coc(d, w), RUNGS[-1]) for d in dist]); r[dist > 1e8] = mid.coc(1e8, w)
        need = [k for k, g in enumerate(RUNGS) if (r >= (RUNGS[k - 1] if k else -1)).any() and (r <= (RUNGS[k + 1] if k + 1 < len(RUNGS) else 1e9)).any()]
        blurred = {k: out if RUNGS[k] == 0 else convolve(out, aperture(RUNGS[k])) for k in need}
        mixed = np.zeros_like(out)
        for y in range(H):
            k = min(int(np.searchsorted(RUNGS, r[y], side="right")) - 1, len(RUNGS) - 2); m = (r[y] - RUNGS[k]) / (RUNGS[k + 1] - RUNGS[k])
            mixed[y] = (1 - m) * blurred.get(k, out)[y] + (m * blurred[k + 1][y] if m > 0 and k + 1 in blurred else 0)
        out = np.maximum(mixed, 0)
    return out[pad:-pad, pad:-pad], dict(name=layer.name, radius=-1, move=round(float(move), 1), steps=steps)


# ---- the finish ------------------------------------------------------------------------------------------------------

def enc(x):
    a = np.abs(x)
    return np.sign(x) * np.where(a <= 0.0031308, 12.92 * a, 1.055 * np.power(np.maximum(a, 1e-12), 1 / 2.4) - 0.055)


def dec(x):
    a = np.abs(x)
    return np.sign(x) * np.where(a <= 0.04045, a / 12.92, np.power((a + 0.055) / 1.055, 2.4))


def shrink(a, k):
    h, w = a.shape[0] // k * k, a.shape[1] // k * k
    return a[:h, :w].reshape(h // k, k, w // k, k, -1).mean((1, 3))


def spread(img, sigma):
    """A Gaussian, on a coarser grid where it is wide."""
    from scipy.ndimage import gaussian_filter, zoom
    k = max(1, min(16, int(2 ** math.floor(math.log2(max(sigma / 3, 1))))))
    if k == 1:
        return gaussian_filter(img, (sigma, sigma, 0), mode="nearest", truncate=3.5)
    H, W, C = img.shape
    P = (-H % k, -W % k)
    a = np.pad(img, ((0, P[0]), (0, P[1]), (0, 0)), mode="edge")
    a = gaussian_filter(shrink(a, k), (sigma / k, sigma / k, 0), mode="nearest", truncate=3.5)
    while k > 1:
        a = upsample2(np.ascontiguousarray(a.astype(np.float32)), a.shape[0] * 2, a.shape[1] * 2)
        k //= 2
    return a[:H, :W]


@dataclass
class Finish:
    bloom: float = 0.07        # of the light, scattered by the lens
    bloom_from: float = 0.0    # 0: all the light is scattered, as in a real lens, which veils the darks; above: only what is brighter than this
    halation: float = 0.10     # of the light above white, that comes back red through the film
    grain: float = 0.022
    exposure: float = 0.0      # stops
    contrast: float = 1.0      # about `pivot`: at 0.18 it opens the lights and closes the darks, near white it keeps white and deepens all below
    pivot: float = 0.18
    saturation: float = 1.0
    shadows: tuple = (0.0, 0.0, 0.0)   # added to the dark part, encoded
    lights: tuple = (0.0, 0.0, 0.0)    # added to the light part, encoded
    peak: float = 1.0          # of the screen, over white: 1 for an ordinary one, 4.93 for 1,000 nits


def scatter(light, f):
    """What the lens and the film spread. The sharp part keeps its edges; the spread part is smooth."""
    H = light.shape[0] / 1080
    out = light
    if f.bloom:
        src = light if not f.bloom_from else light * np.maximum(1 - f.bloom_from / np.maximum(light.max(-1, keepdims=True), 1e-6), 0).astype(np.float32)
        s = 0.40 * spread(src, 5 * H) + 0.33 * spread(src, 22 * H) + 0.27 * spread(src, 95 * H)
        out = light + f.bloom * (s - src)
    if f.halation:
        hot = np.maximum(light.max(-1, keepdims=True) - max(f.bloom_from, 1), 0).astype(np.float32)
        g = spread(hot, 7 * H) * 0.7 + spread(hot, 20 * H) * 0.3
        out = out + f.halation * g * np.array([1.0, 0.22, 0.04], np.float32)
    return out


def grade(light, f):
    x = light * 2.0 ** f.exposure
    if f.contrast != 1:
        L = np.maximum(x @ np.array([0.2126, 0.7152, 0.0722], np.float32), 1e-6)[..., None]
        x = x * (f.pivot * (L / f.pivot) ** f.contrast / L)
    if f.saturation != 1:
        L = (x @ np.array([0.2126, 0.7152, 0.0722], np.float32))[..., None]
        x = L + f.saturation * (x - L)
    if any(f.shadows) or any(f.lights):
        e = enc(x)
        L = np.clip(e @ np.array([0.2126, 0.7152, 0.0722], np.float32), 0, 1)[..., None]
        x = dec(e + (1 - L) ** 3 * np.array(f.shadows, np.float32) + L * L * np.array(f.lights, np.float32) * (L < 1.01))
    return x


def screen(light, peak):
    """To a screen whose brightest is `peak`. Up to white nothing changes. What is brighter runs over a little into the other
    channels, and each channel then bends towards the peak by itself: a flame goes from orange to yellow to white, paper to white."""
    x = np.maximum(light, 0)
    over_ = np.maximum(x.max(-1, keepdims=True) - 1, 0)
    x = x + 0.035 * over_ * np.exp(-over_ / 40)
    room = peak - 1
    return np.where(x > 1, 1 + room * (1 - 1 / (1 + (x - 1) / room)), x) if room > 0.01 else np.minimum(x, 1)


def film_grain(shape, seed, H):
    from scipy.ndimage import gaussian_filter
    g = np.random.default_rng(seed).standard_normal(shape[:2] + (3,), np.float32)
    g = 0.75 * g.mean(-1, keepdims=True) * 1.7 + 0.25 * g
    return gaussian_filter(g, (0.62 * H, 0.62 * H, 0)) * 2.0


def finish(light, f, seed):
    H = light.shape[0] / 1080
    x = screen(grade(scatter(light, f), f), f.peak)
    if f.grain:
        e = enc(x)
        L = np.clip(e.mean(-1, keepdims=True), 0, 1)
        x = np.maximum(dec(e + f.grain * film_grain(light.shape, seed, max(H, 0.7)) * (0.35 + 2.6 * L * (1 - L)) * 0.8), 0)
    return x
