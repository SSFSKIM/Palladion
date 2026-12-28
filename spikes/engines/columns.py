"""Do cells of a picture, each from an NVENC session of its own, make one HEVC picture side by side? Two tile columns, a
slice for each cell. Every cell must come out of the joined stream as it does from its own.
    python3 columns.py OUT [--ffmpeg F]"""
import argparse, json, os, subprocess, sys
from pathlib import Path

import numpy as np

import hevc, splice
from bits import BitReader, BitWriter, escape, split_annexb, unescape

W, H, N = 1920, 1024, 60


def frames(still):
    rng = np.random.default_rng(1)
    noise = rng.integers(0, 256, (900, 1200)).astype(np.float32)
    big = np.kron(noise, np.ones((4, 4), np.float32))
    t = ((big[:-4, :-4] + big[4:, :-4] + big[:-4, 4:] + big[4:, 4:]) / 4).astype(np.uint8)
    for i in range(N):
        a = 2 * np.pi * i / 30
        x, y = int(900 + 300 * np.sin(a) + 3 * i), int(900 + 300 * np.cos(1.7 * a))
        p = t[y:y + H, x:x + W].copy()
        if still:  # flat about every cell's edges
            for e in range(0, W + 1, W // 2): p[:, max(e - 64, 0):e + 64] = 128
            for e in range(0, H + 1, 256): p[max(e - 64, 0):e + 64] = 128
        c = 255 - p[::2, ::2]
        yield p, c, p[1::2, 1::2] // 2 + 64


def encode(source, w, h, constrained, path, ffmpeg):
    splice.W = w
    splice.write(source, "nvenc", constrained, h, 1, 600, path, ffmpeg)


def tiled(nal, columns):
    """The picture parameter set with so many equal tile columns, and nothing filtered across tiles or slices."""
    rbsp = unescape(nal)
    r = BitReader(rbsp, 16)
    r.ue(), r.ue(), r.flag(), r.flag(), r.u(3), r.flag(), r.flag(), r.ue(), r.ue(), r.se(), r.flag(), r.flag()
    if r.flag(): r.ue()
    r.se(), r.se(), r.flag(), r.flag(), r.flag(), r.flag()
    at = r.pos
    tiles, wpp, across = r.flag(), r.flag(), r.flag()
    assert not tiles and not wpp
    last = len(rbsp) - 1
    while not rbsp[last]: last -= 1
    stop = last * 8 + 8 - (rbsp[last] & -rbsp[last]).bit_length()
    w = BitWriter()
    w.copy_bits(rbsp, 0, at)
    w.flag(1), w.flag(0), w.ue(columns - 1), w.ue(0), w.flag(1), w.flag(0), w.flag(0)
    w.copy_bits(rbsp, r.pos, stop)
    w.trailing()
    return escape(w.getvalue())


def place(nal, own, whole, x, y):
    """A cell's slice as that of the whole picture's which starts at block column x and row y."""
    rbsp = unescape(nal)
    splice.Reader.flags, plain = [], hevc.BitReader
    hevc.BitReader = splice.Reader
    try: info = hevc.parse_slice_header(rbsp, own["spss"], own["ppss"])
    finally: hevc.BitReader = plain
    pps_own, pps = own["ppss"][info.pps_id], next(iter(whole["ppss"].values()))
    sps = whole["spss"][pps["sps_id"]]
    r, w = BitReader(rbsp, 16), BitWriter()
    w.copy_bits(rbsp, 0, 16)
    r.flag()
    first = not x and not y
    w.flag(first)
    if hevc.is_irap(info.nal_type): w.flag(r.flag())
    w.ue(r.ue())
    across, down = (-(-sps[k] // 32) for k in ("width", "height"))
    if not first:
        if pps["dependent_slices"]: w.flag(0)
        w.u(hevc.ceil_log2(across * down), y * across + x)
    end = info.hdr_end
    if pps_own["loop_filter_across_slices"]: end = splice.Reader.flags[-1]
    w.copy_bits(rbsp, r.pos, end)
    w.ue(0)  # no entry points: the slice is in one tile
    w.trailing()
    return escape(w.getvalue() + rbsp[info.data_start:])


def decode(path, w, h, ffmpeg):
    p = subprocess.run([ffmpeg, "-v", "error", "-i", str(path), "-f", "rawvideo", "-pix_fmt", "yuv420p", "-"], capture_output=True, check=True)
    if p.stderr: print(path.name, p.stderr.decode()[:300])
    return np.frombuffer(p.stdout, np.uint8).reshape(-1, h * 3 // 2 * w)


def planes(v, w, h):
    return v[:, :w * h].reshape(-1, h, w), v[:, w * h:w * h * 5 // 4].reshape(-1, h // 2, w // 2), v[:, w * h * 5 // 4:].reshape(-1, h // 2, w // 2)


def trial(name, constrained, still, columns, rows, out, ffmpeg):
    source = list(frames(still))
    cw, ch = W // columns, H // rows
    encode(source, W, H, constrained, out / "whole.h265", ffmpeg)
    nals, whole = splice.slices((out / "whole.h265").read_bytes())
    sets = [n for n, row in nals if row is None and hevc.nal_type_of(n) in (32, 33, 34)][:3]
    sets = [tiled(n, columns) if hevc.nal_type_of(n) == 34 else n for n in sets]
    cells = {}
    for y in range(rows):
        for x in range(columns):
            path = out / f"{name}-{x}-{y}.h265"
            encode([(a[y * ch:(y + 1) * ch, x * cw:(x + 1) * cw], *(p[y * ch // 2:(y + 1) * ch // 2, x * cw // 2:(x + 1) * cw // 2] for p in (b, c)))
                    for a, b, c in source], cw, ch, constrained, path, ffmpeg)
            own_nals, own = splice.slices(path.read_bytes())
            cells[x, y] = [place(n, own, whole, x * cw // 32, y * ch // 32) for n, row in own_nals if row is not None], path
    joined = out / f"{name}.h265"
    pictures = [b"".join(b"\0\0\0\1" + n for n in sets)]
    # Any order within a picture is an order of slices only if it follows the tiles: column by column.
    for i in range(N):
        pictures += [b"\0\0\0\1" + cells[x, y][0][i] for x in range(columns) for y in range(rows)]
    joined.write_bytes(b"".join(pictures))
    both = planes(decode(joined, W, H, ffmpeg), W, H)
    worst = {}
    for (x, y), (_, path) in cells.items():
        alone = planes(decode(path, cw, ch, ffmpeg), cw, ch)
        d = 0
        for k, (p, q) in enumerate(zip(both, alone)):
            s = 2 if k else 1
            part = p[:, y * ch // s:(y + 1) * ch // s, x * cw // s:(x + 1) * cw // s]
            d = max(d, int(np.abs(part.astype(np.int16) - q).max()))
        worst[f"{x},{y}"] = d
    size = sum(p.stat().st_size for _, p in cells.values()) / (out / "whole.h265").stat().st_size
    print(name, f"{columns}x{rows}", "frames", len(both[0]), "largest difference by cell", worst, f"bytes {size:.2f} of the whole picture's", flush=True)


ap = argparse.ArgumentParser()
ap.add_argument("out", type=Path)
ap.add_argument("--ffmpeg", default="ffmpeg")
a = ap.parse_args()
a.out.mkdir(exist_ok=True, parents=True)
for name, constrained, still, columns, rows in (("still", False, True, 2, 4), ("plain", False, False, 2, 1), ("constrained", True, False, 2, 1),
                                                ("constrained", True, False, 2, 4), ("constrained", True, False, 4, 4)):
    trial(name, constrained, still, columns, rows, a.out, a.ffmpeg)
