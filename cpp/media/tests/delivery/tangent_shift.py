"""Private Linux probe at c8b25e43a. Warm pq-tangent-frames, palladiond and pld-ir.
tools/env python3 -Bu cpp/media/tests/delivery/tangent_shift.py

One pinned CPU, short private TMPDIR. Rebase whole FFV1 units by +/- one
output ordinal. Not an authored re-solve, device path or production mux.
"""
import argparse
from fractions import Fraction
import os
from pathlib import Path
import subprocess as sp
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import tangent_plan as plan
from tangent_plan import need
from tangent_surgery import REPO, FF, PROBE, SIZE, check_extent, decode, encode

FIRST = 1878
LENGTHS = (1, 1, 1, 12, 3)
N = sum(LENGTHS)


def compile_joiner(root):
    # As in n1_borrow's CMake rule, resolve the actual FFmpeg prefix,
    # not the aggregate installation's symlink directory.
    prefix = FF.resolve(strict=True).parent.parent
    lib = prefix/"lib"
    out = root/"packet-join"
    sp.run(["clang-20", "-std=c17", "-Wall", "-Wextra", "-O2", "-I"+str(prefix/"include"),
            HERE/"tangent_shift.c", "-o", out, "-Wl,-rpath,"+str(lib),
            lib/"libavformat.so", lib/"libavcodec.so", lib/"libavutil.so"], check=True, timeout=30)
    return out


def inspect(path, count):
    check_extent(path)
    p = sp.run([PROBE, "-v", "error", "-threads", "1", "-show_streams", "-show_format",
                "-show_packets", "-show_data_hash", "sha256", "-of", "json", path],
               check=True, capture_output=True, timeout=30)
    need(not p.stderr, p.stderr[:400])
    data = plan.load(p.stdout)
    s, = data["streams"]
    for k, v in dict(codec_type="video", codec_name="ffv1", width=1920, height=1080,
                     pix_fmt="bgra", field_order="progressive", color_range="pc",
                     color_transfer="iec61966-2-1", color_primaries="bt709",
                     time_base="1/1000", avg_frame_rate="30/1").items():
        need(s.get(k) == v, (path.name, k, s.get(k), v))
    need(s.get("color_space") in ("rgb", "gbr") and s["extradata_hash"] and s["extradata_size"],
         (path.name, "private data or matrix"))
    cfg = tuple(s.get(k) for k in ("color_space", "extradata_size", "extradata_hash",
                                    "chroma_location", "sample_aspect_ratio", "display_aspect_ratio"))
    rows = data["packets"]
    need(len(rows) == count, (path.name, "packet count"))
    pts, payload = [], []
    for i, row in enumerate(rows):
        need(row["pts"] == row["dts"] and row["stream_index"] == 0 and row["duration"] in (33, 34)
             and not row.get("side_data_list") and row["data_hash"] and int(row["size"]) > 0
             and row["flags"].strip("_") in ("", "K"), (path.name, i, row))
        pts.append(row["pts"])
        payload.append((row["data_hash"], int(row["size"]), row["flags"]))
    # Matroska can report nominal demux duration 33 even when the next
    # start or the actual Segment end is 34 ms later. Check both boundaries.
    end = 1000 * Fraction(data["format"]["duration"])
    need(end.denominator == 1, (path.name, "non-ms end", end))
    return cfg, payload, pts + [int(end)]


def clock(ticks):
    # Independent of av_rescale_q. No ties at 30 Hz.
    return [(i, t, round(Fraction(i*1000, 30))) for i, t in enumerate(ticks)
            if t != round(Fraction(i*1000, 30))]


def trial(exe, root, pair):
    tool = compile_joiner(root)
    before = pair["before"]
    print("package", before["package_hash"], "key_rows", before["rows_sha256"])
    raw, files = [], []
    for j, count in enumerate(LENGTHS):
        path = root/f"unit{j}.mkv"
        lo = FIRST + len(raw)
        raw.extend(encode(exe, root, pair, "before", lo, lo+count, path))
        files.append(path)
    need(len(raw) == N and len(set(raw[1:4])) == 3, "need observable neighbours of edited ordinal")
    seals = [plan.file_hash(f) for f in files]
    # Assembly reads only the independent movies. Unit 2 is exactly one
    # picture; neither change trims the interior of an entropy history.
    outputs = []
    for shift, mode in ((0, "absolute"), (1, "absolute"), (-1, "absolute"),
                        (1, "local"), (-1, "short")):
        order = [0, 1] + [2]*(1+shift) + [3, 4]
        dest = root/f"join{shift:+d}-{mode}.mkv"
        args = [token for j in order for token in (str(LENGTHS[j]), files[j])]
        sp.run([tool, mode, dest, *args], check=True, timeout=30)
        outputs.append((shift, mode, dest, plan.file_hash(dest)))
    print("CLOSED all five joins before verification")
    need([plan.file_hash(f) for f in files] == seals, "donor changed")

    packets, config = [], None
    for f, n in zip(files, LENGTHS, strict=True):
        cfg, body, ticks = inspect(f, n)
        if config is None:
            config = cfg
        need(cfg == config and not clock(ticks), (f.name, "config or clock", ticks))
        need([i for i, row in enumerate(body) if "K" in row[2]] == [0], (f.name, "reset"))
        need(decode(f, n) == raw[len(packets):len(packets)+n], (f.name, "not independent"))
        packets.extend(body)

    checked = N
    for shift, mode, path, seal in outputs:
        need(plan.file_hash(path) == seal, "changed join")
        # Expected order by cold *picture*, not by the unit selection loop.
        source = list(range(N))
        if shift > 0:
            source.insert(3, 2)
        elif shift < 0:
            del source[2]
        cfg, body, ticks = inspect(path, len(source))
        need(cfg == config and body == [packets[i] for i in source], (path.name, "ordered packets"))
        need(decode(path, len(source)) == [raw[i] for i in source], (path.name, "ordered pixels"))
        checked += len(source)
        bad = clock(ticks)
        if mode == "absolute":
            need(not bad, (path.name, "clock", bad))
        elif mode == "local":
            need(bad and bad[0] == (5, 166, 167) and ticks[-1] == 633, ("local clock escaped", ticks))
        else:
            need(bad == [(17, 566, 567)], ("short end escaped", ticks))
        print(path.name, "REFUSED" if bad else "PASS", "times_ms", ticks,
              "mismatch(index,observed,expected)", bad, "payload_B", sum(p[1] for p in body))
    print("PASS +/-1 FFV1: cold submissions", N, "revision submissions 0; copy cold/+/-", N, N+1, N-1,
          "negative copies", 2*N, "verified packets and pictures", checked, "decode_RGBA_B", checked*SIZE)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build-dir", type=Path, default=REPO/"build/release")
    args = ap.parse_args()
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1, "one pinned Linux CPU required")
    binary = args.build_dir.resolve()/"bin/pq-tangent-frames"
    need(binary.is_file(), "need warm pq-tangent-frames")
    plan.capture(args.build_dir, lambda root, pair: trial(binary, root, pair), original_only=True)
