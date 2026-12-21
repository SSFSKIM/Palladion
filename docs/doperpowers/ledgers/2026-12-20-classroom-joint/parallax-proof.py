"""Copy unaltered sRGB8 pixels from the private CPU trial into PNGs.

Each group: 200 stock, alternative; 201 stock, alternative. Group order:
69.995, 69.990, 35, 105, 70. The return to the first position is verified
before export, not shown twice. Detail is nearest-neighbour only.
"""
from base64 import b64encode
from hashlib import sha256
from pathlib import Path
import struct
import sys
import zlib


def chunk(kind, data):
    return (struct.pack(">I", len(data)) + kind + data
            + struct.pack(">I", zlib.crc32(kind+data)))


def show(name, rows, scale):
    count = len(rows[0]) // 3
    header = struct.pack(">2I5B", count*scale, len(rows)*scale, 8, 2, 0, 0, 0)
    packed = bytearray()
    for row in rows:
        pixels = b"".join(row[i:i+3]*scale for i in range(0, len(row), 3))
        packed.extend((b"\x00"+pixels)*scale)
    image = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"sRGB", b"\0")
             + chunk(b"IDAT", zlib.compress(packed, 9)) + chunk(b"IEND", b""))
    print("inspection", name, len(image), sha256(image).hexdigest(), b64encode(image).decode())


def main(path):
    raw = Path(path).read_bytes()
    frame = 16*90*3
    if len(raw) != 6*4*frame or raw[:4*frame] != raw[-4*frame:]:
        raise ValueError("wrong extent or failed return")
    print("inspectionSource", len(raw), sha256(raw).hexdigest())
    rows, detail = [], []
    for y in range(90):
        parts = [raw[k*frame+48*y:k*frame+48*(y+1)] for k in range(20)]
        rows.append(b"".join(parts))
        if y >= 64:
            detail.append(b"".join(parts[:8]))
    show("paired", rows, 1)
    show("glint", detail, 8)


if __name__ == "__main__":
    main(sys.argv[1])
