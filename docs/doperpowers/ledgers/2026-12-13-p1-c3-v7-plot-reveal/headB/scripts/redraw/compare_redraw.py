"""B2/B5 redraw at c96da96a5 against main 700b824ff (C3 V7 head B): the new run's outputs against the f7a962182
run's, file by file. JSON readings: equal, or every differing path with its old and new value. Pictures
(b2_frames.py's and b5_poles.py's quarter-size PNGs, filter 0, RGB): equal bytes, or the count of differing pixels
and the largest code difference. Exit 0 when every file is byte-identical.
    python3 compare_redraw.py <old dir> <new dir> [<old dir> <new dir> ...]"""
import json
import struct
import sys
import zlib
from pathlib import Path

import numpy as np


def png_pixels(b):
    w, h = struct.unpack(">II", b[16:24])
    pos, data = 8, b""
    while pos < len(b):
        n = struct.unpack(">I", b[pos:pos + 4])[0]
        t = b[pos + 4:pos + 8]
        if t == b"IDAT":
            data += b[pos + 8:pos + 8 + n]
        pos += 12 + n
    raw = np.frombuffer(zlib.decompress(data), np.uint8).reshape(h, 1 + 3 * w)
    return raw[:, 1:].reshape(h, w, 3).astype(int)


def walk(a, b, path=""):
    if type(a) is not type(b):
        yield path, a, b
    elif isinstance(a, dict):
        for k in sorted(set(a) | set(b)):
            yield from walk(a.get(k), b.get(k), f"{path}/{k}")
    elif isinstance(a, list):
        if len(a) != len(b):
            yield path + "#len", len(a), len(b)
        for i, (x, y) in enumerate(zip(a, b)):
            yield from walk(x, y, f"{path}[{i}]")
    elif a != b:
        yield path, a, b


def main():
    bad = 0
    args = sys.argv[1:]
    for old, new in zip(args[::2], args[1::2]):
        old, new = Path(old), Path(new)
        names = sorted({p.name for p in old.glob("*.json")} | {p.name for p in old.glob("*.png")}
                       | {p.name for p in new.glob("*.json")} | {p.name for p in new.glob("*.png")})
        same = 0
        for n in names:
            a, b = old / n, new / n
            if not a.exists() or not b.exists():
                print(f"{new.name}/{n}: only in {'new' if b.exists() else 'old'}"); bad += 1; continue
            ab, bb = a.read_bytes(), b.read_bytes()
            if ab == bb:
                same += 1; continue
            bad += 1
            if n.endswith(".json"):
                diffs = list(walk(json.loads(ab), json.loads(bb)))
                print(f"{new.name}/{n}: {len(diffs)} values differ")
                for p, x, y in diffs[:40]:
                    print(f"    {p}: {x} -> {y}")
            else:
                pa, pb = png_pixels(ab), png_pixels(bb)
                d = np.abs(pa - pb).max(axis=2) if pa.shape == pb.shape else None
                print(f"{new.name}/{n}: " + (f"{int((d > 0).sum())} pixels differ (quarter size), largest {int(d.max())} codes"
                                            if d is not None else f"shape {pa.shape} -> {pb.shape}"))
        print(f"{new.name}: {same} of {len(names)} files byte-identical to {old.name}")
    print("ALL BYTE-IDENTICAL" if not bad else f"{bad} FILES DIFFER")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
