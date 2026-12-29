#!/usr/bin/env python3
"""Make the cell writer's test data on a machine with NVENC: one video as whole pictures, and as cells that each have a
session of their own and are encoded only where they change. Its two parts have other cells.

    make.py OUT [10]   needs numpy, a C compiler, the pinned ffmpeg on PATH and PALLADION_DEPS (tools/env has all four)

cells-360p[-10].hevc    the streams one after another: `whole`, then a cell's each
cells-360p[-10].txt     `stream NAME LEFT TOP WIDTH HEIGHT BYTES` for each, and `picture KEY CHANGED...` for each picture of the
                   video: whether it is a key frame, and which cells of its part it encodes. `whole` has every picture.
                   `plain` is PLAIN's cell without constrained pictures: joined, it must decode to other pixels

Settings are the frame loop's (loop_nvenc.cpp), at a coarser quality for the size of these files. FFmpeg cannot ask for constrained pictures, so constrain.c stands in
front of the driver's library.
"""
import os
from pathlib import Path
import subprocess
import sys

import numpy as np

HERE = Path(__file__).resolve().parent
W, H, N, KEYS = 640, 360, 24, (0, 14)
# The cells of each part: left, top, width, height, and the pictures in which it is encoded beside the key frame. Two rows
# beside two of other heights, then three rows. No cell changes in picture 9.
PARTS = (((0, 0, 384, 128, {1, 2, 3, 7, 8}), (0, 128, 384, 232, {1, 4, 5, 6, 7, 8, 10, 11, 12, 13}),
          (384, 0, 256, 224, {2, 3, 5, 6, 7, 12}), (384, 224, 256, 136, {1, 5, 7, 11, 13})),
         ((0, 0, 640, 128, {15, 16, 17, 21}), (0, 128, 640, 128, {18, 19, 20, 21, 22}), (0, 256, 640, 104, {15, 21, 23})))
PLAIN = (0, 1)  # the second cell of the first part


def video():
    """A texture that moves by whole pixels, up, down and across over the cells' edges, and stands still where a cell does."""
    noise = np.random.default_rng(5).integers(60, 196, (H // 16 + 20, W // 16 + 20)).astype(np.float32)
    big = np.kron(noise, np.ones((16, 16), np.float32))
    big = ((big[:-8, :-8] + big[8:, :-8] + big[:-8, 8:] + big[8:, 8:]) / 4).astype(np.uint8)
    last = None
    for n in range(N):
        down, right = 100 + round(60 * np.sin(n / 3)), 4 * n
        now = big[down:down + H, right:right + W].copy()
        for left, top, width, height, changed in cells_of(n):
            if n not in changed and n not in KEYS:
                now[top:top + height, left:left + width] = last[top:top + height, left:left + width]
        last = now
        yield now


def cells_of(n):
    return PARTS[sum(n >= k for k in KEYS) - 1]


def driver():
    listing = subprocess.run(["/sbin/ldconfig", "-p"], capture_output=True, text=True, check=True).stdout
    return next(line.split("=> ")[1] for line in listing.splitlines() if "libnvidia-encode.so.1 " in line and "x86-64" in line)


def encode(pictures, keys, width, height, constrained, shim, path):
    """`constrained`: whether pictures are; None for whole pictures, which are also filtered across slices."""
    env = dict(os.environ, REAL_NVENC=driver(), **({} if constrained is None else {"CONSTRAIN": str(int(constrained))}))
    env["LD_LIBRARY_PATH"] = os.pathsep.join(filter(None, [str(shim), env.get("LD_LIBRARY_PATH")]))
    force = "+".join(f"eq(n,{k})" for k in keys)
    cmd = ["ffmpeg", "-v", "warning", "-y", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", f"{width}x{height}", "-r", "60", "-i", "-",
           "-c:v", "hevc_nvenc", "-preset", "p1", "-tune", "hq", "-rc", "constqp", "-qp", "32", "-bf", "0", "-g", "120",
           "-rc-lookahead", "0", "-split_encode_mode", "disabled", "-forced-idr", "1", "-force_key_frames", f"expr:{force}",
           "-pix_fmt", "p010le" if sys.argv[2:] == ["10"] else "yuv420p", "-f", "hevc", path]
    data = b"".join(y.tobytes() + (255 - y[::2, ::2]).tobytes() + (y[::2, ::2] // 2 + 64).tobytes() for y in pictures)
    subprocess.run([str(c) for c in cmd], input=data, env=env, check=True)
    return path.read_bytes()


def main():
    out = Path(sys.argv[1]).resolve()
    out.mkdir(parents=True)
    shim = out / "shim"
    stem = "cells-360p-10" if sys.argv[2:] == ["10"] else "cells-360p"
    shim.mkdir()
    header = next(Path(os.environ["PALLADION_DEPS"]).rglob("ffnvcodec/nvEncodeAPI.h"))
    subprocess.run(["cc", "-O2", "-Wall", "-shared", "-fPIC", f"-I{header.parent.parent}", "-o", shim / "libnvidia-encode.so.1",
                    HERE / "constrain.c", "-ldl"], check=True)
    pictures = list(video())
    streams = [("whole", 0, 0, W, H, encode(pictures, KEYS, W, H, None, shim, out / "whole.h265"))]
    for p, (key, cells) in enumerate(zip(KEYS, PARTS)):
        for i, (left, top, width, height, changed) in enumerate(cells):
            mine = [pictures[n][top:top + height, left:left + width].copy() for n in sorted(changed | {key})]
            for name, constrained in [(f"cell-{p}-{i}", True)] + [("plain", False)] * ((p, i) == PLAIN):
                streams.append((name, left, top, width, height,
                                encode(mine, (0,), width, height, constrained, shim, out / f"{name}.h265")))
    (out / f"{stem}.hevc").write_bytes(b"".join(s[-1] for s in streams))
    lines = [f"stream {' '.join(map(str, s[:-1]))} {len(s[-1])}" for s in streams]
    lines += [f"picture {int(n in KEYS)} " + " ".join(str(int(n in KEYS or n in c[-1])) for c in cells_of(n)) for n in range(N)]
    (out / f"{stem}.txt").write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
