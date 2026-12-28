"""Optional validation-only check of the actual HEVC against a lossless replay of the same package, as NV12."""
from fractions import Fraction
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

import numpy as np

if __package__:
    from . import delivery, evidence, executor, quality, suite
else:
    import delivery
    import evidence
    import executor
    import quality
    import suite

sys.path.insert(0, str(suite.ROOT/"examples"/"tools"))
from encode_check import rgba_frames, yuv420  # noqa: E402

require = evidence.require


def match_source(source, video, delivered):
    """`source`, `delivered`: the two videos' own lists. The held positions: those with the picture before them."""
    frames = source["frames"]
    keys = [f["render_key"] for f in frames]
    require(source["format"] == "palladion.encode/0" and source["sink"] == "readback"
            and [source["width"], source["height"]] == video["extent"]
            and Fraction(source["rate"]) == Fraction(*video["rate"])
            and all(source[k] == video[k] for k in ("preset_key", "render_epoch"))
            and len(frames) == video["committed"]
            and all(f["frame"] == i and f["source"] in ("rendered", "reused") for i, f in enumerate(frames))
            and keys == [f["render_key"] for f in delivered["frames"]]
            and evidence.digest(keys) == video["keys_sha256"],
            "the replay does not match the delivered timeline")
    # Not by `source`: a chunk's first frame is drawn, inside a hold too.
    return [i for i in range(1, len(keys)) if keys[i] == keys[i-1]]


def convert(movie, extent, out):
    w, h = extent
    with out.open("wb") as f:
        for frame in rgba_frames(movie, w, h):
            require(len(frame) == w*h*4, "short replay")
            f.write(yuv420(np.frombuffer(frame, np.uint8).reshape(h, w, 4)))


def compare(source, decoded, extent, rate, pts, reused, out, *, budget=128 << 20):
    """The raw replay has the authored clock. Check both lengths before launching K4."""
    n = len(pts)
    require(source.stat().st_size == decoded.stat().st_size == n*extent[0]*extent[1]*3//2,
            "incomplete NV12 stream")
    with source.open("rb") as a, decoded.open("rb") as b:
        return compare_streams(a, b, extent, rate, n, (i/Fraction(*rate) for i in range(n)), pts,
                               reused, out, budget=budget, scratch=source.parent)


def _read_frame(stream, stride):
    """A blocking pipe may return less than requested, even before EOF."""
    frame = stream.read(stride)
    require(frame, "short NV12 stream")
    if len(frame) == stride:
        return frame
    data = bytearray(frame)
    while len(data) < stride:
        part = stream.read(stride-len(data))
        require(part, "short NV12 stream")
        data.extend(part)
    return data


def compare_streams(source, decoded, extent, rate, n, source_pts, decoded_pts, reused, out,
                    *, budget=128 << 20, scratch=None):
    """Compare forward-only tightly packed NV12 streams. Budget is raw bytes per K4 input.

    Read both exact PTS sequences (seconds) before pixels. The caller owns the readers
    and must check both producers' exit status before accepting the result.
    Each producer must progress independently: a single writer that blocks on
    the decoded pipe before finishing a source picture can deadlock this loop.
    """
    w, h = extent
    require(all(evidence._positive(v) and v % 2 == 0 for v in extent)
            and evidence._positive(n) and evidence._positive(budget)
            and len(rate) == 2 and all(map(evidence._positive, rate)), "bad NV12 grid or budget")
    stride = w*h*3//2
    capacity = budget//stride
    require(capacity >= 2, "window too small")
    clock = Fraction(*rate)
    for i, left, right in zip(range(n), source_pts, decoded_pts, strict=True):
        require(left == right == i/clock, f"presentation times differ at {i}")
    out.mkdir()
    frames, windows = [], []
    digests = [hashlib.sha256(), hashlib.sha256()]
    pictures = []
    previous = [b"", b""]
    with tempfile.TemporaryDirectory(dir=scratch) as tmp:
        a, b, ta, tb = [Path(tmp)/name for name in ("a", "b", "a.pts", "b.pts")]
        while len(frames) < n:
            start = max(0, len(frames)-1)
            end = min(start+capacity, n)
            # The shared picture must be identical in both windows, but only
            # contributes once to the full-stream digest and the global metrics.
            with a.open("wb") as first, b.open("wb") as second:
                first.write(previous[0])
                second.write(previous[1])
                for _ in range(len(frames), end):
                    for j, (stream, dest) in enumerate(((source, first), (decoded, second))):
                        previous[j] = _read_frame(stream, stride)
                        digests[j].update(previous[j])
                        dest.write(previous[j])
                    pictures.append([hashlib.sha256(raw).hexdigest() for raw in previous])
            times = (i/clock for i in range(start, end))
            stamps = "".join(f"{t.numerator}/{t.denominator}\n" for t in times)
            ta.write_text(stamps)
            tb.write_text(stamps)
            path = out/f"{start}.json"
            proc = subprocess.run([suite.BIN/"pld-compare", "yuv", a, b, "--size", f"{w}x{h}",
                                   "--pix-fmt", "nv12", "--timestamps", ta, tb, "--profile", "decode-scene",
                                   "--quality-detail", "--json", path], stdout=subprocess.DEVNULL)
            require(proc.returncode in (0, 1), "comparison failed")
            report = json.loads(path.read_text())
            reduced = quality.reduce_clip(report)
            require(reduced["positions"] == end-start and reduced["temporal"] is not None
                    and reduced["k4_pass"] is (proc.returncode == 0), "missing or inconsistent K4 detail")
            windows.append(dict(start=start, end=end, sha256=delivery._clip_digest(path),
                                passed=reduced["k4_pass"]))
            frames.extend(report["frames"][1 if frames else 0:])
        require(source.read(1) == decoded.read(1) == b"", "trailing NV12 data")
    # This is not a new whole-file K4 verdict. Preserve the actual verdicts above.
    minimum = min((v for f in frames for v in f["plane_psnr_db"] if v is not None), default=None)
    merged = dict(tool="pld-compare", mode="yuv", frames=frames, source_frames=n, decoded_frames=n,
                  source_timestamps=n, decoded_timestamps=n, timestamps_equal=True,
                  min_plane_psnr_db=minimum, bit_exact=minimum is None)
    return dict(source_sha256=digests[0].hexdigest(), decoded_nv12_sha256=digests[1].hexdigest(),
                pictures=pictures, metrics=quality.reduce_clip(merged, reused), windows=windows,
                all_windows_pass=all(p["passed"] for p in windows))


def decode(clip, video, decoded):
    require(delivery._clip_digest(clip) == video["review_clip_sha256"], "changed HEVC file")
    data = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v", "-show_entries",
        "stream=time_base,codec_name:frame=width,height,pts,pix_fmt", "-of", "json", clip]))
    stream, = data["streams"]
    frames = data["frames"]
    require(stream["codec_name"] == "hevc" and len(frames) == video["committed"]
            and all(f["pix_fmt"] == "yuv420p" and [f["width"], f["height"]] == video["extent"]
                    for f in frames), "expected the verified 8-bit 4:2:0 video")
    subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-threads", "1", "-i", clip,
                    "-map", "0:v:0", "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "nv12",
                    decoded], check=True)
    return [f["pts"]*Fraction(stream["time_base"]) for f in frames]


def capture(folder, rows, out):
    row, = (r for r in rows if r["arm"] == "redraw")
    require(row["validation"] is True, "quality requires validation")
    env = executor.launch(os.environ, row["host"], row["hold"], validate=True)
    pin = executor.pin(suite.ROOT)
    require(all(row[k] == pin[k] for k in pin), "wrong capture binary")
    result = {k: row[k] for k in ("host", "driver", "device", "validation_level", "commit", "binary",
                                  "boot", "hold", "plan_sha256", "parity_ref", "index")}
    for phase, video in zip(("first", "edit"), row["files"], strict=True):
        (folder/"checking.json").write_text(json.dumps(dict(index=row["index"], phase="quality-"+phase)))
        src = folder/str(row["index"])/phase
        w, h = video["extent"]
        package = src/"scene.pldn"
        verified = json.loads(subprocess.check_output([suite.IR, "verify", package]))
        require(verified["package_hash"] == video["package_hash"], "wrong source package")
        # The gate reaps its own tree even after SIGKILL. Keep the prefix
        # short enough for the private daemon's Unix-domain socket.
        with tempfile.TemporaryDirectory(prefix="q", dir=env["PALLADION_RUNTIME_DIR"]) as tmp:
            root = Path(tmp)
            # Two NV12 files, and a lossless video that noise keeps as large as its pixels.
            require(shutil.disk_usage(root).free > 7*w*h*video["committed"] + 5*2**30, "quality scratch space")
            lossless, raw, decoded = root/"source.mkv", root/"source.nv12", root/"decoded.nv12"
            rt = root/"rt"
            rt.mkdir(mode=0o700)
            private = dict(env, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(root/"cache"),
                           PALLADION_DAEMON=str(suite.BIN/"palladiond"), PALLADION_DAEMON_IDLE_EXIT="0")
            cli = suite.BIN/"palladion"
            executor.marker(row["host"])
            proc = None
            try:
                proc = subprocess.run([cli, "master", package, "--sink", "readback", "--no-cache",
                                       "--size", f"{w}x{h}", "--preset", video["preset"], "--out", lossless],
                                      env=private, capture_output=True, text=True)
            finally:
                try:
                    executor.stop_private(cli, private)
                finally:
                    logs = [p.read_text(errors="replace") for p in rt.glob("palladiond-*.sock.log")]
                    text = "\n".join(logs + ([proc.stderr] if proc else []))
                    if re.search(r"MTL4CommandQueueErrorDomain[^\n]*?(?:Code=|error )1\b", text):
                        (folder/"quality-timeout").touch()
                        raise RuntimeError("metal-timeout-341 during source replay")
            proc.check_returncode()
            log, = logs
            identity = delivery.device(log)
            require(all(v == row[k] for k, v in identity.items()), "different replay device or validation")
            executor.marker(row["host"])
            reused = match_source(json.loads((root/"source.mkv.json").read_text()), video,
                                  json.loads((src/"scene.mp4.json").read_text()))
            convert(lossless, video["extent"], raw)
            pts = decode(src/"scene.mp4", video, decoded)
            measurements = compare(raw, decoded, video["extent"], video["rate"], pts, reused, out/phase)
            result[phase] = dict(clip=video, **measurements)
    require(pin == executor.pin(suite.ROOT), "binary changed during quality capture")
    (out/"pair.json").write_text(json.dumps(result, indent=2)+"\n")
