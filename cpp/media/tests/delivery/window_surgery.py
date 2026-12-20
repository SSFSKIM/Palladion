"""Private CPU W-math retime, 5b4d7ae95. Pinned FFmpeg, Python 3.10+.

Run StreamOnly twice in a new c12-advisor-stream.* TMPDIR: first the
600-picture PLD_WINDOW then PLD_REPAIR alone (both PLD_STREAM_ONLY).
python3 -I window_surgery.py assemble "$TMPDIR"
Only after close: UnprunedWindow with PLD_WINDOW and PLD_FRESH_RETIME.
python3 -I window_surgery.py verify "$TMPDIR" [stream.log repair.log fresh.log]

No external approval or cache. Hold 58 for six more destinations, then
advance by two through 70. Select whole existing eight-instant exposures.
"""
from fractions import Fraction
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import runpy
import subprocess as sp
import sys

BIN = Path(os.environ["PALLADION_INSTALL"]) / "bin"
PICTURE = 1920 * 1080 * 4
LENGTHS = {"stream": 600, "repair": 24, "cut-000": 48, "cut-001": 24,
           "cut-002": 528, "joined": 600}
# bb4049f03:2026-12-20-lane-delivery.counts and 7c0d60ebd:window_check.py.
ORIGINAL = "effb781a37399c2873427dead5c3fd82292da203aecd9be3486d0f0ece6ea7a7"
SEQUENTIAL = "48472380c58b13b5f5b047abc99e45f78d940a7a75ce08abbc997e539af79404"
EDIT = (1, 2, 2, 59, 60, 61, 62, 599, 540, 539, 0, 1, 120, 121, 14)
EDIT_SHA = "428a5d0b4270617c5ea64dac0ffab91b45e6acf10b999e58196e02233324f03c"


def need(ok, why):
    if not ok:
        raise ValueError(why)


def record(root, names):
    # Closed artifacts only. The seal catches accidental replacement
    # between phases, not a malicious writer with access to this directory.
    result = {}
    for name in names:
        path = root / (name + ".mkv")
        need(path.is_file() and not path.is_symlink() and path.stat().st_nlink == 1, name)
        digest = sha256()
        with path.open("rb") as src:
            for chunk in iter(lambda: src.read(1 << 20), b""):
                digest.update(chunk)
        result[name] = [path.stat().st_size, digest.hexdigest()]
    return result


def copy(inputs, outputs):
    # Restore the linked writer's packet duration (round(1000/60)).
    # The Matroska demuxer can truncate default duration to 16 ms;
    # carrying that through would end at 9.999 rather than 10.000 s.
    sp.run([BIN / "ffmpeg", "-nostdin", "-n", "-v", "error", "-xerror",
            "-threads", "1", *inputs, "-map", "0:v:0", "-c:v", "copy",
            "-bsf:v", "setts=duration=17", *outputs], check=True)


def assemble(root):
    # Fixed cuts only; no frame oracle, log parser, decode or fresh encode
    # in this phase. The reset hypothesis can fail later in verification.
    receipt = root / "closed.json"
    manifest = root / "cuts.txt"
    fresh = root / "fresh.mkv"
    need(not any(os.path.lexists(p) for p in (fresh, manifest, receipt, root / "joined.mkv"))
         and not any(root.glob("cut-*.mkv")), "need a new run; fresh must come later")
    inputs = record(root, ("stream", "repair"))
    copy(["-i", root / "stream.mkv"],
         ["-f", "segment", "-segment_frames", "48,72", "-reset_timestamps", "1",
          root / "cut-%03d.mkv"])
    with manifest.open("x") as f:
        f.write("file cut-000.mkv\nduration 0.800\nfile repair.mkv\nduration 0.400\nfile cut-002.mkv\n")
    copy(["-f", "concat", "-safe", "1", "-i", manifest],
         ["-f", "matroska", root / "joined.mkv"])
    closed = record(root, LENGTHS)
    need(all(closed[k] == v for k, v in inputs.items()), "assembly inputs changed")
    need(not os.path.lexists(fresh), "fresh before close")
    with receipt.open("x") as f:
        json.dump(closed, f, sort_keys=True)
    print("CLOSED before fresh, joined bytes and file sha256:", *closed["joined"])


def inspect(path, n):
    probe = sp.run([BIN / "ffprobe", "-v", "error", "-threads", "1", "-show_packets",
                    "-show_streams", "-show_format", "-show_data_hash", "sha256",
                    "-of", "json", path], capture_output=True, check=True)
    need(not probe.stderr, (path.name, probe.stderr[:400]))
    report = json.loads(probe.stdout)
    stream, = report["streams"]
    expected = dict(codec_type="video", codec_name="ffv1", width=1920, height=1080,
                    pix_fmt="bgra", field_order="progressive", color_range="pc",
                    color_primaries="bt709", color_transfer="iec61966-2-1",
                    time_base="1/1000", avg_frame_rate="60/1")
    for k, value in expected.items():
        need(stream.get(k) == value, (path.name, k, stream.get(k), value))
    need(stream.get("color_space") in ("gbr", "rgb") and stream["extradata_size"] > 0,
         (path.name, "matrix/config", stream))
    config = {k: stream.get(k) for k in ("sample_aspect_ratio", "display_aspect_ratio",
              "chroma_location", "color_space", "extradata_size", "extradata_hash")}
    need(config["extradata_hash"], "absent CodecPrivate hash")
    end = Fraction(report["format"]["duration"])
    need(end == Fraction(n, 60), (path.name, "end", end, n))
    packets = report["packets"]
    need(len(packets) == n, (path.name, "count", len(packets), n))
    result = []
    for i, p in enumerate(packets):
        flags = p["flags"]
        need(p["stream_index"] == 0 and p["pts"] == p["dts"] == (i*1000+30)//60
             and p["duration"] in (16, 17) and flags.strip("_") == ("K" if i%12 == 0 else "")
             and not p.get("side_data_list") and int(p["size"]) > 0 and p["data_hash"],
             (path.name, "packet", i, p))
        # Clock above is local; compare all remaining fields across cuts.
        result.append((p["data_hash"], int(p["size"]), flags, p["duration"]))
    print(path.name, "packets", n, "payload_B", payload(result), "closed_B", path.stat().st_size)
    return config, result


def payload(packets):
    return sum(row[1] for row in packets)


def decode(path, n):
    # A distinct decoder per stretch; do not inherit a prior FFV1 state.
    original = path.stem == "stream"
    full, first, samples, frames = sha256(), sha256(), {}, []
    with sp.Popen([BIN / "ffmpeg", "-nostdin", "-v", "error", "-xerror",
                   "-filter_threads", "1", "-threads", "1", "-err_detect", "explode+crccheck",
                   "-i", path, "-map", "0:v:0", "-fps_mode", "passthrough",
                   "-pix_fmt", "rgba", "-threads", "1", "-f", "rawvideo", "pipe:1"],
                  stdout=sp.PIPE) as proc:
        for i in range(n):
            frame = proc.stdout.read(PICTURE)
            need(len(frame) == PICTURE, (path.name, "short decode", i))
            frames.append(sha256(frame).digest())
            full.update(frame)
            if original and i < 15:
                first.update(frame)
            if original and i in EDIT:
                samples[i] = frame
        need(not proc.stdout.read(1) and proc.wait() == 0, (path.name, "overrun or failed decode"))
    if original:
        edit = sha256()
        for i in EDIT:
            edit.update(samples[i])
        need((full.hexdigest(), first.hexdigest(), edit.hexdigest()) ==
             (ORIGINAL, SEQUENTIAL, EDIT_SHA), "untreated source changed")
    print(path.name, "decoded", n, "rgba_sha256", full.hexdigest())
    return frames


def remap(rows):
    return rows[:59] + rows[58:59]*6 + rows[60:70:2] + rows[70:]


def submissions(logs):
    for path, count in zip(logs, (600, 24, 600), strict=True):
        log = Path(path).read_text()
        positions = re.findall(r"^position=(\d+) pages=\d+$", log, re.M)
        need(list(map(int, positions)) == list(range(count)), (path, "submissions"))
        need(re.findall(r"\bcodec_in=(\d+)", log) == [str(count * PICTURE)], (path, "codec input"))
        if count == 24:
            rows = re.findall(r"^repair local=(\d+) dst=(\d+) source=(\d+)$", log, re.M)
            need([tuple(map(int, row)) for row in rows] ==
                 [(i, i+48, v) for i, v in enumerate(remap(list(range(600)))[48:72])], "wrong source")
    print("Writer logs: 600 original, 24 repair, 600 verification submissions; local/dst/source PASS")


def differences(a, b):
    return [i for i, (x, y) in enumerate(zip(a, b, strict=True)) if x != y]


def compare(name, actual, expected, stale=False):
    changed = differences(actual, expected)
    if stale:
        need(changed, (name, "stale order accepted"))
        print("REFUSED exact untreated", name, "at", changed)
    else:
        need(not changed, (name, "first differing positions", changed[:12]))
    return changed


def verify(root, logs):
    closed = json.loads((root / "closed.json").read_text())
    need(record(root, LENGTHS) == closed, "changed after close")
    if logs:
        submissions(logs)
    else:
        print("No writer logs: packet counts only; check successful gtest and codec_in separately")
    extent = runpy.run_path(str(Path(__file__).resolve().with_name("n1_canvas.py")))["check_extent"]
    packets, images = {}, {}
    counts = dict(LENGTHS, fresh=600)
    for name, n in counts.items():
        path = root / (name + ".mkv")
        need(path.is_file() and not path.is_symlink() and path.stat().st_nlink == 1, name)
        extent(path)
        config, packets[name] = inspect(path, n)
        if name == "stream":
            baseline = config
        need(config == baseline, (name, "different configuration", config, baseline))
    original, repair = packets["stream"], packets["repair"]
    split = packets["cut-000"] + packets["cut-001"] + packets["cut-002"]
    compare("split", split, original)
    compare("join", packets["joined"], original[:48] + repair + original[72:])

    # The discarded middle is also decoded to prove a well-formed but stale
    # replacement. Neither negative is fabricated or rejected on metadata.
    for name, n in counts.items():
        images[name] = decode(root / (name + ".mkv"), n)
    old = images["stream"]
    expected = remap(old)
    compare("fresh vs previously committed exposures", images["fresh"], expected)
    compare("head", images["cut-000"], old[:48])
    compare("untreated middle", images["cut-001"], old[48:72])
    compare("tail", images["cut-002"], old[72:])
    compare("isolated repair", images["repair"], expected[48:72])
    compare("middle pixels (local)", images["cut-001"], expected[48:72], stale=True)
    changed = compare("movie pixels", old, images["fresh"], stale=True)
    need({i//12 for i in changed} == {4, 5}, ("wrong dirty histories", changed))
    compare("joined pixels", images["joined"], images["fresh"])
    compare("packet order", original, packets["fresh"], stale=True)
    compare("joined packets", packets["joined"], packets["fresh"])
    reused = original[:48] + original[72:]
    print("REMUX split", len(split), "payload_B", payload(split), "including discarded", 24,
          "then join", len(packets["joined"]), "retained", len(reused), "payload_B", payload(reused),
          "replacement", len(repair), "payload_B", payload(repair))
    print("VERIFY probed packets", sum(counts.values()), "decoded pictures", sum(map(len, images.values())),
          "decoded_RGBA_B", sum(map(len, images.values())) * PICTURE)
    print("PASS W-math FFV1 600: G12, isolated stretches, exact clock, profile, ordered packets and RGBA")


if __name__ == "__main__":
    if len(sys.argv) < 3 or sys.argv[1] not in ("assemble", "verify"):
        raise SystemExit(__doc__)
    root = Path(sys.argv[2]).resolve(strict=True)
    need(root.is_dir() and root.name.startswith("c12-advisor-stream."), "private run directory")
    if sys.argv[1] == "assemble":
        need(len(sys.argv) == 3, "assembly takes only the run directory")
        assemble(root)
    else:
        verify(root, sys.argv[3:])
