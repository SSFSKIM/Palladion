"""CPU postprocessing for the two Transform gate scenes (PyAV release env).

The GPU run is just `python3 <scene>.py --encode --sink readback --size
1920x1080 --preset preview --no-cache --out <dir>` in a private daemon
runtime. Copy the FFV1 MKVs back for this comparison. Encode the reference
once from the pinned release's RGB record; the owner MP4 is already x264.

    python -I video.py display chain.jsonl display-reference.mp4
    python -I video.py display display.mkv display.mp4 --compare chain.jsonl
    python -I video.py elastic elastic.mkv elastic.mp4 --compare owner.mp4

Compare before encoding to keep an encoder from smoothing away differences.
For each frame, count pixels outside the other image's one-pixel colour
range by more than 48 codes in any channel, in either direction. This
includes static differences that a time-local threshold would miss. Report
the frame and bounds for inspection; this does not prove geometric equality.
"""

import argparse
import base64
from fractions import Fraction
import json
from pathlib import Path
import zlib

import av
import numpy as np

FPS = 30
WIDTH, HEIGHT = 1920, 1080
COUNT = {"display": 120, "elastic": 1274}


def frames(path, count):
    if path.suffix == ".jsonl":
        with path.open() as source:
            for k in range(count):
                entry = json.loads(next(source))
                if entry["frame"] != k:
                    raise ValueError(f"out of sequence at {k}")
                raw = zlib.decompress(base64.b64decode(entry["rgb"]))
                yield np.frombuffer(raw, np.uint8).reshape(HEIGHT, WIDTH, 3)
            summary = json.loads(next(source))
            if (summary["manim"], summary["frames"], summary["fps"], summary["width"], summary["height"]) != (
                    "0.20.1", count, FPS, WIDTH, HEIGHT) or source.read().strip():
                raise ValueError("wrong release, dimensions, frame count or rate")
        return
    with av.open(str(path)) as source:
        stream = source.streams.video[0]
        stream.thread_count = 2
        n = 0
        for frame in source.decode(stream):
            if (frame.width, frame.height) != (WIDTH, HEIGHT) or abs(frame.time - n / FPS) > 0.001:
                raise ValueError(f"expected 1080p at frame {n}, got {frame.width}x{frame.height} at {frame.time}")
            n += 1
            yield frame.to_ndarray(format="rgb24")
        if n != count:
            raise ValueError(f"{path.name}: {n} frames instead of {count}")


def outside(a, b):
    # Only undecided pixels need a neighbourhood search. Permit partial
    # coverage along a stroke, but not a missing or differently coloured one.
    diff = np.abs(a.astype(np.int16) - b)
    y, x, c = np.nonzero(diff > 48)
    suspect = np.zeros(a.shape[:2], dtype=bool)
    for source, target in ((a, b), (b, a)):
        lo = hi = target[y, x, c]
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            sample = target[(y + dy).clip(0, a.shape[0] - 1), (x + dx).clip(0, a.shape[1] - 1), c]
            lo, hi = np.minimum(lo, sample), np.maximum(hi, sample)
        values = source[y, x, c].astype(np.int16)
        bad = (lo - values > 48) | (values - hi > 48)
        suspect[y[bad], x[bad]] = True
    y, x = np.nonzero(suspect)
    return {"pixels": len(x), "box": [int(x.min()), int(y.min()), int(x.max()), int(y.max())] if len(x) else None}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("scene", choices=COUNT)
    ap.add_argument("source", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--compare", type=Path)
    args = ap.parse_args()
    count = COUNT[args.scene]
    if args.output.resolve() in {p.resolve() for p in (args.source, args.compare) if p}:
        ap.error("output cannot replace an input")
    rows = []
    reference = frames(args.compare, count) if args.compare else [None] * count
    with av.open(str(args.output), "w") as container:
        video = container.add_stream("libx264", rate=FPS)
        video.width, video.height, video.pix_fmt = WIDTH, HEIGHT, "yuv420p"
        video.thread_count = 6
        video.options = {"crf": "23", "preset": "medium", "x264-params": "sliced-threads=1:slices=6"}
        for k, (rgb, want) in enumerate(zip(frames(args.source, count), reference, strict=True)):
            if want is not None:
                rows.append({"frame": k, **outside(rgb, want)})
            frame = av.VideoFrame.from_ndarray(rgb, format="rgb24")
            frame.pts, frame.time_base = k, Fraction(1, FPS)
            for packet in video.encode(frame):
                container.mux(packet)
        for packet in video.encode():
            container.mux(packet)
    print(f"{args.scene}: {count} frames at {FPS} fps; PyAV {av.__version__}, libavcodec {av.library_versions['libavcodec']}")
    if rows:
        args.output.with_suffix(".diff.json").write_text(json.dumps(rows) + "\n")
        changed = [r for r in rows if r["pixels"]]
        print(f"{len(changed)} frames to inspect; worst: {max(rows, key=lambda r: r['pixels'])}")


if __name__ == "__main__":
    main()
