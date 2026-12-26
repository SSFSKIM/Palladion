"""The paper, drawn in numbers: red on one side and blue on the other, with a dragon's scales printed on it, in gold and in pale blue."""

import numpy as np

ACROSS = 4                                    # scales along one stretch, so that they go on over a crease


def cloud(rng, shape, cell):
    """Smooth noise from -1 to 1 that repeats at the picture's sides, about `cell` pixels coarse."""
    h, w = shape
    f = np.fft.rfft2(rng.standard_normal(shape))
    fy, fx = np.fft.fftfreq(h)[:, None], np.fft.rfftfreq(w)[None]
    cy, cx = (cell, cell) if np.isscalar(cell) else cell
    n = np.fft.irfft2(f * np.exp(-2 * ((np.pi * fy * cy / 2) ** 2 + (np.pi * fx * cx / 2) ** 2)), shape)
    return np.clip(n / (3 * n.std()), -1, 1)


def linear(colour):
    c = np.array([int(colour[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return np.where(c > .04045, ((c + .055) / 1.055) ** 2.4, c / 12.92)


def encoded(c):
    c = np.clip(c, 0, 1)
    return np.where(c > .0031308, 1.055 * c ** (1 / 2.4) - .055, 12.92 * c)


def scales(w, h, high):
    """How much gold lies at each pixel, 0 to 1, and how near the lower rim of its scale the pixel is."""
    r = 1 / ACROSS / 2                                                   # a scale's radius
    y, x = np.mgrid[0:h, 0:w]
    x, y = (x + .5) / w, (1 - (y + .5) / h) * high
    ink, depth = np.zeros((h, w)), np.zeros((h, w))
    done = np.zeros((h, w), bool)
    step = r * .62
    px = 1 / w
    top = int(high / step) + 3
    for row in range(-3, top):                                           # the lower rows lie over the upper ones
        cy = row * step
        cx = (np.floor(x / (2 * r) + (.5 if row % 2 else 0)) + (0 if row % 2 else .5)) * 2 * r
        d = np.hypot(x - cx, y - cy)
        mine = ~done & (d < r) & (y > cy - 1e-9)
        for ring, wide in ((.968, .026), (.76, .010), (.54, .010), (.30, .012)):
            line = np.clip((wide * r - np.abs(d - ring * r)) / px + .5, 0, 1)
            ink = np.where(mine, np.maximum(ink, line), ink)
        depth = np.where(mine, d / r, depth)
        done |= mine
    return ink, depth


def atlas(width=2048, high=.765, red="#a30a1a", blue="#0f3a68", line="#f4b850", pale="#4fa6d2"):
    """Two pictures as one, the red side above the blue, and beside its colours how metallic and how rough it is."""
    h = round(width * high)
    rng = np.random.default_rng(5)
    fibre = .5 * cloud(rng, (h, width), (3, 26)) + .5 * cloud(rng, (h, width), (22, 3))
    mottle = cloud(rng, (h, width), 160)
    ink, depth = scales(width, h, high)
    worn = np.clip(1.05 + .35 * cloud(rng, (h, width), 7) + .25 * mottle, .55, 1)       # gold that has not taken everywhere
    ink = .9 * ink * worn
    shade = 1 + .07 * fibre + .06 * mottle - .13 * (1 - depth) + .05 * depth
    first = linear(red) * shade[..., None] * (1 - ink[..., None]) + linear(line) * ink[..., None]
    second = linear(blue) * shade[..., None] * (1 - ink[..., None]) + linear(pale) * ink[..., None]
    colour = np.vstack([first, second])
    metal = np.vstack([.6 * ink, .25 * ink])
    rough = np.vstack([.82 + .05 * fibre - .40 * ink] * 2)
    byte = lambda a: np.round(255 * np.clip(a, 0, 1)).astype(np.uint8)    # noqa: E731
    return byte(encoded(colour)), byte(metal), byte(rough)


if __name__ == "__main__":
    from PIL import Image
    import sys
    c, m, r = atlas()
    Image.fromarray(c).resize((1024, len(c) // 2)).save(sys.argv[1])
