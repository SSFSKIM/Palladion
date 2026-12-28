"""Reader for 1e25204b04, cpp/render/source/src/sums.cpp. Input: directory of
*.told and *.frame. The image is the mean of four film looks; no finishing LUT.
"""

import json
from pathlib import Path

import numpy as np
from fit import Pixel, luma


def film(rgb):
    # Vectorized SDR film-2, shaders/common/palladion/looks.slang.
    def ease(x):
        x = x.clip(0, 1)
        return x * x * (3 - 2 * x)

    def transform(m, x):
        return x @ np.asarray(m, dtype=x.dtype).T

    def display(x):
        return transform(
            [
                [1.660491, -0.58764114, -0.07284986],
                [-0.12455047, 1.1328999, -0.00834942],
                [-0.01815076, -0.1005789, 1.11872966],
            ],
            x,
        )

    c = display(rgb).clip(0)
    m = c.max(axis=-1, keepdims=True).clip(1.0e-10)
    inset = transform(
        [
            [0.85662715, 0.09512124, 0.048251606],
            [0.13731897, 0.76124199, 0.10143904],
            [0.11189821, 0.076799419, 0.81130237],
        ],
        rgb.clip(0),
    )
    x = np.concatenate([inset, m], axis=-1)
    t = ((np.log2(x.clip(1.0e-10)) + 12.969008) / 16.499999).clip(0, 1)
    v = (
        np.polyval(np.asarray([-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857], dtype=x.dtype), t).clip(
            0
        )
        ** 1.2
    )
    out = (
        transform(
            [
                [1.2917107, -0.25925184, -0.032458848],
                [-0.20503712, 1.237496, -0.032458848],
                [-0.20503712, -0.25925184, 1.464289],
            ],
            v[..., :3],
        ).clip(0)
        ** 2.2
    )
    f = display(out).clip(0, 1)
    top = np.maximum(v[..., 3:4] ** 2.2, f.max(axis=-1, keepdims=True))
    q = c / m
    far = (m - 1).clip(0)
    red, green, blue = np.split(np.sqrt(q), 3, axis=-1)
    hue = np.where(
        (green > red) & (red > blue),
        2 - (red - blue) / (green - blue).clip(1.0e-9),
        (green - blue) / (red - blue).clip(1.0e-9),
    )
    skin = ease((hue - 0.06) / 0.30) * ease((1.3 - hue) / 0.8) * ease(blue * 5)
    mix = (0.75 - 0.25 * ease(far)) * ease((top - 0.12) / 0.43) * (1 - skin)
    return f + mix * (top * (1 + (q - 1) / (1 + 0.06 * far)) - f)


class Record:
    def __init__(self, path):
        self.path = Path(path)
        with self.path.open("rb") as f:
            meta = json.loads(f.read(1024))
        self.h = h = meta["height"]
        self.w = w = meta["width"]
        self.samples = meta["samples"]
        half = np.memmap(self.path, dtype="<f2", mode="r", offset=1024, shape=(84, h, w))
        self.geo = np.memmap(self.path, dtype="<f4", mode="r", offset=1024 + 168 * h * w, shape=(8, h, w))
        self.ids = np.memmap(self.path, dtype="<u4", mode="r", offset=1024 + 200 * h * w, shape=(4, h, w))
        self.placed = np.fromfile(
            self.path, dtype=[("id", "<u4"), ("instance", "<u4"), ("m", "<f4", (3, 4))], offset=1024 + 216 * h * w
        )
        self.camera = Path(str(self.path).rsplit("-", 1)[0] + ".frame")

        def layer(i, n=3):
            return half[i : i + n].transpose(1, 2, 0).astype("f", order="C")

        whole = layer(0, 16).reshape(h, w, 4, 4)
        quiet = layer(24, 12).reshape(h, w, 4, 3)
        shaded = layer(36, 12).reshape(h, w, 4, 3)
        assert np.isfinite(whole).all() and np.isfinite(shaded).all() and np.isfinite(quiet).all()
        glints = layer(16, 8).reshape(h, w, 4, 2)
        self.shown = layer(81)
        self.cover = whole[..., 3]
        light = whole[..., :3]
        # Glint metadata gives a scalar, not a separate RGB. As heldFor,
        # use the quarter's hue for the two populations. Preserve the bright
        # contribution separately; fit the low part with its own support.
        y = luma(light)
        high = np.minimum(glints[..., 0], y)
        share = np.minimum(glints[..., 1], self.cover)
        valid = (share > 0) & (self.cover > share)
        high = np.where(valid, high, 0)
        share = np.where(valid, share, 0)
        frac = high / y.clip(1.0e-10)
        bright = light * frac[..., None]
        self.bright = np.zeros_like(self.shown)
        active = share > 0
        if np.any(active):
            hdr = film(bright[active] / share[active, None])
            np.add.at(self.bright, active.nonzero()[:2], hdr * share[active, None] * 0.25)
        self.shown += self.bright
        self.mask = 1 - share
        # Subtract the same contribution before taking differences. Keep a
        # lamp no darker than black in the presence of a held highlight.
        matte, mirror = layer(57), layer(60)
        own = layer(48)
        rms = layer(76, 4)

        def var(i, x):
            return (rms[..., i] ** 2 - luma(x) ** 2).clip(0) / max(self.samples - 1, 1)

        self.p = Pixel(
            light - bright,
            (quiet - bright).clip(0),
            (shaded - bright).clip(0),
            self.cover - share,
            layer(63),
            layer(66),
            layer(69),
            self.geo[3],
            half[72].astype("f"),
            var(2, matte) + var(3, mirror),
            matte,
            mirror,
            own,
            var(1, shaded.mean(2) - own),
        )
        self.v_matte = var(2, matte)
        self.v_mirror = var(3, mirror)

    def look(self, x):
        out = self.shown.copy()
        for i in range(4):
            c = self.mask[..., i, None]
            out += 0.25 * c * film(x[..., i, :] / c.clip(1e-8))
        return out.clip(0, 1)
