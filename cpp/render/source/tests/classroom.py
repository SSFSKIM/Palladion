"""Build Classroom once, then check the real N4 submission and delivery route.

Run from the repository root under tools/env. Trace tests scheduling only;
lavapipe checks validated pixels, hardware also checks the legacy renderer.
"""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[4]


def run(*cmd, capture=False):
    return subprocess.run(cmd, check=True, timeout=300,
                          stdout=subprocess.PIPE if capture else None).stdout


def tool(name):
    prefix = os.getenv("PALLADION_INSTALL")
    return Path(prefix) / "bin" / name if prefix else name


def check(label, actual, expected, first, count, width, height):
    size = width * height * 4
    if len(actual) != count * size or len(expected) != count * size:
        raise ValueError(f"{label}: expected {count} frames of {size} bytes, got "
                         f"{len(actual)} and {len(expected)} bytes")
    if actual == expected:
        print(f"{label}: {count} frames, {len(actual)} bytes, no differences", flush=True)
        return
    for frame in range(count):
        start = frame * size
        pixels = set()
        delta = Counter()
        for i in range(start, start + size):
            if actual[i] != expected[i]:
                pixels.add((i - start) // 4)
                delta["RGBA"[i % 4], actual[i] - expected[i]] += 1
        if pixels:
            y, x = divmod(min(pixels), width)
            print(f"{label}: frame={first+frame} changed_pixels={len(pixels)} "
                  f"first_xy={x},{y} changed_bytes={sum(delta.values())} "
                  f"channel_signed_delta_counts={sorted(delta.items())}", flush=True)
    raise ValueError(f"{label}: differences need attribution; raw inputs retained")


def decode(movie, width, height, count):
    streams = json.loads(run(tool("ffprobe"), "-v", "error", "-count_frames",
                             "-show_entries", "stream=codec_name,width,height,nb_read_frames",
                             "-of", "json", movie, capture=True))["streams"]
    if streams != [dict(codec_name="ffv1", width=width, height=height, nb_read_frames=str(count))]:
        raise ValueError(f"wrong FFV1 stream: {streams}")
    return run(tool("ffmpeg"), "-v", "error", "-xerror", "-i", movie, "-fps_mode", "passthrough",
               "-pix_fmt", "rgba", "-f", "rawvideo", "-", capture=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executor", choices=("trace", "lavapipe", "hardware"))
    parser.add_argument("output", type=Path, help="new directory for the package, movies and raw frames")
    parser.add_argument("--build", type=Path, default=ROOT / "build/release")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir()
    os.environ["PALLADION_RUNTIME_DIR"] = str(out / "runtime")
    if args.executor == "lavapipe":
        os.environ["VK_DRIVER_FILES"] = os.environ["PALLADION_LAVAPIPE_ICD"]
        if lib := os.getenv("PALLADION_LAVAPIPE_LIBRARY_PATH"):
            os.environ["LD_LIBRARY_PATH"] = os.pathsep.join(filter(None, [lib, os.getenv("LD_LIBRARY_PATH")]))
    sys.path.insert(0, str(ROOT / "perf/c11/library/classroom"))
    from scene import classroom
    wire, package = out / "classroom.wire", out / "classroom.pldn"
    classroom(revised=False).write_wire(wire)
    run(args.build / "cpp/ir/pld-ir", "build", wire, "-o", package)

    # Inside the camera move, not a hold. Two distinct shutter samples.
    first, count, width, height, steps = 146, 4, 320, 180, 2
    params = (first, count, width, height)
    settings = [str(n) for n in (*params, steps)]
    run(args.build / "bin/pld-first-3d", package, out, *settings, args.executor)
    if args.executor == "trace":
        print("Trace: preparation and unloaded-mesh rejection only; no picture comparison.")
        return

    reference = None
    for window in (1, 3):
        path = out / f"window-{window}"
        raw = (path / "graph.rgba").read_bytes()
        check(f"decoded vs graph, window {window}",
              decode(path / "movie.mkv", width, height, count), raw, *params)
        if reference is not None:
            check("graph window 3 vs 1", raw, reference, *params)
        reference = raw
    stride = width * height * 4
    if len({reference[i:i+stride] for i in range(0, len(reference), stride)}) != count:
        raise ValueError("moving Classroom camera produced repeated pictures")
    if args.executor == "hardware":
        legacy = out / "legacy.rgba"
        run(args.build / "bin/pld-source-legacy", package, legacy, *settings)
        check("graph vs legacy", reference, legacy.read_bytes(), *params)
    else:
        print("Legacy comparison requires hardware.")


if __name__ == "__main__":
    main()
