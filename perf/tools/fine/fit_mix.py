"""Check the price model using the ordinary and independent-look maps.

Usage: python -I fit_mix.py MAPS1 MAPS3. Times in seconds for 1080p.
"""

import sys
from pathlib import Path

import numpy as np

N = np.array([4, 8, 12, 16, 20, 24, 32, 40, 48, 64, 80, 96, 128, 192, 256, 384, 512, 768, 1024, 2048, 4096])
L = np.array([0, 8, 16, 32, 64, 128, 192, 256, 384, 512, 768, 1024, 2048, 4096])
rates = {
    "music_ne-157": (25.2, 4.5),
    "music_ne-250": (25.2, 4.5),
    "music_ne-400": (25.2, 4.5),
    "container_port_ne-700": (28.6, 4.6),
    "drawn_and_strange_ne-200": (41.5, 7.0),
}


def grid(squared):
    # Linear interpolation of log(N*MSE) versus log2(N); the endpoint
    # product stays fixed outside the measured interval.
    t = np.clip(np.log2(N) - 4, 0, 2)
    weights = np.maximum(0, 1 - abs(t[:, None] - np.arange(3)))
    v = np.log(squared.clip(1e-4) * np.array([16, 32, 64])[:, None])
    return np.exp(weights @ v) / N[:, None]


def estimate(errors, added, path, raster):
    # For each path count solve for the minimum number of extra looks
    # analytically, then round up to the measured search grid.
    spare = 9 - errors
    minimum = np.where(spare > 0, 64 * added / spare.clip(1e-14) - N[:, None], np.inf)
    positions = np.searchsorted(L, minimum)
    bought = np.append(L, np.inf)[positions]
    adaptive = (N[:, None] * path + 10.9 * bought).min(0).mean() / 1000
    whole = []
    for count in L:
        steps = np.where(bought <= count, N[:, None], np.inf).min(0)
        whole.append((steps.mean() * path + count * raster) / 1000)
    i = np.argmin(whole)
    return int(L[i]), whole[i], adaptive, whole[0]


def evaluate(a, c, scene):
    def read(folder, stem):
        return np.load(folder / f"{scene}-{stem}.npy", allow_pickle=False).astype(float)

    noise = read(a, "noise").ravel()

    def samples(key, kind=""):
        folder = c if key == "looks" else a
        return np.stack([read(folder, f"s1-{n}-{key}{kind}") for n in [16, 32, 64]])

    def tiles(key):
        return samples(key).reshape(3, -1) - noise

    path, raster = rates[scene]

    def mono(key):
        valid = grid(tiles(key)) <= 9
        return np.where(valid, N[:, None], np.inf).min(0).mean() * path / 1000

    known = grid(tiles("known"))
    change = (tiles("looks") - tiles("known")).mean(0)
    d = samples("looks", ".pic") - samples("known", ".pic")
    direct = (d[:, :536] ** 2).reshape(3, 67, 8, 120, 8).mean((0, 2, 4)).ravel()
    print(
        scene,
        "raw/own",
        round(mono("raw"), 3),
        round(mono("own"), 3),
        "signed / floor zero / direct RMS",
        *np.round(np.sqrt([change.mean(), change.clip(0).mean(), direct.mean()]), 3),
        "negative fraction",
        round(float((change < 0).mean()), 3),
    )
    for label, v in (("excess", change.clip(0)), ("difference", direct)):
        values = estimate(known, v, path, raster)
        print(scene, label, "looks / raster / adaptive / no extra", *np.round(values, 3), flush=True)


if __name__ == "__main__":
    for f in rates:
        evaluate(Path(sys.argv[1]), Path(sys.argv[2]), f)
