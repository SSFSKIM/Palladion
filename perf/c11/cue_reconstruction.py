"""CPU control, not a timing or a reconstruction of the L4's bitstream.

One 1080p30 RGB24 pair from pld-picture-pairs, original then edit, gzip
compressed. Hold the NV12 inputs and closed-GOP schedule fixed across two
software HEVC configurations. Compare decoded samples in presentation order.
"""
import argparse
from fractions import Fraction
import gzip
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np

from . import picture_identity
from .evidence import require

FRAMES = 331
PIXELS = 1920*1080
RGB = {"first": "c50a6818113793b556c3b72085ab583201ee04b7198891dc3262cbe33ee7abd9",
       "edit": "7b841178cdd74a0b1388728e438fa1258ee5fdb321dcf36bf802a0a7567dc7a5"}
PARAMS = "pools=none:frame-threads=1:wpp=0:keyint=60:min-keyint=60:scenecut=0:open-gop=0:bframes=3"
FFMPEG = ["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-threads", "1", "-filter_threads", "1"]
RAW = ["-video_size", "1920x1080", "-framerate", "30", "-f", "rawvideo", "-pixel_format"]


def vcl_type(packet):
    """Our MP4 sample: four-byte lengths and exactly one slice per picture."""
    at = 0
    slices = []
    while at < len(packet):
        n = int.from_bytes(packet[at:at+4], "big")
        at += 4
        require(n >= 3 and at+n <= len(packet), "invalid HEVC sample length")
        kind = (packet[at] >> 1) & 63
        if kind < 32:
            slices.append(kind)
        at += n
    kind, = slices
    return kind


def types(movie):
    report = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
        "stream=time_base,width,height,codec_name:frame=pts,pkt_pos,pkt_size", "-of", "json", movie]))
    stream, = report["streams"]
    require((stream["width"], stream["height"], stream["codec_name"]) == (1920, 1080, "hevc"),
            "wrong encoded stream")
    timeline = []
    with movie.open("rb") as f:
        for i, frame in zip(range(FRAMES), report["frames"], strict=True):
            require(frame["pts"] * Fraction(stream["time_base"]) == Fraction(i, 30), "bad presentation clock")
            f.seek(int(frame["pkt_pos"]))
            data = f.read(int(frame["pkt_size"]))
            require(len(data) == int(frame["pkt_size"]), "short coded picture")
            timeline.append(vcl_type(data))
    require([i for i, k in enumerate(timeline) if k in (19, 20)] == list(range(0, FRAMES, 60)),
            "unexpected IDR schedule")
    return timeline


def hashes(path):
    with path.open("rb") as f:
        for _ in range(FRAMES):
            frame = f.read(PIXELS*3//2)
            require(len(frame) == PIXELS*3//2, "short NV12")
            yield hashlib.sha256(frame).hexdigest()
        require(not f.read(1), "trailing NV12")


def sample_delta(a, b):
    delta = np.abs(np.frombuffer(a, np.uint8).astype(np.int32) - np.frombuffer(b, np.uint8))
    return dict(changed=int(np.count_nonzero(delta)), peak=int(delta.max()),
                squared=int((delta*delta).sum(dtype=np.int64)))


def encode(source, mode, movie, decoded):
    subprocess.run([*FFMPEG, *RAW, "nv12", "-i", source, "-pix_fmt", "yuv420p", "-c:v", "libx265",
                    "-preset", "medium", "-"+mode, "23", "-forced-idr", "1",
                    "-force_key_frames", "expr:gte(n,n_forced*60)", "-x265-params", PARAMS,
                    "-threads", "1", movie], check=True)
    kinds = types(movie)
    subprocess.run([*FFMPEG, "-hwaccel", "none", "-i", movie, "-fps_mode", "passthrough",
                    "-threads", "1", "-f", "rawvideo", "-pix_fmt", "nv12", decoded], check=True)
    pictures = [list(p) for p in zip(hashes(source), hashes(decoded), strict=True)]
    return dict(pictures=pictures, vcl_types=kinds, bytes=movie.stat().st_size,
                movie_sha256=hashlib.sha256(movie.read_bytes()).hexdigest())


def run(path):
    result = dict(rgb24=RGB, params=PARAMS, trials={mode: {} for mode in ("crf", "qp")})
    with gzip.open(path, "rb") as stream, tempfile.TemporaryDirectory() as work:
        for phase, expected in RGB.items():
            with tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                src = root/"source.nv12"
                sha = hashlib.sha256()
                with subprocess.Popen([*FFMPEG, *RAW, "rgb24", "-i", "-",
                                       "-vf", "scale=out_color_matrix=bt709:out_range=tv:flags=area+accurate_rnd+bitexact",
                                       "-threads", "1", "-f", "rawvideo", "-pix_fmt", "nv12", src],
                                      stdin=subprocess.PIPE) as proc:
                    with proc.stdin:
                        for _ in range(FRAMES):
                            frame = stream.read(PIXELS*3)
                            require(len(frame) == PIXELS*3, "short RGB stream")
                            sha.update(frame)
                            proc.stdin.write(frame)
                    require(proc.wait() == 0 and sha.hexdigest() == expected, "different source or failed conversion")
                for mode, trial in result["trials"].items():
                    first = Path(work)/(mode+".nv12")
                    decoded = first if phase == "first" else root/(mode+".nv12")
                    trial[phase] = encode(src, mode, root/(mode+".mp4"), decoded)
                    if phase == "edit":
                        with first.open("rb") as a, decoded.open("rb") as b:
                            size = PIXELS*3//2
                            trial["differences"] = [sample_delta(a.read(size), b.read(size)) for _ in range(FRAMES)]
        require(not stream.read(1), "trailing RGB")
    for trial in result["trials"].values():
        trial["changes"] = picture_identity.changes(trial["first"]["pictures"], trial["edit"]["pictures"])
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rgb", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = run(args.rgb)
    with args.output.open("xb") as f:
        f.write(gzip.compress(json.dumps(data, separators=(",", ":")).encode(), mtime=0))
    print(json.dumps({m: t["changes"] for m, t in data["trials"].items()}))
