"""Which settings decide how many 4K pictures a second NVENC codes at P1, and what does each cost in size?

Frames are on the GPU before the clock starts (nvceil), so this is the encoder's ceiling without the renderer. `rates`
runs every setting on one clip; the shipped setting comes back after every few rows, so another program's use of the
encoder shows. `quality` encodes three real 4K clips at several QPs with a list of settings, and reads each one's size
at the shipped setting's quality.

    spikes/encodeceiling/nvenc/build.sh
    python3 -u spikes/encodespeed/settings.py OUT [--only rates|quality] [--rows NAME ...] [--rounds N]
"""
import argparse
import json
import math
import os
from pathlib import Path
from statistics import median
import subprocess
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "spikes/bandencode"), str(ROOT / "cpp/render/source/tests")]
NVCEIL = ROOT / "spikes/encodeceiling/nvenc/build/nvceil"
W, H, FRAMES = 3840, 2160, 60
SHOTS = ("linearity_native", "recap_native", "illustration")
QPS = {"hevc": (12, 16, 20, 24, 28), "h264": (12, 16, 20, 24, 28), "av1": (32, 56, 80, 104, 128)}

# name: (nvceil's options, NVCEIL_RAW). The shipped setting is the empty one.
BASE = "shipped"
ROWS = {
    BASE: ([], ""),
    "two sessions, no split": (["--sessions", 2, "--split", "off"], ""),
    "two sessions, split": (["--sessions", 2], ""),
    "queue of 12": (["--inflight", 12], ""),
    "low latency": (["--tuning", "ll"], ""),
    "ultra low latency": (["--tuning", "ull"], ""),
    "ultra low latency, split": (["--tuning", "ull", "--split", 2], ""),
    "lossless": (["--tuning", "lossless", "--profile", "auto"], ""),
    "ultra high quality": (["--tuning", "uhq"], ""),
    "only key frames": (["--gop", 1], ""),
    "one reference": (["--refs", 1], ""),
    "whole-pixel motion": ([], "mv=1"),
    "half-pixel motion": ([], "mv=2"),
    "blocks of 16 at least": ([], "mincu=2"),
    "blocks of 32 only": ([], "mincu=3"),
    "blocks of 16 at most": ([], "maxcu=2"),
    "constrained intra": ([], "cip=1"),
    "no deblocking": ([], "nodeblock=1"),
    "four slices": ([], "slices=4"),
    "grey only": ([], "mono=1"),
    "QP 0": (["--qp", 0], ""),
    "QP 51": (["--qp", 51], ""),
    "one B picture": (["--bframes", 1], ""),
    "three B pictures": (["--bframes", 3], ""),
    "adaptive quantization": (["--aq", "on"], ""),
    "P1, split": (["--split", 2], ""),
    "P2": (["--preset", "p2", "--split", 2], ""),
    "P3": (["--preset", "p3", "--split", 2], ""),
    "P3, blocks of 32 only": (["--preset", "p3", "--split", 2], "mincu=3"),
    "P4": (["--preset", "p4", "--split", 2], ""),
    "AV1": (["--codec", "av1"], ""),
    "AV1, ultra low latency": (["--codec", "av1", "--tuning", "ull"], ""),
    "AV1, blocks of 16 at least": (["--codec", "av1"], "minpart=3"),
    "H.264": (["--codec", "h264"], ""),
    "H.264, ultra low latency": (["--codec", "h264", "--tuning", "ull"], ""),
    "H.264, CAVLC": (["--codec", "h264"], "entropy=2"),
    "H.264, no deblocking": (["--codec", "h264"], "nodeblock=1"),
}


def codec(options):
    return options[options.index("--codec") + 1] if "--codec" in options else "hevc"


def nvceil(clip, options, raw, log, more):
    cmd = [NVCEIL, "--input", clip, "--size", f"{W}x{H}", "--frames", FRAMES, "--fps", 30, *more, *options]
    with log.open("a") as f:
        got = subprocess.run([str(c) for c in cmd], env=dict(os.environ, NVCEIL_RAW=raw), stdout=subprocess.PIPE, stderr=f, text=True)
    try:
        report = json.loads(got.stdout.strip().splitlines()[-1])
    except (IndexError, json.JSONDecodeError):
        report = {}
    if got.returncode or "result" not in report:
        report.setdefault("error", f"exit {got.returncode}")
    return report


def rates(clip, names, out, rounds):
    order = []
    for i, name in enumerate(n for n in names if n != BASE):
        order += [BASE] * (i % 5 == 0) + [name]
    order.append(BASE)
    samples = {}
    for i in range(rounds):
        for name in order if i % 2 == 0 else order[::-1]:
            options, raw = ROWS[name]
            qp = [] if "--qp" in options or name == "lossless" or codec(options) == "av1" else ["--qp", 20]
            r = nvceil(clip, options, raw, out / "rates.log", ["--chunk", 480, "--gop", 60, "--clip", 480 * (2 if "--sessions" in options else 1), "--loops", 3, *qp])
            got = dict(error=r["error"]) if "error" in r else dict(
                fps=r["result"]["fps"], bytes=r["result"]["bytes"], pictures=1440 * (2 if "--sessions" in options else 1), effective=r.get("effective"), nvml=r.get("nvml"))
            samples.setdefault(name, []).append(got)
            print(f"{name:28} {got.get('error') or round(got['fps'], 1)}", flush=True)
            (out / "rates.json").write_text(json.dumps(samples, indent=1) + "\n")
    base = median(s["fps"] for s in samples[BASE] if "fps" in s)
    print(f"\n{'setting':28} {'pictures/s':>10} {'range':>13}  of shipped  bytes a picture")
    for name, got in samples.items():
        fps = [s["fps"] for s in got if "fps" in s]
        print(f"{name:28} " + (f"{median(fps):10.1f} {min(fps):6.0f}-{max(fps):<6.0f}  {median(fps) / base:.3f}  {got[0].get('bytes', 0) / got[0].get('pictures', 1):8.0f}" if fps else got[0]["error"][:80]))


def rendered(shot, first, out):
    """RGBA frames from today's renderer, through a pipe."""
    import rate
    import video
    read, write = os.pipe()
    result = out / f"{shot['path'].stem}-{first}.json"
    with result.with_suffix(".log").open("w") as log:
        proc = subprocess.Popen([str(c) for c in (video.BUILD / "bin/pld-source-legacy", shot["path"], result, first, FRAMES, W, H, 1,
                                                  "verify", "reuse", f"write:{write}")],
                                env=rate.environment(False, out), stdout=log, stderr=subprocess.STDOUT, pass_fds=(write,))
    os.close(write)
    with open(read, "rb", buffering=1 << 20) as source:
        for _ in range(FRAMES):
            data = source.read(W * H * 4)
            if len(data) != W * H * 4:
                raise RuntimeError(f"the renderer stopped: {result.with_suffix('.log').read_text()[-500:]}")
            yield data
    if proc.wait():
        raise RuntimeError(f"the renderer failed: {result.with_suffix('.log').read_text()[-500:]}")


def clips(out, ffmpeg):
    """60 frames of each shot where the most of them differ, from today's renderer."""
    import size
    import video
    result = {}
    for name, shot in video.build_packages(list(SHOTS), out).items():
        keys = shot["keys"]
        new = np.array([1] + [a != b for a, b in zip(keys, keys[1:])])
        first = int(np.argmax(np.convolve(new, np.ones(FRAMES), "valid")))
        kept, result[name] = out / f"{name}.mkv", out / f"{name}.yuv"
        size.keep(rendered(shot, first, out), W, H, 30, kept, ffmpeg)
        subprocess.run([ffmpeg, "-v", "error", "-y", "-i", kept, "-f", "rawvideo", "-pix_fmt", "yuv420p", result[name]], check=True)
        kept.unlink()
        print(f"{name}: frames {first} to {first + FRAMES - 1}, {int(new[first:first + FRAMES].sum())} different", flush=True)
    return result


def at_quality(points, db):
    """Bytes at a mean luma PSNR, on straight lines in (dB, log bytes) between the QPs; None outside them."""
    points = sorted(points)
    for (a, x), (b, y) in zip(points, points[1:]):
        if a <= db <= b and a < b:
            return math.exp(math.log(x) + (math.log(y) - math.log(x)) * (db - a) / (b - a))
    return None


def quality(found, names, out, ffmpeg):
    table = {}
    for shot, clip in found.items():
        for name in names:
            options, raw = ROWS[name]
            for qp in QPS[codec(options)]:
                folder = out / "streams"
                r = nvceil(clip, options, raw, out / "quality.log",
                           ["--chunk", 60, "--loops", 1, "--warmup", 0, "--qp", qp, "--out", folder, "--verify", "--verify-min-db", 20, "--ffmpeg", ffmpeg])
                v = (r.get("verify") or {}).get("chunks") or {}  # its order check fails on slow motion, which is no fault here
                row = dict(qp=qp, bytes=(r.get("result") or {}).get("bytes"), verify=v)
                table.setdefault(shot, {}).setdefault(name, []).append(row)
                subprocess.run(["rm", "-rf", folder], check=True)
            print(shot, name, [(p["qp"], p["bytes"], p["verify"].get("psnr_y_mean")) for p in table[shot][name]], flush=True)
            (out / "quality.json").write_text(json.dumps(table, indent=1) + "\n")
    print("\nsize at the shipped setting's quality at QP 20, against its size")
    for shot, rows in table.items():
        base = next(p for p in rows[BASE] if p["qp"] == 20)
        db = base["verify"]["psnr_y_mean"]
        for name, points in rows.items():
            good = [(p["verify"]["psnr_y_mean"], p["bytes"]) for p in points if p["bytes"] and "psnr_y_mean" in p["verify"]]
            size = at_quality(good, db)
            print(f"{shot:20} {name:28} {db:5.1f} dB  " + (f"{size / base['bytes']:.3f}" if size else "outside its QPs"))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("output", type=Path)
    parser.add_argument("--only", choices=("rates", "quality"))
    parser.add_argument("--rows", nargs="+", choices=list(ROWS), default=list(ROWS))
    parser.add_argument("--clip", choices=SHOTS, default="illustration", help="for the rates")
    parser.add_argument("--rounds", type=int, default=1)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(exist_ok=True)
    found = {name: out / f"{name}.yuv" for name in SHOTS}
    if not all(p.exists() for p in found.values()):
        found = clips(out, args.ffmpeg)
    names = [BASE, *(n for n in args.rows if n != BASE)]
    if args.only != "quality":
        rates(found[args.clip], names, out, args.rounds)
    if args.only != "rates":
        quality(found, names, out, args.ffmpeg)


if __name__ == "__main__":
    main()
