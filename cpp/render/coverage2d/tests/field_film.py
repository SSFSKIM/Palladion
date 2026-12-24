"""The field paint against the sum that palladion.rig.light writes out in Python, on the numbers that module makes.

    field_film.py pack LIGHTS.npz OUT.bin [FRAMES]        what pld-n5-field-film reads: every part, the lamp going over its places
    field_film.py check LIGHTS.npz DRAWN.raw PIXELS [FRAMES]   the drawn pixels against the sum's, in codes of 255"""
import struct
import sys

import numpy as np


def weights(u, places):
    """Of the places at u, 0 to places - 1: a Catmull-Rom spline through them, as perf/tools/rigs/light_fields.py has it."""
    i = min(int(u), places - 2)
    v = u - i
    near = np.array([-v + 2 * v * v - v**3, 2 - 5 * v * v + 3 * v**3, v + 4 * v * v - 3 * v**3, -v * v + v**3]) / 2
    out = np.zeros(places + 2)
    out[i : i + 4] = near
    out[1] += 2 * out[0]; out[2] -= out[0]; out[-2] += 2 * out[-1]; out[-3] -= out[-1]
    return out[1:-1]


def parts(z):
    for p in range(sum(k.startswith("box") for k in z)):
        yield z[f"box{p}"], z[f"numbers{p}"], z[f"ends{p}"], float(z[f"softest{p}"]), z[f"tones{p}"][0]


def way(z, frames):
    places = z["numbers0"].shape[0]
    return [weights(u, places) for u in np.linspace(0, places - 1, frames)]


def nine(n, x):
    x = np.clip(x, 1, n - 1)
    i = np.minimum(np.floor(x), n - 2)
    u = x - i
    return i[:, None].astype(int) + (-1, 0, 1), np.stack([(1 - u) ** 2 / 2, 0.75 - (u - 0.5) ** 2, u * u / 2], 1), np.stack([u - 1, 1 - 2 * u, u], 1)


def drawn(box, numbers, ends, softest, tones, w, unit):
    """The mean of the sum's colour over each pixel, straight along t."""
    from math import erf

    k, h, width, _ = numbers.shape
    n = numbers / 65535
    d, s = ends[0] + n[..., 0] * (ends[1] - ends[0]), n[..., 1] * softest
    x0, y0, x1, y1 = np.float32(box).astype(float)
    W, H = int(np.ceil(float(np.float32(x1 - x0)) * unit)), int(np.ceil(float(np.float32(y1 - y0)) * unit))
    i, a, da = nine(h, (np.arange(H) + 0.5) / unit / (y1 - y0) * h)
    j, b, db = nine(width, (np.arange(W) + 0.5) / unit / (x1 - x0) * width)
    near, soft = (v[:, i[:, :, None, None], j[None, None, :, :]] for v in (d, s))
    f = lambda v, p, q: np.einsum("kryxc,ry,xc->krx", v.transpose(0, 1, 2, 3, 4), p, q, optimize=True)
    dist, gx, gy, wide = f(near, a, b), f(near, a, db) * width / (x1 - x0), f(near, da, b) * h / (y1 - y0), f(soft, a, b)
    dot = lambda v: np.tensordot(w, v, 1)
    G, P = np.hypot(dot(gx), dot(gy)), np.tensordot(np.abs(w), np.hypot(gx, gy), 1)
    r = np.clip((G + 2**-10) / (P + 2**-10), 1 / 8, 1) if np.count_nonzero(w) > 1 else 1.0
    g = G / unit
    per = 1 / np.maximum(np.maximum(np.tensordot(np.abs(w), wide, 1) * r, g / 1024), 2.0**-20)
    t, extent = dot(dist) * per, np.maximum(g * per, 1e-6)
    grid = np.linspace(-1, 1, 33)
    share = np.array([0.5 * (1 - erf(v / 0.27 / 2**0.5)) for v in grid])
    # The mean over the pixel's stretch of t, from the integral of the stops.
    whole = np.concatenate([[0], np.cumsum((share[1:] + share[:-1]) / 2 * np.diff(grid))])

    def upto(v):
        q = np.clip((v + 1) * 16, 0, 32)
        c = np.minimum(q.astype(int), 31)
        u = (q - c) / 16
        return whole[c] + share[c] * u + (share[c + 1] - share[c]) * 16 * u * u / 2 + np.minimum(v + 1, 0) * share[0] + np.maximum(v - 1, 0) * share[-1]

    lit = (upto(t + extent / 2) - upto(t - extent / 2)) / extent
    return tones[1] + lit[..., None] * (tones[0] - tones[1])


if __name__ == "__main__":
    z = np.load(sys.argv[2], allow_pickle=False)
    if sys.argv[1] == "pack":
        ways = way(z, int(sys.argv[4]) if len(sys.argv) > 4 else 7)
        out = [struct.pack("<3I", sum(k.startswith("box") for k in z), len(ways), len(ways[0])), np.float32(ways).tobytes()]
        for box, numbers, ends, softest, tones in parts(z):
            out += [struct.pack("<2I", numbers.shape[2], numbers.shape[1]), np.float32([*box, *ends, softest, *tones.ravel()]).tobytes(), numbers.astype("<u2").tobytes()]
        open(sys.argv[3], "wb").write(b"".join(out))
    else:
        unit, ways = float(sys.argv[4]), way(z, int(sys.argv[5]) if len(sys.argv) > 5 else 7)
        raw, at, worst = np.fromfile(sys.argv[3], np.float32), 0, 0
        for p, part in enumerate(parts(z)):
            for f, w in enumerate(ways):
                want = drawn(*part, np.float32(w).astype(float), unit)
                got = raw[at : at + want.size].reshape(want.shape)
                at += want.size
                off = np.abs(got - want).max(-1) * 255
                worst = max(worst, off.max())
                print(f"part {p} frame {f}: at most {off.max():.2f} codes, mean {off.mean():.3f}, over 1 in {np.mean(off > 1):.5f} of the pixels")
        assert at == raw.size
        sys.exit(worst > 1.5)
