"""png.py OUT.png PICTURE.ppm [...]: pictures under one another as one PNG (no library)."""
import struct
import sys
import zlib


def read(path):
    data = open(path, "rb").read()
    head, rest = data.split(b"\n", 1)
    _, w, h, _ = head.split()
    return int(w), int(h), rest


pictures = [read(p) for p in sys.argv[2:]]
wide = max(w for w, _, _ in pictures)
rows = []
for w, h, d in pictures:
    if rows:
        rows += [b"\0" + b"\xff" * 3 * wide] * 6
    for y in range(h):
        rows.append(b"\0" + d[3 * w * y:3 * w * (y + 1)] + b"\xff" * 3 * (wide - w))
chunk = lambda t, b: struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
with open(sys.argv[1], "wb") as f:
    f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", wide, len(rows), 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))
