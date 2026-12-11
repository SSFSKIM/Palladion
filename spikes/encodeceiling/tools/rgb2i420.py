#!/usr/bin/env python3
"""Convert 8-bit sRGB-encoded RGB frames (PNG files, or raw rgb24 on stdin) into raw I420 (yuv420p) with
production's conversion (`shaders/media/convert.slang`, `cpp/media/src/convert.cpp`): BT.709 weights on the
sRGB-encoded values, limited range, 2x2 box-averaged chroma (centre sited), round half up, float32.

    rgb2i420.py --out clip.yuv --size 3840x2160 f_0000.png f_0001.png ...
    ffmpeg ... -f rawvideo -pix_fmt rgb24 - | rgb2i420.py --out clip.yuv --size 3840x2160 --stdin
    --keep FILE  keep only the frame indices listed (comma-separated) in FILE
    --pingpong   append the frames again in reverse, without repeating the ends (a seamless loop)
"""
import argparse, sys
import numpy as np

KR, KB = 0.2126, 0.0722
KG = 1 - KR - KB
Y = np.array([KR, KG, KB], np.float32) * np.float32(219)
CB = np.array([-KR / (2 * (1 - KB)), -KG / (2 * (1 - KB)), 0.5], np.float32) * np.float32(224)
CR = np.array([0.5, -KG / (2 * (1 - KR)), -KB / (2 * (1 - KR))], np.float32) * np.float32(224)


def code(v):
    return np.clip(np.floor(v + np.float32(0.5)), 0, 255).astype(np.uint8)


def convert(rgb):  # rgb: HxWx3 uint8
    c = rgb.astype(np.float32) / np.float32(255)
    y = code(c @ Y + np.float32(16))
    h, w = rgb.shape[:2]
    s = c.reshape(h // 2, 2, w // 2, 2, 3).sum(axis=(1, 3)) * np.float32(0.25)
    return y, code(s @ CB + np.float32(128)), code(s @ CR + np.float32(128))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--size", required=True)
    ap.add_argument("--stdin", action="store_true")
    ap.add_argument("--pingpong", action="store_true")
    ap.add_argument("--keep", help="file of comma-separated frame indices to keep (others are skipped)")
    ap.add_argument("files", nargs="*")
    a = ap.parse_args()
    w, h = map(int, a.size.split("x"))
    planes = []

    def frames():
        if a.stdin:
            n = w * h * 3
            while True:
                b = sys.stdin.buffer.read(n)
                if len(b) < n:
                    return
                yield np.frombuffer(b, np.uint8).reshape(h, w, 3)
        else:
            from PIL import Image
            for f in a.files:
                im = np.asarray(Image.open(f).convert("RGB"))
                assert im.shape[:2] == (h, w), (f, im.shape)
                yield im

    keep = set(map(int, open(a.keep).read().split(","))) if a.keep else None
    with open(a.out, "wb") as o:
        for i, rgb in enumerate(frames()):
            if keep is not None and i not in keep:
                continue
            p = b"".join(x.tobytes() for x in convert(rgb))
            o.write(p)
            if a.pingpong:
                planes.append(p)
        if a.pingpong:
            for p in planes[-2:0:-1]:
                o.write(p)


if __name__ == "__main__":
    main()
