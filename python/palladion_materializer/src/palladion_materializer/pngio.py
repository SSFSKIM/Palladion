"""A minimal deterministic PNG writer (8-bit RGB), standard library only.

Plates are generated where the SDK runs, so this cannot depend on Pillow; the same
writer makes the mock provider's images.
"""

from __future__ import annotations

import struct
import zlib


def _chunk(tag: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)


def encode_rgb(width: int, height: int, rows: list[bytes]) -> bytes:
    """PNG bytes of ``height`` rows of ``3 * width`` bytes each; same input, same bytes."""
    if len(rows) != height or any(len(r) != 3 * width for r in rows):
        raise ValueError("rows do not match the size")
    raw = b"".join(b"\x00" + r for r in rows)
    return (
        b"\x89PNG\r\n\x1a\n"
        + _chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
        + _chunk(b"IDAT", zlib.compress(raw, 9))
        + _chunk(b"IEND", b"")
    )


def png_size(data: bytes) -> tuple[int, int]:
    """``(width, height)`` from a PNG's header."""
    if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        raise ValueError("not a PNG")
    return struct.unpack(">II", data[16:24])


def pattern(width: int, height: int, seed: bytes) -> bytes:
    """A deterministic test card: two colours from ``seed`` in diagonal bands, with a border."""
    a = bytes(40 + c % 176 for c in seed[0:3])
    b = bytes(40 + c % 176 for c in seed[3:6])
    band = max(8, min(width, height) // 8)
    # The colour depends on x + y only, so every row is a window of one long row.
    long = b"".join(a if (i // band) % 2 == 0 else b for i in range(width + height))
    edge = b"\xf0\xf0\xf0"
    rows = []
    for y in range(height):
        if y < 4 or y >= height - 4:
            rows.append(edge * width)
        else:
            rows.append(edge * 4 + long[3 * (y + 4) : 3 * (y + width - 4)] + edge * 4)
    return encode_rgb(width, height, rows)
