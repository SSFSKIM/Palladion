#!/usr/bin/env python3
"""Which frames of a scene are judged: three, at fractions of its length that its name alone gives.

    frames.py NAME FRAMES       prints them

The fractions are the first 64-bit numbers of the SHA-256 of the name, over 2^64, so nobody chooses them;
a frame that is there already is passed over for the next number's.
"""
import hashlib
import sys


def chosen(name, frames, count=3):
    if frames < 1:
        raise ValueError(f"{name} has {frames} frames")
    out, block = [], 0
    while len(out) < min(count, frames):
        digest = hashlib.sha256(name.encode() + (f"#{block}".encode() if block else b"")).digest()
        for k in range(0, 32, 8):
            frame = int.from_bytes(digest[k:k + 8], "big") * frames >> 64
            if frame not in out and len(out) < min(count, frames):
                out.append(frame)
        block += 1
    return sorted(out)


if __name__ == "__main__":
    print(*chosen(sys.argv[1], int(sys.argv[2])))
