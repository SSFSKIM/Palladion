"""Private FFV1 seek test. Takes the lavapipe/ artifact directory, not a project cache."""
from pathlib import Path
from subprocess import PIPE, Popen, run
import argparse
import hashlib
import os
import tempfile


FFMPEG = Path(os.environ["PALLADION_INSTALL"]) / "bin/ffmpeg"
INPUT = [FFMPEG, "-nostdin", "-v", "error", "-xerror", "-filter_threads", "1", "-threads", "1"]
CUT = 6


def output(fmt):
    return ["-map", "0:v:0", "-fps_mode", "passthrough", "-threads", "1", "-pix_fmt", fmt]


def reference(root, fmt):
    # Only the verifier reads the complete, already independently checked seed.
    cmd = [*INPUT, "-i", root/"seed.mkv", *output(fmt), "-f", "framehash", "-hash", "sha256", "pipe:1"]
    out = run(cmd, check=True, stdout=PIPE, text=True).stdout
    return [line.split(",")[-1].strip() for line in out.splitlines() if not line.startswith("#")]


def selected(root, fmt, parts, frame_bytes):
    if not parts:
        return [], 0
    # Each segment starts with an independent FFV1 keyframe. Rebase the
    # private decoder clock, not the delivery clock. The caller keeps the
    # requested order and indexes original positions, never rebased PTS.
    with tempfile.NamedTemporaryFile("w", dir=root, suffix=".ffconcat") as manifest:
        print("ffconcat version 1.0", file=manifest)
        for j in parts:
            if j not in range(3):
                raise ValueError("not a part of this seed")
            print(f"file seed-0/{j}.mkv", file=manifest)
        manifest.flush()
        count = CUT * len(parts)
        cmd = [*INPUT, "-f", "concat", "-safe", "1", "-i", manifest.name, *output(fmt),
               "-frames:v", str(count+1), "-f", "rawvideo", "pipe:1"]
        digest = []
        frame = bytearray(frame_bytes)
        # No second raw picture is queued by the reader. stdout is a
        # blocking binary pipe; the hash stands in for patch and staging.
        with Popen(cmd, stdout=PIPE) as proc:
            for i in range(count):
                if proc.stdout.readinto(frame) != len(frame):
                    raise ValueError(f"short decode at frame {i}")
                digest.append(hashlib.sha256(frame).hexdigest())
            if proc.stdout.read(1):
                raise ValueError("extra decoded picture")
        if proc.returncode:
            raise ValueError(f"decode exited with {proc.returncode}")
    return digest, 1


def check(root, fmt):
    whole = reference(root, fmt)
    if len(whole) != 3*CUT or whole[:CUT] == whole[2*CUT:]:
        raise ValueError("need a three-part seed with distinguishable first and last parts")
    frame_bytes = 1920*1080*(8 if fmt == "rgba" else 3)//2
    for parts in [(0, 2), (2, 0, 2), (1,), ()]:
        expected = [whole[CUT*j+i] for j in parts for i in range(CUT)]
        # The decoder must work without access to the middle part for
        # the gapped requests. No copy of that part in this directory.
        with tempfile.TemporaryDirectory(dir=root) as tmp:
            subset = Path(tmp)
            (subset/"seed-0").mkdir()
            for j in set(parts):
                name = f"seed-0/{j}.mkv"
                os.link(root/name, subset/name)
            got, starts = selected(subset, fmt, parts, frame_bytes)
        if got != expected or starts != int(bool(parts)):
            raise ValueError(f"{parts}: got {len(got)} frames, wanted {len(expected)} in order")
        print(fmt, parts, "frames", len(got), "decoder processes", starts)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("format", choices=("rgba","nv12"))
    ap.add_argument("directory", type=Path)
    args = ap.parse_args()
    check(args.directory.resolve(strict=True), args.format)
