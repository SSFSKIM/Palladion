"""Evidence from the current scene runner. Decode outside the timed interval.

Completeness is not parity. A caller must still supply the separate picture/ID
comparison against the reference for the same package, device and preset.
"""
from collections import Counter
from fractions import Fraction
import json
import re
import subprocess


def device(log):
    found = re.findall(r"^palladiond: device: backend=(metal|vulkan) adapter=(.+?) driver=(.+?) validation=(on|api|api\+shader|shader|off)$",
                       log, flags=re.MULTILINE)
    if len(found) != 1:
        raise ValueError("need one actual device record per private daemon")
    backend, adapter, driver, validation = found[0]
    return dict(device=f"{backend} {adapter}", driver=driver, validation=validation != "off", validation_level=validation)


def _decoded(path, size, rate, count):
    proc = subprocess.run(["ffprobe", "-v", "error", "-threads", "1", "-select_streams", "v",
                           "-show_entries", "stream=time_base,width,height,codec_name:frame=pts,width,height",
                           "-of", "json", str(path.resolve())], capture_output=True)
    if proc.returncode or proc.stderr:
        raise ValueError("video decode failed")
    decoded = json.loads(proc.stdout)
    stream, = decoded["streams"]
    frames = decoded["frames"]
    if len(frames) != count:
        raise ValueError("wrong decoded frame count")
    tick = Fraction(stream["time_base"])
    if tick <= 0:
        raise ValueError("invalid clock")
    prev = -1
    for i, frame in enumerate(frames):
        if [frame["width"], frame["height"]] != size:
            raise ValueError("wrong decoded extent")
        pts = frame["pts"]
        # MKV can quantize a 60 Hz timeline to milliseconds.
        if pts <= prev or abs(pts*tick - i/rate) > tick/2:
            raise ValueError("wrong decoded clock")
        prev = pts
    # Hash decoded frames, not the MP4 bitstream (container metadata may vary).
    decoded_hash = subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-threads", "1",
                                   "-i", str(path.resolve()), "-map", "0:v:0", "-fps_mode", "passthrough",
                                   "-f", "hash", "-hash", "sha256", "-"], capture_output=True)
    match = re.fullmatch(rb"SHA256=([0-9a-f]{64})\s*", decoded_hash.stdout)
    if decoded_hash.returncode or not match:
        raise ValueError("failed to hash decoded video")
    return stream["codec_name"], match[1].decode("ascii")


def verify(directory):
    """Read only the expected files under this output root, not paths from a producer."""
    report = json.loads((directory / "report.json").read_text())
    jobs = report["jobs"]
    if (report["status"] != 0 or [j["job"] for j in jobs] not in
            (["build", "encode"], ["build", "lint", "encode"]) or not all(j["ok"] is True for j in jobs)):
        raise ValueError("not a successful build-to-file run")
    build, enc = jobs[0], jobs[-1]
    sink = enc["sink"]
    path = directory / {"hardware": "scene.mp4", "readback": "scene.mkv"}[sink]
    manifest = json.loads(path.with_suffix(path.suffix + ".json").read_text())
    size = enc["size"]
    count = enc["frames"]
    rate = Fraction(*enc["rate"])
    if not (manifest["format"] == "palladion.encode/0" and manifest["sink"] == sink and
            size == [manifest["width"], manifest["height"]] and enc["backend_errors"] == 0 and
            count == build["frames"] == len(manifest["frames"]) > 0 and
            rate == Fraction(*build["rate"]) == Fraction(manifest["rate"]) > 0):
        raise ValueError("build, encoder and manifest disagree")
    entries = manifest["frames"]
    if any(item["frame"] != i for i, item in enumerate(entries)):
        raise ValueError("wrong frame order")
    counts = Counter(item["source"] for item in entries)
    if (sum(enc[k] for k in ("rendered", "cached", "reused")) != count or
            any(counts[k] != enc[k] for k in ("rendered", "cached", "reused"))):
        raise ValueError("unaccounted frames")
    keys = [item["render_key"] for item in entries]
    transitions = 1 + sum(a != b for a, b in zip(keys, keys[1:]))
    codec, sha = _decoded(path, size, rate, count)
    if (sink == "hardware" and codec != "hevc") or (sink == "readback" and codec != "ffv1"):
        raise ValueError("unexpected codec")
    return dict(device=enc["device"], sink=sink, committed=count, drained=True,
                preset=report["preset"], extent=size, rate=enc["rate"], cache=report["cache"],
                package_hash=build["package_hash"], preset_key=manifest["preset_key"],
                render_epoch=manifest["render_epoch"], codec=codec, decoded_sha256=sha, file_bytes=path.stat().st_size,
                sources=counts, distinct_keys=len(set(keys)), key_runs=transitions)
