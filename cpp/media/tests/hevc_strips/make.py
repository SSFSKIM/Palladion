#!/usr/bin/env python3
"""Make the strip writer's test data on a machine with NVENC: one video as whole pictures, and as strips that each
have a session of their own and are encoded only where they change.

    make.py OUT        needs numpy, a C compiler, the pinned ffmpeg on PATH and PALLADION_DEPS (tools/env has all four)

strips-360p.hevc   the streams one after another: `whole`, then a strip's each
strips-360p.txt    `stream NAME TOP ROWS BYTES` for each, and `picture KEY CHANGED...` for each picture of the video:
                   whether it is a key frame, and which strips it encodes. `whole` has every picture.
                   `plain` is the second strip without constrained pictures: joined, it must decode to other pixels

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
STRIPS = ((0, 128), (128, 128), (256, 104))
# Pictures in which a strip is encoded, beside the key frames. No strip changes in picture 9.
CHANGED = ({1, 2, 3, 7, 8, 15, 16, 17, 21}, {1, 4, 5, 6, 7, 8, 10, 11, 12, 13, 18, 19, 20, 21, 22}, {2, 5, 7, 11, 15, 21, 23})


def video():
    """A texture that moves by whole pixels, up and down over the strips' edges, and stands still where a strip does."""
    noise = np.random.default_rng(5).integers(60, 196, (H // 16 + 20, W // 16 + 20)).astype(np.float32)
    big = np.kron(noise, np.ones((16, 16), np.float32))
    big = ((big[:-8, :-8] + big[8:, :-8] + big[:-8, 8:] + big[8:, 8:]) / 4).astype(np.uint8)
    last = None
    for n in range(N):
        down, right = 100 + round(60 * np.sin(n / 3)), 4 * n
        now = big[down:down + H, right:right + W].copy()
        for changed, (top, rows) in zip(CHANGED, STRIPS):
            if n and n not in changed and n not in KEYS:
                now[top:top + rows] = last[top:top + rows]
        last = now
        yield now


def driver():
    listing = subprocess.run(["/sbin/ldconfig", "-p"], capture_output=True, text=True, check=True).stdout
    return next(line.split("=> ")[1] for line in listing.splitlines() if "libnvidia-encode.so.1 " in line and "x86-64" in line)


def encode(pictures, keys, rows, constrained, shim, path):
    """`constrained`: whether pictures are; None for whole pictures, which are also filtered across slices."""
    env = dict(os.environ, REAL_NVENC=driver(), **({} if constrained is None else {"CONSTRAIN": str(int(constrained))}))
    env["LD_LIBRARY_PATH"] = os.pathsep.join(filter(None, [str(shim), env.get("LD_LIBRARY_PATH")]))
    force = "+".join(f"eq(n,{k})" for k in keys)
    cmd = ["ffmpeg", "-v", "warning", "-y", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", f"{W}x{rows}", "-r", "60", "-i", "-",
           "-c:v", "hevc_nvenc", "-preset", "p1", "-tune", "hq", "-rc", "constqp", "-qp", "30", "-bf", "0", "-g", "120",
           "-rc-lookahead", "0", "-split_encode_mode", "disabled", "-forced-idr", "1", "-force_key_frames", f"expr:{force}",
           "-f", "hevc", path]
    data = b"".join(y.tobytes() + (255 - y[::2, ::2]).tobytes() + (y[::2, ::2] // 2 + 64).tobytes() for y in pictures)
    subprocess.run([str(c) for c in cmd], input=data, env=env, check=True)
    return path.read_bytes()


def main():
    out = Path(sys.argv[1]).resolve()
    out.mkdir(parents=True)
    shim = out / "shim"
    shim.mkdir()
    header = next(Path(os.environ["PALLADION_DEPS"]).rglob("ffnvcodec/nvEncodeAPI.h"))
    subprocess.run(["cc", "-O2", "-Wall", "-shared", "-fPIC", f"-I{header.parent.parent}", "-o", shim / "libnvidia-encode.so.1",
                    HERE / "constrain.c", "-ldl"], check=True)
    pictures = list(video())
    streams = [("whole", 0, H, encode(pictures, KEYS, H, None, shim, out / "whole.h265"))]
    for i, (changed, (top, rows)) in enumerate(zip(CHANGED, STRIPS)):
        coded = sorted(changed | set(KEYS))
        mine = [pictures[n][top:top + rows] for n in coded]
        keys = [coded.index(k) for k in KEYS]
        streams.append((f"strip-{i}", top, rows, encode(mine, keys, rows, True, shim, out / f"strip-{i}.h265")))
        if i == 1:
            plain = ("plain", top, rows, encode(mine, keys, rows, False, shim, out / "plain.h265"))
    streams.append(plain)
    (out / "strips-360p.hevc").write_bytes(b"".join(s[3] for s in streams))
    lines = [f"stream {name} {top} {rows} {len(data)}" for name, top, rows, data in streams]
    lines += [f"picture {int(n in KEYS)} " + " ".join(str(int(n in KEYS or n in c)) for c in CHANGED) for n in range(N)]
    (out / "strips-360p.txt").write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
