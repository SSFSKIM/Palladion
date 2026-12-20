"""Offline chapter video comparison: independently decode a lossless reference and a verified movie."""
import argparse
from fractions import Fraction
import json
from pathlib import Path
import subprocess

from . import delivery, evidence, paired_clip

require = evidence.require


def _format(path):
    # The digest covers one file. Force its demuxer on both passes so
    # a renamed playlist cannot source pictures from unmeasured files.
    formats = {".nut": "nut", ".mkv": "matroska", ".mov": "mov", ".mp4": "mov"}
    suffix = path.suffix.lower()
    require(suffix in formats and path.is_file(), "expected one self-contained video file")
    return formats[suffix]


def _probe(path, plan):
    fields = "stream=time_base,codec_name:frame=width,height,pix_fmt,pts"
    result = subprocess.run(["ffprobe", "-v", "error", "-threads", "1", "-select_streams", "v",
                             "-show_entries", fields, "-of", "json", "-f", _format(path), path], capture_output=True)
    require(not result.returncode and not result.stderr, "video probe failed")
    data = json.loads(result.stdout)
    stream, = data["streams"]
    tick = Fraction(stream["time_base"])
    frames = data["frames"]
    require(tick > 0 and len(frames) == plan["target_positions"]
            and all(f["pix_fmt"] == "yuv420p" and [f["width"], f["height"]] == plan["target_extent"]
                    for f in frames), "wrong count, extent or pixel format")
    return stream["codec_name"], [f["pts"]*tick for f in frames]


def _decode(path):
    return subprocess.Popen(["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-filter_threads", "1",
                             "-threads", "1", "-hwaccel", "none", "-noautorotate", "-f", _format(path), "-i", path,
                             "-map", "0:v:0", "-fps_mode", "passthrough", "-threads", "1",
                             "-f", "rawvideo", "-pix_fmt", "nv12", "pipe:1"], stdout=subprocess.PIPE)


def _identity(path):
    st = path.stat()
    return st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns


def compare(report, source, movie, out, *, budget):
    plan, checked = report["plan"], report["movie"]
    require(plan["format"] == "palladion.c11.chapter/1" and checked
            and evidence.digest(plan) == report["plan_sha256"] == checked["plan_sha256"]
            and checked["decoded_positions"] == plan["target_positions"], "wrong chapter or unverified movie")
    source, movie = source.resolve(), movie.resolve()
    require(not source.samefile(movie), "need separate reference and candidate")
    before = _identity(source), _identity(movie)
    require(checked["movie_sha256"] == delivery._clip_digest(movie), "different candidate")
    source_digest = delivery._clip_digest(source)
    codec, source_pts = _probe(source, plan)
    require(codec == "ffv1", "expected lossless FFV1 reference")
    movie_codec, movie_pts = _probe(movie, plan)
    rate = Fraction(plan["target_rate"])
    with _decode(source) as a, _decode(movie) as b:
        result = paired_clip.compare_streams(a.stdout, b.stdout, plan["target_extent"],
                                             (rate.numerator, rate.denominator), plan["target_positions"],
                                             source_pts, movie_pts, None, out, budget=budget)
    require(a.returncode == b.returncode == 0, "video decode failed")
    require(before == (_identity(source), _identity(movie)), "file changed during comparison")
    return dict(format="palladion.c11.stream-quality/1", plan_sha256=report["plan_sha256"],
                extent=plan["target_extent"], rate=str(rate), window_bytes=budget,
                reference_ffv1_sha256=source_digest, movie_sha256=checked["movie_sha256"],
                movie_codec=movie_codec, **result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("chapter", type=Path, help="chapter.py output including --movie")
    parser.add_argument("reference", type=Path, help="FFV1 of the same staged YUV planes before compression")
    parser.add_argument("movie", type=Path)
    parser.add_argument("out", type=Path, help="new output directory for K4 reports and summary")
    parser.add_argument("--window-bytes", type=int, default=128 << 20, help="per raw stream")
    args = parser.parse_args()
    try:
        summary = compare(json.loads(args.chapter.read_bytes()), args.reference, args.movie, args.out,
                          budget=args.window_bytes)
        # Window files alone are not evidence of a complete stream.
        pending = args.out/"pending.json"
        pending.write_text(json.dumps(summary, indent=2, allow_nan=False)+"\n")
        pending.rename(args.out/"summary.json")
    except (ValueError, KeyError, TypeError, OSError, ZeroDivisionError) as exc:
        parser.error(str(exc))
    raise SystemExit(0 if summary["all_windows_pass"] else 1)
