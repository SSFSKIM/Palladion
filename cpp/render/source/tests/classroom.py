"""Build Classroom once, then check the real N4 submission and delivery route.

Run under tools/env after building pld-ir, pld-first-3d and pld-source-legacy.
Trace checks preparation and refusal; lavapipe checks validated pixels;
hardware additionally runs the old renderer and compares every RGBA byte.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[4]


def run(*cmd, capture=False):
    return subprocess.run(cmd, check=True, timeout=300,
                          stdout=subprocess.PIPE if capture else None).stdout


def tool(name):
    prefix = os.getenv("PALLADION_INSTALL")
    return Path(prefix) / "bin" / name if prefix else name


def check(label, actual, expected, first, count, width, height, *, classified=False):
    size = width * height * 4
    if len(actual) != count * size or len(expected) != count * size:
        raise ValueError(f"{label}: expected {count} frames of {size} bytes, got "
                         f"{len(actual)} and {len(expected)} bytes")
    if actual == expected:
        print(f"{label}: {count} frames, {len(actual)} bytes, no differences", flush=True)
        return
    totals = np.zeros(4, dtype=np.int64)
    maxima = np.zeros_like(totals)
    changed = np.zeros_like(totals)
    pixels = 0
    def frames(data):
        return np.frombuffer(data, np.uint8).reshape(count, height, width, 4)

    for frame, (a, b) in enumerate(zip(frames(actual), frames(expected)), first):
        if np.array_equal(a, b):
            continue
        delta = a.astype(np.int16) - b
        error = np.abs(delta)
        y, x = np.nonzero(np.any(error, axis=2))
        pixels += len(y)
        totals += error.sum(axis=(0, 1), dtype=np.int64)
        maxima = np.maximum(maxima, error.max(axis=(0, 1)))
        changed += np.count_nonzero(error, axis=(0, 1))
        values = delta[y, x]
        histogram = {}
        for c, channel in enumerate("RGBA"):
            offsets, frequencies = np.unique(values[:, c], return_counts=True)
            histogram[channel] = {int(k): int(n) for k, n in zip(offsets, frequencies) if k}
        print(f"{label}: frame={frame} changed_pixels={len(y)} "
              f"bbox_xy={x.min()},{y.min()}..{x.max()},{y.max()} "
              f"first_xy={x[0]},{y[0]} signed_delta_counts={histogram}", flush=True)
    print(f"{label}: changed_pixels={pixels} changed_bytes_RGBA={changed.tolist()} "
          f"max_abs_RGBA={maxima.tolist()} mean_abs_RGBA={(totals / (width*height*count)).tolist()}", flush=True)
    if classified and maxima.max() == 1 and maxima[3] == 0:
        print("Every changed channel is a one-code RGB difference accounted for by the controls.")
        return
    raise ValueError(f"{label}: differences need attribution; raw inputs retained")


def decode(movie, width, height, count):
    streams = json.loads(run(tool("ffprobe"), "-v", "error", "-count_frames",
                             "-show_entries", "stream=codec_name,width,height,nb_read_frames",
                             "-of", "json", movie, capture=True))["streams"]
    if streams != [dict(codec_name="ffv1", width=width, height=height, nb_read_frames=str(count))]:
        raise ValueError(f"wrong FFV1 stream: {streams}")
    return run(tool("ffmpeg"), "-v", "error", "-xerror", "-i", movie, "-fps_mode", "passthrough",
               "-pix_fmt", "rgba", "-f", "rawvideo", "-", capture=True)


def classify(build, package, out, settings, params, actual, legacy):
    # Require exact replay when BOTH old arithmetic choices are restored.
    # Either alone can remove, reveal or hide a difference at a threshold.
    def control(mode):
        path = out / mode
        path.mkdir()
        run(build / "bin/pld-first-3d", package, path, *settings, mode)
        raw = (path / "window-1/graph.rgba").read_bytes()
        check(mode + " window 3 vs 1", (path / "window-3/graph.rgba").read_bytes(), raw, *params)
        return raw

    check("both controls vs legacy", control("both"), legacy, *params)
    old = np.frombuffer(legacy, np.uint8)
    changed = np.frombuffer(actual, np.uint8) != old

    def removed(mode):
        residual = np.frombuffer(control(mode), np.uint8) != old
        print(f"{mode}: removed={np.count_nonzero(changed & ~residual)} "
              f"remaining={np.count_nonzero(changed & residual)} revealed={np.count_nonzero(~changed & residual)}")
        return changed & ~residual

    composite = removed("default-contraction")
    encode = removed("old-encode")
    print(f"changed channels by restoration needed: composite only={np.count_nonzero(composite & ~encode)} "
          f"encode only={np.count_nonzero(encode & ~composite)} either={np.count_nonzero(composite & encode)} "
          f"both={np.count_nonzero(changed & ~composite & ~encode)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executor", choices=("trace", "lavapipe", "hardware"))
    parser.add_argument("output", type=Path, help="new directory for the package, movies and raw frames")
    parser.add_argument("--build", type=Path, default=ROOT / "build/release")
    parser.add_argument("--full-hd", action="store_true", help="12 frames, 1920x1080, eight shutter steps")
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

    # Inside the camera move, not a hold.
    first, count, width, height, steps = (146, 12, 1920, 1080, 8) if args.full_hd else (146, 4, 320, 180, 2)
    params = (first, count, width, height)
    settings = [str(n) for n in (*params, steps)]
    run(args.build / "bin/pld-first-3d", package, out, *settings, args.executor)
    if args.executor == "trace":
        print("Trace: preparation, and the refusal of meshes over the budget; no picture comparison.")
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
    if len({memoryview(reference)[i:i+stride] for i in range(0, len(reference), stride)}) != count:
        raise ValueError("moving Classroom camera produced repeated pictures")
    if args.executor == "hardware":
        legacy = out / "legacy.rgba"
        run(args.build / "bin/pld-source-legacy", package, legacy, *settings)
        old = legacy.read_bytes()
        if reference != old:
            classify(args.build, package, out, settings, params, reference, old)
        check("graph vs legacy", reference, old, *params, classified=True)
    else:
        print("Legacy comparison requires hardware.")


if __name__ == "__main__":
    main()
