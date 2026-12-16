"""Private FFV1 v3 packet experiment: only the pinned Worker 10x10 profile."""
import argparse
from hashlib import sha256
import os
import tempfile
import zlib
from pathlib import Path
from subprocess import PIPE, run
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from slices import CUT, FFMPEG, N, check, mux, packets, replacement, selected, split, verify

W, H = 192, 108


def compress(data, fmt, side):
    rgb = fmt == "bgra"
    check(rgb or fmt == "yuv420p", "unexpected layout")
    count, rem = divmod(len(data), W * H * side**2 * (8 if rgb else 3) // 2)
    check(not rem and count, "partial input")
    blob = run([*FFMPEG, "-f", "rawvideo", "-pix_fmt", "rgba" if rgb else "nv12",
                "-s", f"{W*side}x{H*side}", "-framerate", "30", "-i", "pipe:0",
                "-threads", "1", "-c:v", "ffv1", "-level", "3", "-coder", "rice",
                "-g", str(CUT), "-slices", str(side**2), "-slicecrc", "1",
                "-pix_fmt", fmt, "-f", "data", "-map", "0:v", "pipe:1"],
               input=data, stdout=PIPE, check=True).stdout
    return split(blob, count * side**2)


def relocate(small, row, fmt, index):
    # The fixed first slice starts with a key flag + slice header.
    # Rice terminates its header on a byte boundary. The payload
    # starts afresh there, unlike range-coded residuals.
    check(small[:2] == row[0][:2], "unexpected mini header")
    body = row[index][:int(LENGTHS[fmt][index])] + small[2:-8]
    footer = len(body).to_bytes(3, "big") + b"\0"
    data = body + footer
    return data + crc(data)


# Only for these two pinned encoder profiles, not arbitrary FFV1.
# The controls exercise every prefix length and both first-slice heads.
LENGTHS = {
    "bgra":    "2233333333333333333333333333443333333344333344444433334444443333444444333344444433444444443344444444",
    "yuv420p": "2233333333233333333333333333443333333344333344444433334444443333444444333344444433444444443344444444",
}
HEADS = {
    "bgra":    "f62f670fefb808650f3425b1b1bcb59b22efde3702ed8e15f874adaeb4c65f64",
    "yuv420p": "39b3bb2517628e7d2fd53449864352d32aae3d8344c33e4da848ebf574bcd803",
}


def profile(old, fmt):
    check(fmt in LENGTHS and len(old) >= 2, "profile")
    heads = [b"".join(piece[:int(n)] for piece, n in zip(row, LENGTHS[fmt], strict=True))
             for row in old]
    check(sha256(heads[0]+heads[1]).hexdigest() == HEADS[fmt], "seed prefix mismatch")
    check(all(h == heads[int(i % CUT != 0)] for i, h in enumerate(heads)), "variable header")


# CRC-32 polynomial, zero initial state and no final XOR or bit reflection.
REVERSE = bytes(int(f"{i:08b}"[::-1], 2) for i in range(256))


def crc(data):
    c = zlib.crc32(data.translate(REVERSE), 0xffffffff) ^ 0xffffffff
    return c.to_bytes(4, "little").translate(REVERSE)


def control(fmt):
    # Each screen position sees the same moving tile. Even when the
    # samples are identical, position zero and the other 99 are distinct.
    rgb = fmt == "bgra"
    pitch = W * (4 if rgb else 1)
    rows = H if rgb else H * 3 // 2
    compact, screen = bytearray(), bytearray()
    for t in range(CUT):
        for start, stop in [(0, H), (H, rows)]:
            plane = bytearray()
            for y in range(start, stop):
                line = bytes((x * (t+1) + y * 13 + t**2) % 256 for x in range(pitch))
                compact.extend(line)
                plane.extend(line * 10)
            screen.extend(plane * 10)
    tiny = compress(compact, fmt, 1)
    dense = compress(screen, fmt, 10)
    before = compress(bytes(len(screen)), fmt, 10)
    old = [before[i:i+100] for i in range(0, len(before), 100)]
    profile(old, fmt)
    for i, expected in enumerate(dense):
        t, j = divmod(i, 100)
        got = relocate(tiny[t], old[t], fmt, j)
        check(got == expected, f"{fmt}: wrong compressed slice {j}, position {t}")
    print(fmt, "matched", len(dense), "independent slice encodes")


def local(atlas, old, fmt, plan):
    profile(old, fmt)
    positions = sorted(set().union(*plan))
    check(len(old) == N == CUT * len(plan) and all(plan), "fixture shape")
    y = W * H * (4 if fmt == "bgra" else 1)
    uv = 0 if fmt == "bgra" else y // 2
    frame = (y+uv) * len(positions)
    check(atlas.stat().st_size == frame*N, "atlas size")
    # Send one closed six-picture history per selected spatial slice.
    # Its coding context is reset at the start, not on every picture.
    indices = []
    raw = bytearray()
    with atlas.open("rb") as f:
        for g, marked in enumerate(plan):
            block = f.read(frame*CUT)
            check(len(block) == frame*CUT, "truncated atlas")
            for slot, j in enumerate(positions):
                if j not in marked:
                    continue
                for k in range(CUT):
                    indices.append((g*CUT+k, j))
                    start = frame*k + y*slot
                    raw.extend(block[start:start+y])
                    if uv:
                        start = frame*k + y*len(positions) + uv*slot
                        raw.extend(block[start:start+uv])
    check(len(raw) == len(indices)*(y+uv), "wrong history extent")
    tiny = compress(raw, fmt, 1)
    patches = [{} for _ in old]
    for (i, j), piece in zip(indices, tiny, strict=True):
        check(crc(piece) == bytes(4), "bad mini checksum")
        patches[i][j] = relocate(piece, old[i], fmt, j)
    check(all(row.keys() == plan[i//CUT] for i, row in enumerate(patches)), "missing replacement")
    print(fmt, "codec input", len(indices), "slices", len(raw), "bytes; atlas", frame*N,
          "bytes; mini packets", sum(map(len, tiny)), flush=True)
    return patches


def direct(root, tmp, compare):
    seed = root/"worker-seed.mkv"
    config, old = packets(seed, 10)
    fmt = config["pix_fmt"]
    plan = selected(root, 10)
    patches = local(root/"atlas.raw", old, fmt, plan)
    if compare:
        # Test-only negative control for accidental wrong slot, plane,
        # key boundary, header length or checksum. Never feeds the join.
        positions = sorted(set().union(*plan))
        _, (header, padded) = replacement(root/"atlas.raw", tmp, 10, positions, fmt)
        check(header == config, "incompatible control")
        for i, row in enumerate(patches):
            for j, piece in row.items():
                check(piece == padded[i][j], f"wrong relocated slice {j} at {i}")
        print("all replacement bytes match padded control", flush=True)
    pictures = [[patches[i].get(j, piece) for j, piece in enumerate(row)]
                for i, row in enumerate(old)]
    output = tmp/"check.mkv"
    mux(seed, pictures, tmp, output)
    verify(root, output, config, pictures)
    os.link(output, root/"worker-edit.mkv")
    print(fmt, "verified", N, "pictures and", len(plan), "independent parts",
          output.stat().st_size, "bytes")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    modes = ap.add_mutually_exclusive_group(required=True)
    modes.add_argument("--control", action="store_true")
    modes.add_argument("--direct", type=Path)
    ap.add_argument("--compare-padded", action="store_true")
    args = ap.parse_args()
    if args.control:
        for layout in ("yuv420p", "bgra"):
            control(layout)
    else:
        root = args.direct.resolve(strict=True)
        with tempfile.TemporaryDirectory(dir=root) as d:
            direct(root, Path(d), args.compare_padded)
