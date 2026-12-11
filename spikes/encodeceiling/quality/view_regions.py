#!/usr/bin/env python3
"""Where two encodes of one clip differ most, for viewing: per-frame luma PSNR of each against the source, and the
240x240 tile (over all frames) where B's luma error exceeds A's by the most dB (and the tile where A's is worst).

    view_regions.py --ffmpeg FF --src SRC.(mkv|yuv) --size WxH A.mp4 B.mp4
"""
import argparse, json, os, subprocess, tempfile
import numpy as np


def frames(ff, path, w, h):
    p = subprocess.Popen([ff, "-v", "fatal", "-i", path, "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt",
                          "yuv420p", "-"], stdout=subprocess.PIPE)
    n = w * h * 3 // 2
    while True:
        b = p.stdout.read(n)
        if len(b) < n:
            break
        yield np.frombuffer(b, np.uint8)[: w * h].reshape(h, w).astype(np.float32)
    p.wait()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ffmpeg", default="ffmpeg")
    ap.add_argument("--src", required=True)
    ap.add_argument("--size", required=True)
    ap.add_argument("--tile", type=int, default=240)
    ap.add_argument("a")
    ap.add_argument("b")
    o = ap.parse_args()
    w, h = map(int, o.size.split("x"))
    T = o.tile
    th, tw = h // T, w // T
    se = {k: np.zeros((th, tw)) for k in "ab"}
    pf = {k: [] for k in "ab"}
    for s, a, b in zip(frames(o.ffmpeg, o.src, w, h), frames(o.ffmpeg, o.a, w, h), frames(o.ffmpeg, o.b, w, h)):
        for k, d in (("a", a), ("b", b)):
            e = (d - s) ** 2
            pf[k].append(float(10 * np.log10(255 ** 2 / max(float(e.mean()), 1e-6))))
            se[k] += e[: th * T, : tw * T].reshape(th, T, tw, T).mean(axis=(1, 3))
    n = len(pf["a"])
    ps = {k: 10 * np.log10(255 ** 2 / np.maximum(se[k] / n, 1e-6)) for k in "ab"}
    gap = ps["a"] - ps["b"]
    gi = np.unravel_index(np.argmax(gap), gap.shape)
    wi = np.unravel_index(np.argmin(ps["a"]), gap.shape)
    bi = np.unravel_index(np.argmin(gap), gap.shape)
    fd = np.array(pf["a"]) - np.array(pf["b"])
    out = {"frames": n,
           "psnr_y_mean": {k: round(float(np.mean(pf[k])), 2) for k in "ab"},
           "frame_largest_gap": {"frame": int(np.argmax(fd)), "t_s": round(int(np.argmax(fd)) / 60, 2),
                                 "a_db": round(pf["a"][int(np.argmax(fd))], 2), "b_db": round(pf["b"][int(np.argmax(fd))], 2)},
           "tile_largest_gap": {"x": int(gi[1] * T), "y": int(gi[0] * T), "w": T, "h": T,
                                "a_db": round(float(ps["a"][gi]), 2), "b_db": round(float(ps["b"][gi]), 2)},
           "tile_largest_gain_b": {"x": int(bi[1] * T), "y": int(bi[0] * T), "w": T, "h": T,
                                   "a_db": round(float(ps["a"][bi]), 2), "b_db": round(float(ps["b"][bi]), 2)},
           "tile_worst_a": {"x": int(wi[1] * T), "y": int(wi[0] * T), "w": T, "h": T,
                            "a_db": round(float(ps["a"][wi]), 2), "b_db": round(float(ps["b"][wi]), 2)}}
    print(json.dumps(out))


if __name__ == "__main__":
    main()
