"""How a film's light holds still, and how far off it is:   swings.py EXACT ARM...   (folders of NUMBER.ppm, by pld-lit-film)

Of each arm less the exact, in codes of 255, luma. By tile of 24 pixels, over windows of 24 frames (.4 s): how many tiles swing by
more than .9 and .34 RMS about their own mean, and the worst swing and where. By pixel, over all frames: how far off on average,
and by how much one in a thousand is off. (3d-light's measure: perf/tools/sky_swings.py.)"""
import os
import sys

import numpy as np

T, W = 24, 24
LUMA = np.array([0.2126, 0.7152, 0.0722], np.float32)


def picture(path):
    with open(path, "rb") as f:
        assert f.readline().strip() == b"P6"
        w, h = map(int, f.readline().split())
        f.readline()
        return np.frombuffer(f.read(), np.uint8).reshape(h, w, 3).astype(np.float32) @ LUMA


def main(exact, arms):
    names = sorted(set.intersection(*[{n for n in os.listdir(d) if n.endswith(".ppm")} for d in [exact, *arms]]), key=lambda n: int(n[:-4]))
    tiles = {d: [] for d in arms}
    off, bins = {d: 0.0 for d in arms}, {d: np.zeros(2560, np.int64) for d in arms}
    for n in names:
        e = picture(f"{exact}/{n}")
        h, w = e.shape[0] // T * T, e.shape[1] // T * T
        for d in arms:
            x = picture(f"{d}/{n}") - e
            off[d] += float(np.abs(x).mean())
            bins[d] += np.histogram(np.abs(x), 2560, (0, 256))[0]
            tiles[d].append(x[:h, :w].reshape(h // T, T, w // T, T).mean((1, 3)))
    print(f"{len(names)} frames, {names[0][:-4]} to {names[-1][:-4]}")
    print(f"{'arm':24s} {'off':>6s} {'1 in 1000':>9s} {'swing>.9':>9s} {'>.34':>6s} {'worst':>6s}  at x,y from frame")
    for d in arms:
        x = np.stack(tiles[d])
        wide = min(W, len(names))
        rms, most, at = np.zeros(x.shape[1:]), np.zeros(x.shape[1:]), np.zeros(x.shape[1:], int)
        for k in range(len(names) - wide + 1):
            r, q = x[k:k + wide].std(0), np.ptp(x[k:k + wide], 0)
            at = np.where(q > most, k, at)
            rms, most = np.maximum(rms, r), np.maximum(most, q)
        y0, x0 = np.unravel_index(most.argmax(), most.shape)
        share = np.cumsum(bins[d]) / bins[d].sum()
        print(f"{os.path.basename(d.rstrip('/')):24s} {off[d] / len(names):6.3f} {np.searchsorted(share, 0.999) / 10:9.1f} {(rms > 0.9).sum():9d} {(rms > 0.34).sum():6d} {most.max():6.1f}  {x0 * T},{y0 * T} {names[at[y0, x0]][:-4]}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])
