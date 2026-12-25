"""The look and the finish that the engine gives a frame of 3D, over linear light from any renderer: numpy alone, so Blender's own Python runs it.

    from film import Finish, film
    picture = film(light, Finish(bloom=.10, bloom_from=1, halation=.06, grain=.008), look="film", exposure=0, seed=frame)

`light`: height x width x 3, scene light, linear over sRGB's primaries, not tone-mapped (Cycles: Combined, Standard/Raw, EXR), noise-free:
a firefly glows. Returns sRGB codes 0 to 1, or with peak=1000/203 the light for PQ (white at 1, which is 203 nits).

    blender -b --python-exit-code 1 --python film.py -- IN.exr OUT.png [look=film] [exposure=0] [bloom=.1] [from=1] [halation=.06] [contrast=1] [pivot=.18] [saturation=1] [shadows=r,g,b] [lights=r,g,b] [grain=.008] [seed=N]

The order: exposure; the look (`film`, `vivid`, `soft`); bloom and halation, which start from the same light under the look as a screen 100
times as bright as white would show it (a flame 90 times white keeps a glow so; a look that ends at 5 takes it away); grade; the bend of what is above white; grain. The lens and the
shutter aren't here: take the renderer's own (README.md).

FILM_CUPY=1 in the environment does the same on an NVIDIA card through CuPy, several times as fast; `film` then returns a CuPy array.
"""
import math, os, sys
from dataclasses import dataclass
if os.environ.get("FILM_CUPY"): import cupy as np
else: import numpy as np

GLOWS_TO = 100.0           # the peak of the look that bloom starts from, the same for every output
LUMA = np.array([.2126, .7152, .0722])
TO_2020 = np.array([[.627403895934699, .3292830383778838, .043313065687417183], [.069097289358232, .9195403950754588, .011362315566309173], [.016391438875150224, .08801330787722578, .8955952532476239]])
INSET = np.array([[.856627153315983, .0951212405381588, .0482516061458583], [.137318972929847, .761241990602591, .101439036467562], [.11189821299995, .0767994186031903, .811302368396859]])
OUTSET = np.linalg.inv(np.array([[.899796955911611, .0871996192028351, .013003424885555], [.11142098895748, .875575586156966, .0130034248855548], [.11142098895748, .0871996192028349, .801379391839686]]))
FILM = np.array([[1.141732, -.128736, -.012996], [-.038268, 1.051264, -.012996], [-.038268, -.128736, 1.167004]])
FIT = (-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -.1718, .002857)
AGX = {"soft": (1.0, -12.47393, 4.026069), "film": (1.2, -12.969008, 3.530991)}


def enc(x):
    a = np.abs(x)
    return np.sign(x) * np.where(a <= .0031308, 12.92 * a, 1.055 * np.maximum(a, 1e-12) ** (1 / 2.4) - .055)


def dec(x):
    a = np.abs(x)
    return np.sign(x) * np.where(a <= .04045, a / 12.92, ((a + .055) / 1.055) ** 2.4)


# ---- the look: spikes/c4-pq-looks/looks.py on c4/pq-looks, which says why; at peak 1 the engine's of today

def _curve(name, x):
    power, low, high = AGX[name]
    t = np.clip((np.log2(np.maximum(x, 1e-10)) - low) / (high - low), 0, 1); y = np.zeros_like(t)
    for c in FIT: y = y * t + c
    return np.maximum(y, 0) ** (power * 2.2)


def _long(name, x, peak):
    d = 1e-4; a, b, c = (math.log(float(_curve(name, np.array(.18 * math.exp(s))))) for s in (-d, 0, d)); part = math.exp(b) / peak
    n = (c - a) / (2 * d) / (1 - part); z = x ** n
    return peak * z / (z + .18 ** n * (1 / part - 1))


def shown(light, look="film", peak=1.0):
    if look == "vivid":
        c = np.maximum(light, 0); low = c.min(-1, keepdims=True); c = c - np.where(low < .08, low - 6.25 * low * low, .04)
        top = c.max(-1, keepdims=True); d = peak - .76; to = np.where(top >= .76, peak - d * d / (np.maximum(top, .76) + d - .76), top)
        white = 1 - 1 / (.15 * (top - to) + 1); c = c * (to / np.where(top > 0, top, 1))
        return np.clip(c + (to - c) * white, 0, peak)
    x = np.maximum(np.maximum(light @ TO_2020.T, 0) @ INSET.T, 1e-10); up = np.maximum(x, .18)
    c = np.where(x > .18, _long(look, up, peak) * (_curve(look, up) / _long(look, up, 1.0)) ** (1 / peak ** 2), _curve(look, x)) ** (1 / 2.2)
    if look == "film": c = c @ FILM.T
    return np.clip(np.maximum(c @ OUTSET.T, 0) ** 2.2 @ np.linalg.inv(TO_2020).T, 0, peak)


# ---- the finish: cpp/render/loop/include/palladion/render/loop/finish.h on c4/finish

@dataclass
class Finish:
    bloom: float = 0.0         # how much of the light the lens scatters
    bloom_from: float = 1.0    # 0: all light, which veils the darks, as a real lens does; above: only what is brighter than this (1 is white)
    halation: float = 0.0      # how much of the light above white comes back red through the film
    contrast: float = 1.0      # about `pivot`, in light: .18 opens the lights and closes the darks, near 1 keeps white and deepens all below
    pivot: float = 0.18
    saturation: float = 1.0
    shadows: tuple = (0., 0., 0.)   # added to the dark part, encoded
    lights: tuple = (0., 0., 0.)    # added to the light part, encoded
    grain: float = 0.0


def _fast(n):
    """The next length of factors 2, 3 and 5: a prime one takes several times as long."""
    while True:
        m = n
        for p in (2, 3, 5):
            while m % p == 0: m //= p
        if m == 1: return n
        n += 1


def _gauss(a, sigma):
    """Without light past the edge, and how much of each pixel's width lies inside."""
    r = int(math.ceil(4.5 * sigma)); k = np.exp(-.5 * (np.arange(-r, r + 1) / sigma) ** 2); k /= k.sum(); inside = []
    for ax in (0, 1):
        n = a.shape[ax]; L = _fast(n + 2 * r); sh = [1, 1, 1]; sh[ax] = -1
        f = np.fft.rfft(k, L).reshape(sh); a = np.take(np.fft.irfft(np.fft.rfft(a, L, axis=ax) * f, L, axis=ax), np.arange(r, r + n), axis=ax)
        inside.append(np.convolve(np.ones(n), k)[r:r + n])
    return a, np.outer(*inside)[..., None]


def spread(a, widths, H):
    """A sum of Gaussians; past the frame's edge the light is what the widest of bloom's has near it."""
    far, w = _gauss(a, 95 * H); far = far / w; out = 0
    for sigma, share in widths:
        g, w = _gauss(a, sigma * H); out = out + share * (g + (1 - w) * far)
    return np.maximum(out, 0)


def film(light, f=Finish(), look="film", exposure=0.0, peak=1.0, seed=0):
    light = np.asarray(light, np.float64)[..., :3] * 2.0 ** exposure; H = light.shape[0] / 1080
    x = shown(light, look, peak)
    above = lambda v: v * np.maximum(1 - f.bloom_from / np.maximum(v.max(-1, keepdims=True), 1e-6), 0)
    if f.bloom or f.halation: glows = shown(light, look, GLOWS_TO)
    add = 0
    if f.bloom: add = f.bloom * (spread(above(glows), ((5, .40), (22, .33), (95, .27)), H) - above(x))
    if f.halation: add = add + f.halation * spread(np.maximum(glows.max(-1, keepdims=True) - max(f.bloom_from, 1), 0), ((7, .7), (20, .3)), H) * np.array([1, .22, .04])
    x = x + add
    if f.contrast != 1: x = x * (np.maximum((x @ LUMA)[..., None], 1e-6) / f.pivot) ** (f.contrast - 1)
    if f.saturation != 1: l = (x @ LUMA)[..., None]; x = l + f.saturation * (x - l)
    if any(f.shadows) or any(f.lights): e = enc(x); l = np.clip(e @ LUMA, 0, 1)[..., None]; x = dec(e + (1 - l) ** 3 * np.array(f.shadows) + l * l * np.array(f.lights))
    over = np.maximum(x.max(-1, keepdims=True) - 1, 0); y = np.maximum(x, 0) + .035 * over * np.exp(-over / 40); room = peak - 1
    y = np.where(y > 1, 1 + room * (1 - 1 / (1 + (y - 1) / room)), y) if room > .01 else np.minimum(y, 1)
    e = enc(np.where(over > 1e-6, y, x))
    if f.grain:
        g = np.random.default_rng(seed).standard_normal(x.shape); g = .75 * 1.7 * g.mean(-1, keepdims=True) + .25 * g; s = .62 * max(H, .7); g = _gauss(g, s)[0] * 2
        m = np.clip(e.mean(-1, keepdims=True), 0, 1); e = e + .8 * f.grain * (.35 + 2.6 * m * (1 - m)) * g
    return np.clip(e, 0, 1) if peak == 1 else np.clip(dec(e), 0, peak)


def main(argv):
    import OpenImageIO as oiio
    src, out, *rest = argv; given = dict(a.split("=", 1) for a in rest); f = Finish(bloom=.10, bloom_from=1.0, halation=.06, grain=.008)
    look, exposure, seed = given.pop("look", "film"), float(given.pop("exposure", 0)), int(given.pop("seed", 0))
    for k, v in given.items():
        k = {"from": "bloom_from"}.get(k, k); assert hasattr(f, k), k
        setattr(f, k, tuple(float(n) for n in v.split(",")) if k in ("shadows", "lights") else float(v))
    b = oiio.ImageBuf(src); assert not b.has_error, b.geterror(); p = film(np.asarray(b.get_pixels(oiio.FLOAT)), f, look, exposure, seed=seed)
    # Spread among neighbours what 8 bits are too coarse for, or dark air shows bands.
    p = np.clip(p + (np.random.default_rng(seed + 1).random(p.shape[:2] + (1,)) - .5) / 255, 0, 1).astype(np.float32); p = p.get() if hasattr(p, "get") else p
    o = oiio.ImageBuf(oiio.ImageSpec(p.shape[1], p.shape[0], 3, oiio.UINT8)); o.set_pixels(oiio.ROI(), np.ascontiguousarray(p)); assert o.write(out), o.geterror()


if __name__ == "__main__":
    main(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
