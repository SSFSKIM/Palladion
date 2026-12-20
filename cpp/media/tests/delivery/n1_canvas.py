"""Private N1 w_math diagnostic, not a throughput test. Python 3.10+, pinned FFmpeg.

PALLADION_INSTALL=... python3 -I n1_canvas.py grid.pages fresh.rgba NEW.mkv

15 positions at 1080p60. As at d0a4a13ea, each row-major 64x4 site
has one directory byte. Each set bit (low first) supplies one tight
8x4 RGBA8 page in site order, *after* the complete directory. No page
means opaque black on this picture, not a hold. No archive counts.
"""
import io
import json
import os
from pathlib import Path
import subprocess as sp
import sys
from tempfile import TemporaryDirectory


W, H, N = 1920, 1080, 15
PITCH = W * 4
PICTURE = PITCH * H
COLS = W // 64
SITES = COLS * (H // 4)
PAGE = 8 * 4 * 4
BLACK = b"\0\0\0\xff"
TAGS = ["-color_primaries", "bt709", "-color_trc", "iec61966-2-1"]


def need(ok, why):
    if not ok:
        raise ValueError(why)


def controls():
    # Exercise disappearance even if the real images never shrink. Both
    # ends of the canvas, a retained neighbour with a new alpha, then empty.
    empty = bytes(SITES)
    first = b"\x03" + bytes(SITES - 2) + b"\x80"
    second = b"\x02" + bytes(SITES - 1)
    red, blue = bytes((241, 1, 2, 3)), bytes((7, 8, 99, 0))
    corner = red * 31 + bytes((11, 12, 13, 14))
    wire = first + red * 32 + blue * 32 + corner + second + red * 32 + empty * (N - 2)
    seen = 0

    def inspect(frame):
        nonlocal seen
        if seen == 0:
            need(frame[:64] == bytes((2, 1, 241, 3)) * 8
                 + bytes((99, 8, 7, 0)) * 8, "channel or page order")
            need(frame[-32:] == bytes((2, 1, 241, 3)) * 7 + bytes((13, 12, 11, 14)), "bottom right")
        elif seen == 1:
            need(frame[:32] == frame[-32:] == BLACK * 8, "stale page")
            need(frame[32:64] == bytes((2, 1, 241, 3)) * 8, "retained page not updated")
        elif seen == 2:
            need(frame == BLACK * (W * H), "stale pixel in empty picture")
        seen += 1

    counts, restored = consume(io.BytesIO(wire), inspect)
    need(seen == N and counts == [3, 1] + [0] * (N - 2) and restored == 3,
         "bad transition counts")
    tail = empty * (N - 1) + second
    for malformed, why in ((wire[:-1], f"directory {N-1}:"),
                           (tail + corner[:-1], f"pages {N-1}:"),
                           (wire + b"\0", "pages: trailing")):
        try:
            consume(io.BytesIO(malformed), lambda frame: None)
        except ValueError as err:
            need(str(err).startswith(why), ("unexpected rejection", err))
            continue
        raise ValueError(f"missing rejection: {why}")


def exact(src, size, label):
    data = src.read(size)
    need(len(data) == size, f"{label}: expected {size} bytes, got {len(data)}")
    return data


def eof(src, label):
    need(not src.read(1), f"{label}: trailing data after {N} frames")


def scatter(canvas, previous, current, payload):
    cursor = restored = 0
    for site, mask in enumerate(current):
        work = mask | previous[site]
        while work:
            bit = work & -work
            work ^= bit
            if mask & bit:
                page = bytearray(payload[cursor:cursor + PAGE])
                cursor += PAGE
                page[0::4], page[2::4] = page[2::4], page[0::4]  # RGBA -> BGRA
            else:
                page = BLACK * 32
                restored += 1
            row, col = divmod(site, COLS)
            start = row * 4 * PITCH + col * 256 + (bit.bit_length() - 1) * 32
            for y in range(4):
                offset = start + y * PITCH
                canvas[offset:offset + 32] = page[32*y:32*y + 32]
    need(cursor == len(payload) and len(canvas) == PICTURE, "scatter extent")
    return restored


def consume(src, send):
    canvas = bytearray(BLACK) * (W * H)
    previous = bytes(SITES)
    counts = []
    restored = 0
    for i in range(N):
        current = exact(src, SITES, f"directory {i}")
        count = sum(map(int.bit_count, current))
        counts.append(count)
        restored += scatter(canvas, previous, current, exact(src, count * PAGE, f"pages {i}"))
        previous = current
        send(canvas)  # synchronous: complete the write before mutating the same buffer
    eof(src, "pages")
    return counts, restored


def encode(ffmpeg, source, movie):
    # Same RGB tags and output as readback.cpp. Already swizzled before
    # the pipe. Let the pinned CLI choose its default slices, coder and GOP.
    cmd = [*ffmpeg, "-n", "-f", "rawvideo", "-pix_fmt", "bgra", "-s", f"{W}x{H}",
           "-framerate", "60/1", "-threads", "1", *TAGS, "-i", "pipe:0",
           "-c:v", "ffv1", "-threads", "1", "-level", "3", "-pix_fmt", "bgra",
           *TAGS, "-f", "matroska", movie]
    with source.open("rb") as src, sp.Popen(cmd, stdin=sp.PIPE) as proc:
        def send(frame):
            need(proc.stdin.write(frame) == PICTURE, "short canvas write")

        stats = consume(src, send)
        proc.stdin.close()
        need(proc.wait() == 0, "encoder failed")
    return stats


def check_extent(movie):
    # A decoder can ignore a missing index or extra bytes. Expect just
    # EBML header + one finite Segment from the seekable CLI Matroska mux.
    with movie.open("rb") as src:
        def size(tag):
            need(exact(src, 4, "element") == tag, "wrong Matroska element")
            lead = exact(src, 1, "size")[0]
            need(lead, "invalid EBML length")
            width = 9 - lead.bit_length()
            rest = exact(src, width - 1, "size")
            value = ((lead ^ (256 >> width)) << (8 * len(rest))) | int.from_bytes(rest, "big")
            need(value != (1 << (7 * width)) - 1, "unknown extent")
            return value

        src.seek(size(b"\x1a\x45\xdf\xa3"), os.SEEK_CUR)
        length = size(b"\x18\x53\x80\x67")
        need(src.tell() + length == os.fstat(src.fileno()).st_size, "short Matroska or trailer")


def verify(ffmpeg, ffprobe, movie, fresh):
    check_extent(movie)
    info = json.loads(sp.check_output([ffprobe, "-v", "error", "-threads", "1",
                                       "-show_streams", "-show_packets", "-of", "json", movie]))
    stream, = info["streams"]
    for key, expected in dict(codec_name="ffv1", width=W, height=H, pix_fmt="bgra",
                              color_primaries="bt709", color_transfer="iec61966-2-1",
                              time_base="1/1000", avg_frame_rate="60/1").items():
        need(stream.get(key) == expected, (key, stream.get(key), expected))
    pts = [p["pts"] for p in info["packets"]]
    need(pts == [(1000*i + 30)//60 for i in range(N)], ("unexpected clock", pts))

    # No frame limit, no sync duplication or dropping. Fresh is never a
    # candidate input. Compare exact RGBA, including alpha and removed pages.
    cmd = [*ffmpeg, "-threads", "1", "-err_detect", "explode", "-i", movie,
           "-map", "0:v:0", "-fps_mode", "passthrough", "-threads", "1",
           "-pix_fmt", "rgba", "-f", "rawvideo", "pipe:1"]
    with fresh.open("rb") as truth, sp.Popen(cmd, stdout=sp.PIPE) as proc:
        for i in range(N):
            got = exact(proc.stdout, PICTURE, f"decode {i}")
            want = exact(truth, PICTURE, f"fresh {i}")
            if got != want:
                k = next(j for j in range(PICTURE) if got[j] != want[j])
                raise ValueError(f"frame {i} x={k//4 % W} y={k//PITCH} {'RGBA'[k%4]}: "
                                 f"decoded {got[k]}, fresh {want[k]}")
        eof(truth, "fresh")
        eof(proc.stdout, "decode")
        need(proc.wait() == 0, "decoder failed")


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    pages, fresh, out = map(Path, sys.argv[1:])
    bindir = Path(os.environ["PALLADION_INSTALL"]) / "bin"
    ffmpeg = [bindir / "ffmpeg", "-v", "error", "-xerror", "-nostdin", "-filter_threads", "1"]
    controls()
    with TemporaryDirectory(prefix="n1-canvas-", dir=out.absolute().parent) as tmp:
        movie = Path(tmp) / "canvas.mkv"
        counts, restored = encode(ffmpeg, pages, movie)
        verify(ffmpeg, bindir / "ffprobe", movie, fresh)
        os.link(movie, out)  # only a checked file; never replace an existing name
    wire = N * SITES + sum(counts) * PAGE
    writes = PICTURE + (sum(counts) + restored) * PAGE
    print(f"pages={counts} total={sum(counts)} restored={restored} wire={wire} "
          f"canvas_writes={writes} pipe={N*PICTURE} closed={out.stat().st_size}")
    print("PASS N1 canvas: disappearance and malformed-wire controls; "
          "15 FFV1 BGRA pictures at 60/1 decoded exactly to fresh RGBA")


if __name__ == "__main__":
    main()
