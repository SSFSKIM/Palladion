"""Evidence from the current scene runner. Decode outside the timed interval.

Completeness is not parity. A caller must still supply the separate picture/ID
comparison against the reference for the same package, device and preset.
"""
from collections import Counter
from fractions import Fraction
import hashlib
import json
import re
import subprocess


def device(log, *, first_log=None):
    records = [line for line in log.splitlines() if line.startswith("palladiond: device:")]
    if len(records) != 1:
        raise ValueError("need one actual device record per private daemon")
    found = re.fullmatch(r"palladiond: device: backend=(metal|vulkan) adapter=(.+?) driver=(.+?) "
                         r"validation=(on|api|api\+shader|shader|off)", records[0])
    if not found:
        raise ValueError("invalid device record")
    if first_log is not None:
        # Each take starts a private daemon. Even a different take on the same device
        # has a different socket: match the server's startup to the client's.
        starts = re.findall(r"palladiond\[(\d+)\]: serving build ([0-9a-f]{64}) at (.+?), idle exit ", log)
        if len(starts) != 1:
            raise ValueError("device record needs one daemon start")
        pid, build, socket = starts[0]
        if f"started palladiond pid {pid} (build {build[:16]}) at {socket}," not in first_log:
            raise ValueError("stale device record for a different daemon")
    backend, adapter, driver, validation = found.groups()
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


def _clip_digest(path):
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def verify(directory, *, decodes=None):
    """Read only the expected files under this output root, not paths from a producer."""
    report = json.loads((directory / "report.json").read_text())
    jobs = report["jobs"]
    if (report["status"] != 0 or [j["job"] for j in jobs] not in
            (["build", "encode"], ["build", "lint", "encode"]) or not all(j["ok"] is True for j in jobs)):
        raise ValueError("not a successful build-to-file run")
    build, enc = jobs[0], jobs[-1]
    if any(d["code"] == "FRAME_CACHE_WRITE_FAILED" for d in enc["diagnostics"]):
        raise ValueError("frame cache write failed")
    sink = enc["sink"]
    path = directory / {"hardware": "scene.mp4", "readback": "scene.mkv"}[sink]
    manifest = json.loads(path.with_suffix(path.suffix + ".json").read_text())
    size = enc["size"]
    count = enc["frames"]
    rate = Fraction(*enc["rate"])
    if not (manifest["format"] == "palladion.encode/0" and manifest["sink"] == sink and
            size == [manifest["width"], manifest["height"]] and enc["backend_errors"] == 0 and
            type(count) is int and count == build["frames"] == len(manifest["frames"]) > 0 and
            rate == Fraction(*build["rate"]) == Fraction(manifest["rate"]) > 0):
        raise ValueError("build, encoder and manifest disagree")
    entries = manifest["frames"]
    if any(item["frame"] != i for i, item in enumerate(entries)):
        raise ValueError("wrong frame order")
    counts = Counter(item["source"] for item in entries)
    if (sum(enc[k] for k in ("rendered", "cached", "reused")) != count or
            any(counts[k] != enc[k] for k in ("rendered", "cached", "reused"))):
        raise ValueError("unaccounted frames")
    reads, nbytes = enc["readbacks"], enc["cache_readback_bytes"]
    if (type(reads) is not int or reads not in (0, counts["rendered"]) or
            type(nbytes) is not int or nbytes != reads*size[0]*size[1]*4):
        raise ValueError("inconsistent cache readback counters")
    keys = [item["render_key"] for item in entries]
    if not all(re.fullmatch(r"[0-9a-f]{64}", k) for k in keys):
        raise ValueError("invalid render key")
    transitions = 1 + sum(a != b for a, b in zip(keys, keys[1:]))
    if decodes is None:
        # Keep the immediate verification probe independent, including its I/O order.
        codec, sha = _decoded(path, size, rate, count)
        clip_digest = _clip_digest(path)
    else:
        # Only deferred, immutable outputs within one collection. The manifests
        # and all per-invocation counters above are always checked independently.
        clip_digest = _clip_digest(path)
        key = clip_digest, tuple(size), rate, count
        if key not in decodes:
            decodes[key] = _decoded(path, size, rate, count)
        codec, sha = decodes[key]
    if (sink == "hardware" and codec != "hevc") or (sink == "readback" and codec != "ffv1"):
        raise ValueError("unexpected codec")
    return dict(device=enc["device"], sink=sink, committed=count, drained=True, review_clip_sha256=clip_digest,
                preset=report["preset"], extent=size, rate=enc["rate"], cache=report["cache"],
                package_hash=build["package_hash"], preset_key=manifest["preset_key"],
                render_epoch=manifest["render_epoch"], codec=codec, decoded_sha256=sha, file_bytes=path.stat().st_size,
                readbacks=reads, cache_readback_bytes=nbytes,
                timeline=[[item["render_key"], item["source"]] for item in entries],
                sources=counts, distinct_keys=len(set(keys)), key_runs=transitions)


def coverage(root, host):
    """Audit the five original 640×360 preview examples. Job clocks are not controlled."""
    summary = json.loads((root / "summary.json").read_text())
    node, = (n for n in summary["nodes"] if n["job"] == "examples" and n["host"] == host)
    machine = {"mac": "mini", "l4": "palladion-l4"}[host]
    if (node["machine"] != machine or node["status"] != "pass" or summary["dirty"] is not False
            or summary["changed_during_run"] is not False or summary["gate_errors"]):
        raise ValueError("need a clean, successful examples job on the reference machine")
    size = [640, 360]
    fields = ("rendered", "cached", "reused")
    scenes = {}
    for name in ("foundation_seams", "expr_surface", "vertex_form", "circle_area", "camera_pixels"):
        path = root / host / "examples/artifacts" / name / "report.json"
        report = json.loads(path.read_text())
        jobs = report["jobs"]
        if (report["format"] != "palladion.run-report/0" or report["status"] != 0
                or report["preset"] != "preview" or report["cache"] is not True or report["size"] != size
                or [j["job"] for j in jobs][:6] != ["build", "lint", "dump", "sheet", "render", "encode"]
                or [j["job"] for j in jobs][6:] not in ([], ["master"])  # a narrated scene's sound and join
                or not all(j["ok"] is True for j in jobs)):
            raise ValueError("wrong preview job sequence")
        build, _, _, sheet, render, enc = jobs[:6]
        count = build["frames"]
        if (type(count) is not int or count <= 0 or enc["sink"] != "hardware"
                or render["device"] != enc["device"] or enc["rate"] != build["rate"]
                or sheet["backend_errors"] or len(sheet["frames"]) != 12):
            raise ValueError("wrong preview route")
        row = dict(positions=count, rate=enc["rate"], sheet_rendered=sheet["rendered"])
        for job in (render, enc):
            sources = {k: job[k] for k in fields}
            if (job["backend_errors"] or job["size"] != size or job["frames"] != count
                    or any(type(n) is not int or n < 0 for n in sources.values())
                    or sum(sources.values()) != count):
                raise ValueError("incomplete preview or inconsistent sources")
            row[job["job"]] = sources
        scenes[name] = row

    def totals(job):
        return {k: sum(row[job][k] for row in scenes.values()) for k in fields}

    return dict(provenance="examples --all, counts only", machine=machine, commit=summary["commit"],
                preset="preview", extent=size, positions=sum(r["positions"] for r in scenes.values()),
                render=totals("render"), encode=totals("encode"), scenes=scenes)
