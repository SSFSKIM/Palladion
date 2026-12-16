"""FFV1 v3 closed-GOP experiment on the verified 18-picture Worker flight.

The edited file is an oracle, not available to an incremental encoder.
Use its crop as a stand-in for rendering the corresponding enlarged region.
No claim about physical pipe, readback, codec work or final mux savings.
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


def encode(source, dest, side, filters=()):
    run([*FFMPEG, "-n", "-i", source, "-map", "0:v:0", *filters, "-fps_mode", "passthrough",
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
    candidate = [[b if j in plan[i//CUT] else a for j, (a, b) in enumerate(zip(x, y, strict=True))]
                 for i, (x, y) in enumerate(zip(old, patch, strict=True))]
    copied = used = 0
    for i, (got, expected) in enumerate(zip(candidate, fresh, strict=True)):
        wrong = [j for j in range(side*side) if got[j] != expected[j]]
        check(b"".join(got) == b"".join(expected), f"wrong compressed picture at {i}: {wrong}")
        for j, data in enumerate(got):
            if j in plan[i//CUT]:
                used += len(data)
            else:
                copied += len(data)
    check(copied and used, "no mixed packet sources")
    print(config["pix_fmt"], "atlas", len(positions), "raw", amount, "old payload", copied,
          "new payload", used, "padded stream", (tmp/"patch.mkv").stat().st_size,
          "full edit", (tmp/"after.mkv").stat().st_size, "reference", (root/"worker-edit.mkv").stat().st_size,
          "exact packets", len(candidate))


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("root", type=Path)
    ap.add_argument("--side", type=int, choices=[2, 6, 10], default=10)
    args = ap.parse_args()
    root = args.root.resolve(strict=True)
    with tempfile.TemporaryDirectory(dir=root) as d:
        prove(root, Path(d), args.side)
