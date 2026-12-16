"""FFV1 v3 closed-GOP experiment on the verified 18-picture Worker flight.

Default: compare compressed packets using a crop of a known-good edit.
--direct: encode the actual Worker atlas, copy untouched encoded slices
from the matching seed, and check the final file before publishing it.
Private fixture only, not a general parser, cache or timing harness.
"""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
from subprocess import PIPE, run
import tempfile

TOOLS = Path(os.environ["PALLADION_INSTALL"]) / "bin"
FFMPEG = [TOOLS/"ffmpeg", "-nostdin", "-v", "error", "-xerror", "-filter_threads", "1", "-threads", "1"]
W, H, N, CUT = 1920, 1080, 18, 6


def check(condition, message):
    if not condition:
        raise ValueError(message)


def selected(root, side):
    """Expand real 64x4 changes to complete slice histories from each keyframe."""
    dx, dy = W//side, H//side
    check(dx*side == W and dy*side == H and dx % 64 == dy % 4 == 0, "unaligned grid")
    marked = []
    for i in range(N):
        cells = list(map(int, (root/"worker-edit"/f"{i}.cells").read_text().split()))
        check(cells == sorted(set(cells)) and cells and cells[0] >= 0 and cells[-1] < 8100, "cell stream")
        marked.append({(t//30*4//dy)*side + t%30*64//dx for t in cells})
    return [set().union(*marked[i:i+CUT]) for i in range(0, N, CUT)]


def split(packet, count):
    # Only our own level-3 streams with slicecrc=1. Size excludes the
    # 24-bit size, 8-bit error status and 32-bit CRC. Preserve all bytes.
    result = []
    end = len(packet)
    for _ in range(count):
        check(end >= 8 and packet[end-5] == 0, "short or failed slice")
        n = int.from_bytes(packet[end-8:end-5], "big")
        check(0 < n <= end-8, "bad slice size")
        result.append(packet[end-8-n:end])
        end -= n+8
    check(not end, "unexpected slice count")
    return result[::-1]


def packets(path, side):
    fields = "stream=extradata_hash,pix_fmt,width,height,time_base:packet=pts,flags,size,data_hash"
    meta = json.loads(run([TOOLS/"ffprobe", "-v", "error", "-select_streams", "v:0",
                           "-show_entries", fields, "-show_data_hash", "sha256", "-of", "json", path],
                          check=True, stdout=PIPE).stdout)
    stream, = meta["streams"]
    check(stream["width"] == W and stream["height"] == H and stream["time_base"] == "1/1000"
          and stream["extradata_hash"].startswith("SHA256:"), "wrong configuration")
    data = run([*FFMPEG, "-i", path, "-map", "0:v:0", "-c:v", "copy", "-f", "data", "pipe:1"],
               check=True, stdout=PIPE).stdout
    pos = 0
    parts = []
    for i, p in enumerate(meta["packets"]):
        end = pos + int(p["size"])
        payload = data[pos:end]
        check("SHA256:"+sha256(payload).hexdigest() == p["data_hash"], "packet boundary")
        check(p["flags"].startswith("K") == (i % CUT == 0) and p["pts"] == (i*1000+15)//30, "timeline")
        parts.append(split(payload, side*side))
        pos = end
    check(pos == len(data) and len(parts) == N, "packet count")
    return stream, parts


def encode(source, dest, side):
    run([*FFMPEG, "-n", "-i", source, "-map", "0:v:0", "-fps_mode", "passthrough",
         "-threads", "2", "-c:v", "ffv1", "-level", "3", "-g", str(CUT),
         "-slices", str(side*side), "-slicecrc", "1", dest], check=True)
    return packets(dest, side)


def atlas_filters(positions, side, pack):
    dx, dy = W//side, H//side
    size = len(positions)
    labels = lambda prefix: "".join(f"[{prefix}{i}]" for i in range(size))
    graph = f"split={size}"+labels("a")+";"
    layout = []
    for i, pos in enumerate(positions):
        x, y = pos % side * dx, pos // side * dy
        layout.append(f"{x}_{y}")
        left, top = (x, y) if pack else (0, i*dy)
        graph += f"[a{i}]crop={dx}:{dy}:{left}:{top}[b{i}];"
    graph += labels("b")
    if pack:
        return graph + f"vstack=inputs={size}"
    return graph + f"xstack=inputs={size}:fill=black:layout={'|'.join(layout)},pad={W}:{H}:0:0"


def replacement(source, tmp, side, positions, fmt):
    # The actual input to the replacement encoder is a tight vertical
    # atlas. Stock ffmpeg still codes the padded frame, including black.
    rgb = fmt == "bgra"
    check(rgb or fmt == "yuv420p", "unexpected layout")
    raw = "rgba" if rgb else "nv12"
    if source.suffix == ".raw":
        atlas = source
    else:
        atlas = tmp/"crop.raw"
        run([*FFMPEG, "-n", "-i", source, "-vf", atlas_filters(positions, side, True),
             "-fps_mode", "passthrough", "-threads", "1", "-pix_fmt", raw, "-f", "rawvideo", atlas], check=True)
    w, h = W//side, H//side*len(positions)
    amount = atlas.stat().st_size
    check(amount == w*h*N*(8 if rgb else 3)//2, "atlas extent")
    dest = tmp/"patch.mkv"
    run([*FFMPEG, "-n", "-f", "rawvideo", "-pix_fmt", raw, "-s", f"{w}x{h}", "-framerate", "30",
         "-i", atlas, "-vf", atlas_filters(positions, side, False), "-pix_fmt", fmt,
         "-threads", "2", "-c:v", "ffv1", "-level", "3", "-g", str(CUT),
         "-slices", str(side*side), "-slicecrc", "1", dest], check=True)
    return amount, packets(dest, side)


def splice(old, patch, plan):
    # Entropy context can carry between pictures. Change the source
    # of a slice only at a verified keyframe, never in the middle.
    return [[b if j in plan[i//CUT] else a for j, (a, b) in enumerate(zip(x, y, strict=True))]
            for i, (x, y) in enumerate(zip(old, patch, strict=True))]


def prove(root, tmp, side):
    plan = selected(root, side)
    print("grid", side, "GOPs", [len(p) for p in plan], "indices", [sorted(p) for p in plan], flush=True)
    config, old = encode(root/"worker-seed.mkv", tmp/"before.mkv", side)
    revised, fresh = encode(root/"worker-edit.mkv", tmp/"after.mkv", side)
    check(config == revised, "different codec configurations")
    check(all(a != b for a,b in zip(old, fresh)), "fixture needs every picture changed")
    positions = sorted(set().union(*plan))
    amount, (patch_config, patch) = replacement(root/"worker-edit.mkv", tmp, side, positions, config["pix_fmt"])
    check(config == patch_config, "replacement codec configuration")
    candidate = splice(old, patch, plan)
    copied = used = 0
    for i, (got, expected) in enumerate(zip(candidate, fresh, strict=True)):
        wrong = [j for j in range(side*side) if got[j] != expected[j]]
        check(b"".join(got) == b"".join(expected), f"wrong compressed picture at {i}: {wrong}")
        for j, data in enumerate(got):
            if j in plan[i//CUT]:
                used += len(data)
            else:
                copied += len(data)
    if side == 2:
        check(not copied and used, "expected a full rewrite with four quadrants")
    else:
        check(copied and used, "no mixed packet sources")
    print(config["pix_fmt"], "atlas", len(positions), "raw", amount, "old payload", copied,
          "new payload", used, "padded stream", (tmp/"patch.mkv").stat().st_size,
          "full edit", (tmp/"after.mkv").stat().st_size, "reference", (root/"worker-edit.mkv").stat().st_size,
          "exact packets", len(candidate))


def elements(blob):
    # Finite-size EBML only: this fixture's seekable, completed FFmpeg files.
    def field(i, size=False):
        n = 9 - blob[i].bit_length()
        check(n <= (8 if size else 4) and i+n <= len(blob), "invalid EBML field")
        v = int.from_bytes(blob[i:i+n], "big")
        if size:
            v -= 1 << (7*n)
            check(v != (1 << (7*n))-1, "unknown EBML size")
        return v, i+n

    i = 0
    while i < len(blob):
        code, start = field(i)
        length, start = field(start, True)
        i = start + length
        check(i <= len(blob), "truncated EBML element")
        yield code, blob[start:i]


def element(code, payload):
    check(len(payload) < (1 << 28)-1, "fixture too large")
    return bytes.fromhex(code) + (len(payload) + (1 << 28)).to_bytes(4, "big") + payload


def mux(seed, pictures, tmp, dest):
    # Narrow intermediate only: one FFV1 video track (1), no lacing,
    # 1ms scale, same duration as the seed. Drop old offsets and indexes.
    (header, ebml), (segment, contents) = elements(seed.read_bytes())
    check(header == 0x1a45dfa3 and segment == 0x18538067, "not a seed Matroska")
    meta = dict(elements(contents))
    body = element("1549a966", meta[0x1549a966]) + element("1654ae6b", meta[0x1654ae6b])
    blocks = [element("e7", b"\0")]
    for i, slices in enumerate(pictures):
        time = ((1000*i + 15)//30).to_bytes(2, "big")
        flags = b"\x80" if i % CUT == 0 else b"\0"
        blocks.append(element("a3", b"\x81" + time + flags + b"".join(slices)))
    body += element("1f43b675", b"".join(blocks))
    mid = tmp/"joined.mkv"
    mid.write_bytes(element("1a45dfa3", ebml) + element("18538067", body))
    run([*FFMPEG, "-n", "-i", mid, "-map", "0:v:0", "-c:v", "copy", dest], check=True)


def verify(root, path, config, pictures):
    check(packets(path, 10) == (config, pictures), "packets changed during remux")
    fields = "stream=color_range,color_space,color_primaries,color_transfer,chroma_location,r_frame_rate"
    def probe(f):
        return json.loads(run([TOOLS/"ffprobe", "-v", "error", "-show_entries", fields, "-of", "json", f],
                              stdout=PIPE, check=True).stdout)
    check(probe(path) == probe(root/"worker-seed.mkv"), "tags or rate changed")
    fmt = "rgba" if config["pix_fmt"] == "bgra" else "nv12"
    def hashes(file):
        result = run([*FFMPEG, "-i", file, "-map", "0:v:0", "-fps_mode", "passthrough", "-threads", "1",
                      "-pix_fmt", fmt, "-f", "framehash", "-hash", "sha256", "pipe:1"],
                     check=True, stdout=PIPE, text=True).stdout
        return [line.split(",")[-1].strip() for line in result.splitlines() if not line.startswith("#")]

    actual = hashes(path)
    expected = (root/"fresh.sha256").read_text().splitlines()
    check(len(actual) == len(expected) == N, "frame count")
    for i, (a,b) in enumerate(zip(actual, expected)):
        check(a == b, f"wrong decoded {fmt} picture at {i}")
    # A demuxer key flag alone does not prove independence.
    with tempfile.TemporaryDirectory(dir=root) as d:
        check("%" not in d, "segment pattern in path")
        run([*FFMPEG, "-n", "-i", path, "-map", "0:v:0", "-c:v", "copy", "-f", "segment",
             "-segment_frames", "6,12", "-reset_timestamps", "1", Path(d)/"%d.mkv"], check=True)
        for part in range(N//CUT):
            check(hashes(Path(d)/f"{part}.mkv") == expected[part*CUT:(part+1)*CUT],
                  f"non-independent part {part}")


def direct(root, tmp):
    seed = root/"worker-seed.mkv"
    config, old = packets(seed, 10)
    plan = selected(root, 10)
    positions = sorted(set().union(*plan))
    amount, (header, patch) = replacement(root/"atlas.raw", tmp, 10, positions, config["pix_fmt"])
    check(header == config, "incompatible patch")
    pictures = splice(old, patch, plan)
    reused = sum(len(piece) for i,p in enumerate(pictures) for j,piece in enumerate(p) if j not in plan[i//CUT])
    total = sum(len(piece) for p in pictures for piece in p)
    check(0 < reused < total and all(a != b for a,b in zip(pictures, old)), "missing changes or reuse")
    output = tmp/"check.mkv"
    mux(seed, pictures, tmp, output)
    verify(root, output, config, pictures)
    os.link(output, root/"worker-edit.mkv")  # refuse an existing destination
    print(config["pix_fmt"], "GOP selected", [len(p) for p in plan], "atlas", amount,
          "seed", seed.stat().st_size, "padded", (tmp/"patch.mkv").stat().st_size,
          "copied", reused, "replaced", total-reused, "edit", output.stat().st_size,
          "verified packets and decoded pictures", N)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("root", type=Path)
    ap.add_argument("--side", type=int, choices=[2, 6, 10], default=10)
    ap.add_argument("--direct", action="store_true")
    args = ap.parse_args()
    root = args.root.resolve(strict=True)
    with tempfile.TemporaryDirectory(dir=root) as d:
        if args.direct:
            check(args.side == 10, "direct mode needs a 10x10 seed")
            direct(root, Path(d))
        else:
            prove(root, Path(d), args.side)
