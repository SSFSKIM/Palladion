"""The daemon's PNGs read back to the pixels they were made from, by Python's zlib (its checksums checked)."""

import os
import struct
import subprocess
import zlib

import numpy as np
import pytest

PROBE = os.environ["PALLADION_PNG_PROBE"]


def decode(data: bytes) -> np.ndarray:
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    at, chunks = 8, []
    while at < len(data):
        n, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + n]
        assert struct.unpack(">I", data[at + 8 + n:at + 12 + n])[0] == zlib.crc32(kind + body)
        chunks.append((kind, body))
        at += 12 + n
    assert [k for k, _ in chunks] == [b"IHDR", b"IDAT", b"IEND"] and at == len(data)
    w, h, depth, colour, *rest = struct.unpack(">IIBBBBB", chunks[0][1])
    assert depth == 8 and rest == [0, 0, 0]
    c = {2: 3, 6: 4}[colour]
    d = zlib.decompressobj()
    raw = np.frombuffer(d.decompress(chunks[1][1]), np.uint8).reshape(h, 1 + w * c)
    assert d.eof and not d.unused_data
    assert (raw[:, 0] == 2).all()  # filter Up on every row
    return np.cumsum(raw[:, 1:], axis=0, dtype=np.uint8).reshape(h, w, c)


def pictures():
    r = np.random.default_rng(1)
    for c in (3, 4):
        for w, h in ((1, 1), (1, 7), (2, 2), (3, 5), (64, 3), (65, 9), (86, 4), (87, 4), (173, 40)):
            yield f"noise-{w}x{h}x{c}", r.integers(0, 256, (h, w, c), np.uint8)
            yield f"flat-{w}x{h}x{c}", np.broadcast_to(r.integers(0, 256, c, np.uint8), (h, w, c)).copy()
            yield f"runs-{w}x{h}x{c}", np.repeat(r.integers(0, 256, (h, w, c), np.uint8), r.integers(1, 9, w), axis=1)[:, :w]
            yield f"rare-{w}x{h}x{c}", np.where(r.random((h, w, c)) < .02, 255, 7).astype(np.uint8)
        y, x = np.mgrid[:1080, :1920]
        disc = np.clip(300 - np.hypot(x - 960, y - 540), 0, 1)[..., None]  # a smooth edge on a flat ground
        yield f"disc-{c}", np.round(disc * np.arange(200, 200 + c) + (1 - disc) * 20).astype(np.uint8)
        yield f"gradient-{c}", np.stack([(x // 8 + y // 5 * k) & 255 for k in range(c)], -1).astype(np.uint8)
        yield f"all255-{c}", np.full((1080, 1920, c), 255, np.uint8)
        yield f"noise-large-{c}", r.integers(0, 256, (1080, 1920, c), np.uint8)
        # The writer codes bands of 256 KiB of rows: one row less than two and three bands, and up to one more; a band
        # of many short rows; rows longer than a band.
        for w, h in ((640, 204 * 4 // c), (640, 205 * 4 // c), (640, 206 * 4 // c), (640, 307 * 4 // c),
                     (640, 308 * 4 // c), (1, 400_000), (200_001, 3)):
            yield f"noise-{w}x{h}x{c}", r.integers(0, 256, (h, w, c), np.uint8)
            yield f"rows-{w}x{h}x{c}", np.repeat(r.integers(0, 256, (h, 1, c), np.uint8) // 200, w, axis=1)
        # Too large for an agent to be shown as it is, so coded a second time: grain on a slope, as a painted page has it,
        # beside an area without; and values so uneven that a code of theirs would be longer than 15 bits.
        grain = np.clip(r.normal((x / 12 + y / 9)[..., None], 6, (1080, 1920, c)), 0, 255).astype(np.uint8)
        grain[:200, 300:900] = 40
        yield f"grain-{c}", np.concatenate([grain, grain[:, ::-1]])
        steep = np.searchsorted(np.cumsum(.5 ** np.arange(1, 40)), r.random((2160, 1920, c))).astype(np.uint8) * 5
        yield f"steep-{c}", steep
    opaque = r.integers(0, 256, (700, 640, 4), np.uint8)
    opaque[..., 3] = 255
    yield "opaque", opaque
    yield "opaque-small", opaque[:3, :5]
    for y, x in ((0, 0), (349, 77), (699, 639)):
        nearly = opaque.copy()
        nearly[y, x, 3] = 254
        yield f"one-clear-pixel-{y}-{x}", nearly


@pytest.mark.parametrize("name,a", [pytest.param(n, a, id=n) for n, a in pictures()])
def test_the_pixels_come_back(name, a, tmp_path):
    (tmp_path / "raw").write_bytes(a.tobytes())
    h, w, c = a.shape
    # On seven threads; the probe fails unless the calling thread alone gives the same bytes.
    subprocess.run([PROBE, tmp_path / "raw", str(w), str(h), str(c), tmp_path / "p.png", "3", "7"], check=True)
    data = (tmp_path / "p.png").read_bytes()
    opaque = c == 4 and (a[..., 3] == 255).all()  # stored as RGB
    np.testing.assert_array_equal(decode(data), a[..., :3] if opaque else a)
    assert len(data) <= a.size * 9 / 8 + 2 * h + 128  # noise: 9 bits a byte at worst
    if name.startswith(("grain", "steep")):
        assert len(data) < a.size * .8
    if name.startswith(("disc", "all255")):
        assert len(data) < a.size / 40
