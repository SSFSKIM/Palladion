"""Private CPU receiver control: check a closed 600-picture file, no live producer.

export PLD_W_MATH="$TMPDIR/w_math.pldn" PLD_STREAM_ONLY=1 PLD_WINDOW=1
pld_motion_composite_test --gtest_filter=MathPackage.StreamOnly
python3 -I cpp/media/tests/delivery/window_check.py "$TMPDIR/stream.mkv"

The two dense reference digests predate this window. They cover 24 distinct
source frames; parsing and decoding the other frames does not prove parity.
"""
import hashlib
import json
import os
from pathlib import Path
import runpy
import subprocess as sp
import sys

N = 600
BYTES = 1920 * 1080 * 4
EDIT = (1, 2, 2, 59, 60, 61, 62, 599, 540, 539, 0, 1, 120, 121, 14)
SEQUENTIAL_SHA = "48472380c58b13b5f5b047abc99e45f78d940a7a75ce08abbc997e539af79404"
EDIT_SHA = "428a5d0b4270617c5ea64dac0ffab91b45e6acf10b999e58196e02233324f03c"


def require(ok, why):
    if not ok:
        raise ValueError(why)


def check(movie):
    # A decoder can return all 600 frames despite a short index or trailing
    # bytes. Use the 15-frame checker's finite Segment check even under -I.
    canvas = runpy.run_path(str(Path(__file__).resolve().with_name("n1_canvas.py")))
    canvas["check_extent"](movie)
    tools = Path(os.environ["PALLADION_INSTALL"]) / "bin"
    probe = json.loads(sp.check_output([
        tools / "ffprobe", "-v", "error", "-threads", "1", "-of", "json",
        "-show_entries", "packet=pts,dts,stream_index:format=duration:stream="
        "codec_name,width,height,pix_fmt,field_order,color_primaries,color_transfer,"
        "time_base,avg_frame_rate", movie,
    ]))
    packets = probe["packets"]
    require(len(packets) == N, f"expected {N} packets, got {len(packets)}")
    stream, = probe["streams"]
    for key, expected in dict(codec_name="ffv1", width=1920, height=1080,
                              pix_fmt="bgra", field_order="progressive",
                              color_primaries="bt709", color_transfer="iec61966-2-1",
                              time_base="1/1000", avg_frame_rate="60/1").items():
        require(stream.get(key) == expected, f"{key}: {stream.get(key)}")
    require(float(probe["format"]["duration"]) == 10, "wrong duration")
    for i, p in enumerate(packets):
        require(p["stream_index"] == 0 and p["pts"] == p["dts"] == (1000*i+30)//60,
                f"packet {i}: {p}")

    sequence, full = hashlib.sha256(), hashlib.sha256()
    samples = {}
    with sp.Popen([tools / "ffmpeg", "-nostdin", "-v", "error", "-xerror",
                   "-filter_threads", "1", "-threads", "1", "-err_detect", "explode",
                   "-i", movie, "-map", "0:v:0", "-fps_mode", "passthrough",
                   "-pix_fmt", "rgba", "-threads", "1", "-f", "rawvideo", "pipe:1"],
                  stdout=sp.PIPE) as decoder:
        for i in range(N):
            frame = decoder.stdout.read(BYTES)
            require(len(frame) == BYTES, f"short picture {i}")
            full.update(frame)
            if i < 15:
                sequence.update(frame)
            if i in EDIT:
                samples[i] = frame
        require(not decoder.stdout.read(1), "trailing picture data")
        require(decoder.wait() == 0, "decode failed")
    edit = hashlib.sha256()
    for i in EDIT:
        edit.update(samples[i])
    require(sequence.hexdigest() == SEQUENTIAL_SHA, "first fifteen differ")
    require(edit.hexdigest() == EDIT_SHA, "edit reel differs")
    print(f"decoded_rgba={N*BYTES} sha256={full.hexdigest()}")
    print(f"PASS {N} packets and decoded pictures; {len(set(EDIT).union(range(15)))} "
          "distinct pictures matched independent dense references")


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve(strict=True))
