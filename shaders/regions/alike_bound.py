"""How far the mean of four samples' pictures lies from the picture of their mean, at worst: where alike.slang's numbers are from.

    python alike_bound.py [LOOK...]      numpy alone; prints codes of 10 bits, of which half a one is the bound

A look on PQ is measured in the same codes, sRGB's, carried on above white: what can be seen there is as large a share of the light as
beside it, whatever the file counts in.

A search: random colours of light and four samples of each, then again and again about the worst that it has found. A look that is
changed, or a new one, is run through it, and the constants follow. Exposure is only another brightness here.
"""
import sys
import numpy as np

ALIKE, DARK = 1 / 1024, 1 / 65536  # alike.slang's
rng = np.random.default_rng(1)
WIDE = np.array([[0.627403895934699, 0.3292830383778838, 0.043313065687417183], [0.069097289358232, 0.9195403950754588, 0.011362315566309173], [0.016391438875150224, 0.08801330787722578, 0.8955952532476239]])
NARROW = np.linalg.inv(WIDE)
P3 = np.array([[0.822461968714362, 0.177538031285638, 0], [0.033194198850962, 0.966805801149038, 0], [0.01708263072112, 0.072397440663963, 0.910519928614917]])
INSET = np.array([[0.856627153315983, 0.0951212405381588, 0.0482516061458583], [0.137318972929847, 0.761241990602591, 0.101439036467562], [0.11189821299995, 0.0767994186031903, 0.811302368396859]])
OUTSET = np.array([[0.899796955911611, 0.0871996192028351, 0.013003424885555], [0.11142098895748, 0.875575586156966, 0.0130034248855548], [0.11142098895748, 0.0871996192028349, 0.801379391839686]])
SATURATION = np.array([[1.141732, -0.128736, -0.012996], [-0.038268, 1.051264, -0.012996], [-0.038268, -0.128736, 1.167004]])
Y0, S0, S0_SOFT = 0.2148482042, 0.8424002094, 0.7927609
PEAK_PQ = 1000 / 203


def curve(x, low, power):
    t = np.clip((np.log2(np.maximum(x, 1e-10)) - low) / 16.499999, 0, 1)
    p = t * -17.86 + 78.01
    for k in (-126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857): p = p * t + k
    return np.maximum(p, 0) ** (power * 2.2)


def film_curve(x, peak): return longer(x, peak, curve(x, -12.969008, 1.2), S0)


def longer(x, peak, y, slope):
    if peak == 1: return y
    n = slope / (1 - Y0 / peak)
    z = np.maximum(x, 1e-10) ** n
    return np.where(x > 0.18, peak * z / (z + 0.18**n * (peak / Y0 - 1)), y)


def film_1(light, peak=1.0):
    v = film_curve(np.maximum(light, 0) @ INSET.T, peak) ** (1 / 2.2)
    return np.clip(np.maximum(v @ (np.linalg.inv(OUTSET) @ SATURATION).T, 0) ** 2.2 @ NARROW.T, 0, peak)


def soft(light, peak=1.0):
    x = np.maximum(light, 0) @ INSET.T
    v = longer(x, peak, curve(x, -12.47393, 1.0), S0_SOFT) ** (1 / 2.2)
    return np.clip(np.maximum(v @ np.linalg.inv(OUTSET).T, 0) ** 2.2 @ NARROW.T, 0, peak)


def ease(x):
    u = np.clip(x, 0, 1)
    return u * u * (3 - 2 * u)


def film_2(light, peak=1.0, p3=False):
    own, f = light @ NARROW.T, film_1(light, peak)
    c = np.maximum(own, 0)
    m = np.maximum(c.max(-1), 1e-10)
    q = c / m[..., None]
    t, e = np.maximum(film_curve(m, peak), f.max(-1)), 0.06 * np.maximum(m - 1, 0)
    e = (e / (1 + e))[..., None]
    held = 0.75 - 0.25 * ease(m - 1)
    r, g, b = np.moveaxis(np.sqrt(q), -1, 0)
    with np.errstate(all="ignore"):
        hue = np.where((g > r) & (r > b), 2 - (r - b) / (g - b), (g - b) / np.maximum(r - b, 1e-9))
    skin = ease((hue - 0.06) / 0.3) * ease((1.3 - hue) / 0.8) * ease(b / 0.2)
    out = f + (held * ease((t - 0.12) / 0.43) * (1 - skin))[..., None] * (t[..., None] * (q + (1 - q) * e) - f)
    if p3:
        d, y = np.maximum(own @ P3.T, 0) @ np.linalg.inv(P3).T / m[..., None], np.maximum(-own.min(-1), 0) / m
        out = out + (held * y / (y + 0.05) * t)[..., None] * (d - q) * (1 - e)
    return out


def vivid(light, peak=1.0):
    c = np.maximum(light @ NARROW.T, 0)
    x = c.min(-1, keepdims=True)
    c = c - np.where(x < 0.08, x - 6.25 * x * x, 0.04)
    p, d = c.max(-1, keepdims=True), peak - 0.76
    n = peak - d * d / np.maximum(p + d - 0.76, d)
    s = c * (n / np.maximum(p, 1e-9))
    return np.clip(np.where(p >= 0.76, s + (n - s) * (1 - 1 / (0.15 * np.maximum(p - n, 0) + 1)), c), 0, peak)


def srgb(v): return 1023 * np.where(v <= 0.0031308, 12.92 * v, 1.055 * np.maximum(v, 1e-12) ** (1 / 2.4) - 0.055)


def wide(v): return srgb(v @ WIDE.T)  # over the primaries that a PQ file has


LOOKS = {
    "film-1": (film_1, srgb), "film-2": (film_2, srgb), "film-2 on PQ": (lambda c: film_2(c, PEAK_PQ, True), wide),
    "soft": (soft, srgb), "soft on PQ": (lambda c: soft(c, PEAK_PQ), wide), "vivid": (vivid, srgb), "vivid on PQ": (lambda c: vivid(c, PEAK_PQ), wide),
    "reinhard": (lambda c: np.clip(np.maximum(c, 0) * (1 + np.maximum(c, 0) / 16) / (1 + np.maximum(c, 0)), 0, 1), srgb),
}


def codes_apart(code, a, b): return np.abs(code(a) - code(b)).max(-1)


def search(off_of, start, change, rounds=14, times=3, n=60000):
    """The most that `off_of` finds, among `start(n)`'s tries and then, over and over, about the worst of them."""
    most = 0.0
    for _ in range(times):
        tries = start(n)
        for k in range(rounds):
            off = off_of(*tries)
            most = max(most, off.max())
            i = rng.choice(np.argsort(off)[-n // 60:], n // 4)
            tries = change([t[i] for t in tries], 0.08 * 0.7**k + 0.002)
    return most


def colours(n):
    grey = rng.random((n, 1)) < 0.3
    return 2.0 ** rng.uniform(-16, 9, (n, 1)) * np.where(grey, 1.0, 2.0 ** rng.uniform(-8, 0, (n, 3)) * (rng.random((n, 3)) > 0.03))


def nudge(light, by): return light * 2.0 ** rng.normal(0, by, light.shape)


def tight(look, code, alike=ALIKE, dark=DARK):
    """alikeLight, or alikeMoving: `u` says where each sample is between the most of the light and the least that passes."""
    def start(n):
        u, way = rng.uniform(0, 1, (n, 4, 3)), rng.random((n, 1, 1))
        return colours(n), np.where(way < 0.4, np.round(u[:, :, :1]), np.where(way < 0.8, np.round(u), u))

    def off(top, u):
        s = np.maximum(top[:, None] - np.maximum(alike * top, dark)[:, None] * u, 0)
        return codes_apart(code, look(s).mean(1), look(s.mean(1)))

    return search(off, start, lambda t, by: (nudge(t[0], by), np.where(rng.random(t[1].shape) < 0.05, 1 - t[1], t[1])))


def asked(look, code):
    """sameCode, as shutter.slang's onePicture asks it: of the light that goes by `across` and `down` over the texels about a pixel, at the
    four of them, two and two; and what the pixel's places have of it, whether it goes on evenly or by one step in the middle."""
    corner = np.array([[0.5, 0.5], [-0.5, -0.5], [0.5, -0.5], [-0.5, 0.5]])
    lights = [np.array([[-0.125, -0.375], [0.375, -0.125], [-0.375, 0.125], [0.125, 0.375]])] + [np.array([a, [-a[0], -a[1]]]) for a in ([0.5, 0], [0, 0.5], [0.5, 0.5])]

    def start(n):
        way = 2.0 ** rng.uniform(-12, 1, (n, 1, 1)) * rng.uniform(-1, 1, (n, 2, 3))
        return colours(n), np.where(rng.random((n, 1, 1)) < 0.5, way[:, :, :1], way)

    def off(s, way):
        at = lambda where: look(np.maximum(s[:, None] * (1 + where @ way), 0))
        seen, ends = look(s), at(corner)
        y, far = np.maximum(seen, 0), np.maximum(np.abs(ends[:, :2].mean(1) - seen), np.abs(ends[:, 2:].mean(1) - seen))
        passes = (far <= np.minimum(np.sqrt(y) / 1000, y / 75) + 1e-6).all(-1)
        return np.where(passes, np.max([codes_apart(code, at(p).mean(1), seen) for p in lights], 0), 0)

    return search(off, start, lambda t, by: (nudge(t[0], by), t[1] * (1 + rng.normal(0, by, t[1].shape))))


if __name__ == "__main__":
    for name in sys.argv[1:] or LOOKS:
        look, code = LOOKS[name]
        print(f"{name}: alikeLight {tight(look, code):.2f}, alikeMoving {tight(look, code, 1 / 512, 1 / 32768):.2f}, sameCode {asked(look, code):.2f}", flush=True)
