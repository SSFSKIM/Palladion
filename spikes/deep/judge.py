"""Banding: 16-bit pictures coded by NVENC as today, in one rounding, dithered and at 10 bits, judged after the decoder.

    python3 spikes/deep/judge.py OUT WIDTH HEIGHT NAME.rgb48 ...      (the synthetic pictures are added)
    python3 spikes/deep/judge.py OUT WIDTH HEIGHT NAME.npy ...        (one picture of 16 bits, moved a pixel a frame; no others)

Per picture set and variant: the file's bytes, and in the smooth parts of the pictures the error that is left after
averaging over a few pixels (a band's step stays, a dither's grain goes), in 8-bit codes, both of the decoded values and of
those rounded to 8-bit R'G'B' as a player without a dither shows them.
"""
import json, os, pathlib, subprocess, sys
import numpy as np

out, (W, H) = pathlib.Path(sys.argv[1]).resolve(), map(int, sys.argv[2:4])
out.mkdir(parents=True, exist_ok=True)
FRAMES = 48


def encoded(lin):
    lin = np.clip(lin, 0, 1)
    return np.where(lin <= .0031308, 12.92 * lin, 1.055 * np.maximum(lin, 1e-9) ** (1 / 2.4) - .055)


def sky():
    y = np.arange(H)[:, None] / H
    for n in range(FRAMES):
        t = np.clip(y + .0008 * n, 0, 1.1)[..., None]
        yield np.broadcast_to((np.array([5, 7, 18]) + t * np.array([22, 30, 52])) / 255, (H, W, 3))


def glow():
    y, x = np.mgrid[:H, :W]
    r2 = ((x - W * .5) ** 2 + (y - H * .5) ** 2) / H ** 2
    base = np.array([.0033, .004, .007])
    for n in range(FRAMES):
        yield encoded(base + np.exp(-r2 / (.09 * (1 + .004 * n)))[..., None] * np.array([.16, .09, .035]))


def blue_noise(n=64, seed=3):
    """Void and cluster: ranks of a tile whose thresholds are spread evenly at every level."""
    f = np.fft.fftfreq(n) * n
    kernel = np.fft.fft2(np.exp(-(f[:, None] ** 2 + f[None] ** 2) / (2 * 1.5 ** 2)))
    energy = lambda b: np.fft.ifft2(np.fft.fft2(b) * kernel).real
    rng, ones = np.random.default_rng(seed), n * n // 10
    b = np.zeros(n * n)
    b[rng.permutation(n * n)[:ones]] = 1
    b = b.reshape(n, n)
    while True:
        i = np.argmax(np.where(b > 0, energy(b), -9))
        b.flat[i] = 0
        j = np.argmin(np.where(b > 0, 9e9, energy(b)))
        b.flat[j] = 1
        if i == j:
            break
    rank, p = np.zeros(n * n), b.copy()
    for k in range(ones - 1, -1, -1):
        i = np.argmax(np.where(p > 0, energy(p), -9))
        p.flat[i], rank[i] = 0, k
    p = b.copy()
    for k in range(ones, n * n):
        i = np.argmin(np.where(p > 0, 9e9, energy(p)))
        p.flat[i], rank[i] = 1, k
    return ((rank + .5) / (n * n) - .5).reshape(n, n)


M = np.array([[.2126, .7152, .0722], [-.2126 / 1.8556, -.7152 / 1.8556, .5], [.5, -.7152 / 1.5748, -.0722 / 1.5748]])
INV = np.linalg.inv(M)
NOISE = blue_noise()
TILE = np.tile(NOISE, (H // 64 + 2, W // 64 + 2))


def planes(rgb, bits, twice, dither):
    if twice:
        rgb = np.floor(rgb * 255 + .5) / 255
    k = 1 << (bits - 8)
    y = (16 + 219 * (rgb @ M[0])) * k
    c = rgb.reshape(H // 2, 2, W // 2, 2, 3).mean(axis=(1, 3))
    uv = np.stack([(128 + 224 * (c @ M[i])) * k for i in (1, 2)], -1)
    if dither:
        y = y + dither * TILE[:H, :W]
        uv = uv + dither * np.stack([TILE[17:17 + H // 2, 31:31 + W // 2], TILE[41:41 + H // 2, 7:7 + W // 2]], -1)
    top = (1 << bits) - 1
    y, uv = (np.clip(np.floor(p + .5), 0, top).astype(np.uint16) for p in (y, uv))
    return (y.astype(np.uint8), uv.astype(np.uint8)) if bits == 8 else (y << 6, uv << 6)


VARIANTS = {  # bits, rounded to R'G'B' first, dither in codes, QP
    "today": (8, True, 0, 20), "one-rounding": (8, False, 0, 20), "dither": (8, False, 1, 20), "dither-qp14": (8, False, 1, 14),
    "dither-qp8": (8, False, 1, 8), "today-qp14": (8, True, 0, 14), "10-bit": (10, False, 0, 20), "10-bit-dither": (10, False, 1, 20)}


if only := os.getenv("DEEP_VARIANTS"):
    VARIANTS = {v: VARIANTS[v] for v in only.split(",")}


def blur(a, n=4):
    for axis in (0, 1):
        k = np.exp(-np.arange(-3 * n, 3 * n + 1) ** 2 / (2 * n * n))
        pad = np.pad(a, [(3 * n, 3 * n) if i == axis else (0, 0) for i in range(a.ndim)], mode="edge")
        c = np.apply_along_axis(lambda v: np.convolve(v, k / k.sum(), "valid"), axis, pad) if a.size < 1e5 else fast(pad, k / k.sum(), axis)
        a = c
    return a


def fast(p, k, axis):
    n = p.shape[axis] - len(k) + 1
    total = 0
    for i, w in enumerate(k):
        total = total + w * p.take(range(i, i + n), axis=axis)
    return total


def judge(name, frames):
    frames = list(frames)
    keep, truth = (0, 23, 47), {}
    for n in keep:
        truth[n] = np.asarray(frames[n], np.float32)
    # Smooth: the picture changes by less than half a code from a pixel to the next, over the blur's reach.
    smooth = {}
    for n, t in truth.items():
        g = np.maximum(np.abs(np.diff(t, axis=0, append=t[-1:])).max(-1), np.abs(np.diff(t, axis=1, append=t[:, -1:])).max(-1)) * 255
        smooth[n] = blur((g > .5).astype(np.float32)) < .002
    result = {"smooth share": float(np.mean([s.mean() for s in smooth.values()]))}
    for v, (bits, twice, dither, qp) in VARIANTS.items():
        given = []
        path, fmt = out / f"{name}-{v}.mp4", "nv12" if bits == 8 else "p010le"
        size = ["-f", "rawvideo", "-pix_fmt", fmt, "-s", f"{W}x{H}", "-r", "30"]
        tags = ["-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv"]
        p = subprocess.Popen(["ffmpeg", "-v", "error", "-y", *size, *tags, "-i", "-", "-c:v", "hevc_nvenc", "-preset", "p1", "-tune", "hq", "-rc", "constqp", "-qp", str(qp),
                              "-bf", "0", "-g", "96", "-profile:v", "main" if bits == 8 else "main10", *tags, "-tag:v", "hvc1", path], stdin=subprocess.PIPE)
        for i, f in enumerate(frames):
            two = [plane.tobytes() for plane in planes(np.asarray(f, np.float64), bits, twice, dither)]
            for plane in two:
                p.stdin.write(plane)
            if i in keep:
                given.append(b"".join(two))
        p.stdin.close()
        if p.wait():
            sys.exit(f"{name} {v}: the encoder failed")
        raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", fmt, "-"], capture_output=True, check=True).stdout
        a = np.frombuffer(raw, np.uint8 if bits == 8 else np.uint16).reshape(-1, H * 3 // 2, W)
        # No step beside the encoder may move a level: the mean of what it gave back is that of what it was given.
        for n, g in zip(keep, given):
            off = np.frombuffer(g, a.dtype).astype(np.float64).mean() - a[n].mean()
            if abs(off) > (.3 if bits == 8 else 77):
                sys.exit(f"{name} {v}: the decoded picture is {off} away from its source")
        seen = {"decoded": [], "shown": []}
        worst = {"decoded": 0, "shown": 0}
        for n in keep:
            f = a[n].astype(np.float32) / (1 if bits == 8 else 256)
            y, uv = (f[:H] - 16) / 219, (f[H:].reshape(H // 2, W // 2, 2) - 128) / 224
            uv = uv.repeat(2, 0).repeat(2, 1)
            rgb = np.clip(np.concatenate([y[..., None], uv], -1) @ INV.T.astype(np.float32), 0, 1)
            shown = np.floor(rgb * 255 + .5) / 255
            np.save(out / f"{name}-{v}-{n}.npy", (shown * 255).astype(np.uint8))
            for kind, picture in (("decoded", rgb), ("shown", shown)):
                e = blur((picture - truth[n]) * 255) if smooth[n].any() else np.zeros((H, W, 3))
                e = e[smooth[n]]
                seen[kind].append(np.sqrt((e ** 2).mean()) if e.size else 0)
                worst[kind] = max(worst[kind], float(np.percentile(np.abs(e), 99.9)) if e.size else 0)
        result[v] = dict(bytes=path.stat().st_size, **{k: round(float(np.mean(x)), 3) for k, x in seen.items()},
                         **{f"{k} 99.9%": round(x, 2) for k, x in worst.items()})
        print(f"{name:12} {v:14}", json.dumps(result[v]), flush=True)
    for n in keep:
        np.save(out / f"{name}-truth-{n}.npy", (truth[n] * 65535).astype(np.uint16))
    return result


report = {}
sets = {"sky": sky, "glow": glow}
if any(a.endswith(".npy") for a in sys.argv[4:]):
    sets = {}
for path in map(pathlib.Path, sys.argv[4:]):
    if path.suffix == ".npy":
        sets[path.stem] = lambda path=path: (np.roll(np.load(path), n, axis=1) / 65535 for n in range(FRAMES))
        continue
    sets[path.stem] = lambda path=path: (f / 65535 for f in np.fromfile(path, np.uint16).reshape(-1, H, W, 3)[:FRAMES])
for name, make in sets.items():
    report[name] = judge(name, make())
(out / "report.json").write_text(json.dumps(report, indent=1))
