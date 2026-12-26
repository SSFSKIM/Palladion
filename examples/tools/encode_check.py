"""K9's entry of `encode-check` (C1 FD15's decode-and-compare on scenes, G4): the video that `palladion master` makes of
each scene of examples/SUPPORTED, decoded with the pinned ffmpeg and judged against the scene's frames.

For each scene, built by its script into a scratch directory, under the backend's validation, with no cache:
- the lossless video (`--sink readback`): decoded to RGBA, bit for bit the raw frames that `palladion render` writes;
- the finished video (VideoToolbox on the mini, NVENC on the L4) on the zero-copy path: no frame byte read on the
  CPU. Decoded and compared by K4's pld-compare under FD15's `decode-scene` profile (frame count and timestamps
  exact, every plane at least 35 dB) with the lossless video's frames converted to its samples here (`yuv420`), by
  the matrix, range and chroma place that its tags state;
- the check bites: the same comparison over the decoded video with one frame replaced by a distant one, and with its
  last frame dropped, must fail, and the lossless comparison with one byte changed must fail;
- no call into the typesetting library while encoding, zero backend errors.

Whoever draws the finished video by default (the frame loop, or the present renderer for what the loop refuses) draws
the others too: each renderer has frames of its own. PALLADION_FRAME_PATH=present or =loop has one draw every scene.

    python3 examples/tools/encode_check.py --out DIR [--preset NAME] [SCENE ...]   # default: examples/SUPPORTED

--preset is preview where it is not given. A finished one (master-1080p) has samples of 10 bits, judged as such.
Raw frames and videos stay in a scratch directory; DIR keeps each scene's reports and the small JSON files. Exit 0
when every scene passes.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from collections.abc import Iterator
from fractions import Fraction
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from replay_check import BIN, ROOT, scene_name, settings_of, supported, validation_env  # noqa: E402

COMPARE = ROOT / "build" / "release" / "bin" / "pld-compare"


def tool(name: str) -> str:
    install = os.environ.get("PALLADION_INSTALL")
    return str(Path(install) / "bin" / name) if install else name


def run(cmd: list[str], env: dict | None = None) -> subprocess.CompletedProcess:
    return subprocess.run([str(c) for c in cmd], cwd="/", env=env, capture_output=True, text=True)


# Of `palladion master --json`: what the video is, who drew it and what that cost.
TOLD = ("frames", "rendered", "reused", "cached", "kept", "size", "rate", "bits", "renderer", "loop_refused",
        "frame_bytes_read_on_cpu", "host_barriers", "cache_readback_bytes", "typeset_calls", "backend_errors")

# What the samples of a video in sRGB are, as ffprobe names it: yuv420's.
TAGS = {"color_range": "tv", "color_space": "bt709", "color_transfer": "iec61966-2-1", "color_primaries": "bt709",
        "chroma_location": "center"}


def by_row(rgb: np.ndarray, row: np.ndarray) -> np.ndarray:
    return rgb[..., 0] * row[0] + rgb[..., 1] * row[1] + rgb[..., 2] * row[2]


def sharpened(c: np.ndarray, rgb: np.ndarray, weights: np.ndarray) -> np.ndarray:
    """A plane of chroma as the frame loop writes it in samples of 10 bits: less an eighth of what its four neighbours
    have more than it, where a neighbour past the edge of its own square of 8x8 samples is guessed from the pixels before
    that edge (chromaNeighbours in shaders/loop/samples10.slang). `rgb`: the pixels' R'G'B'; `weights`: the matrix's row."""
    v = by_row(rgb, weights)
    tl, tr, bl, br = v[0::2, 0::2], v[0::2, 1::2], v[1::2, 0::2], v[1::2, 1::2]
    more = np.zeros_like(c)
    for axis, rise in ((1, (tr + br) - (tl + bl)), (0, (bl + br) - (tl + tr))):
        n = c.shape[axis]
        at = np.arange(n).reshape((1, n) if axis else (n, 1))
        low, high = at > 0, at < n - 1
        first, last = at % 8 == 0, at % 8 == 7
        before = np.where(low & ~first, np.roll(c, 1, axis) - c, 0)
        after = np.where(high & ~last, np.roll(c, -1, axis) - c, 0)
        before = np.where(low & first, lesser(-rise, -after), before)
        after = np.where(high & last, lesser(rise, -before), after)
        more += before + after
    return c - more * np.float32(0.125)


def lesser(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """Of two changes the smaller where they go one way, and none where they do not."""
    return np.where(a > 0, np.maximum(np.minimum(a, b), 0), np.minimum(np.maximum(a, b), 0))


def yuv420(rgba: np.ndarray, bits: int = 8, renderer: str = "loop") -> bytes:
    """A frame of RGBA8 in NV12, or in P010 for 10 bits, by TAGS and the arithmetic of the engine's own conversion
    (shaders/loop/output_codes.slang and samples10.slang, shaders/media/convert.slang): BT.709's matrix on the encoded
    values, limited range, chroma the mean of each 2x2 block, which the frame loop sharpens in samples of 10 bits. It
    makes those from the picture before it is rounded to 8, so these are within a few codes of its own."""
    c = rgba[..., :3].astype(np.float32) / np.float32(255)
    mean = (c[0::2, 0::2] + c[1::2, 0::2] + (c[0::2, 1::2] + c[1::2, 1::2])) * np.float32(0.25)
    kr, kb, one = 0.2126, 0.0722, 1 << (bits - 8)
    kg = 1 - kr - kb

    def codes(scale: float, r: float, g: float, b: float, offset: int, chroma: bool = True) -> np.ndarray:
        row = np.array([k * scale * one for k in (r, g, b)], np.float32)
        v = by_row(mean if chroma else c, row)
        if chroma and bits == 10 and renderer == "loop":
            v = sharpened(v, c, row)
        return np.clip(np.floor(v + np.float32(offset * one) + np.float32(0.5)), 0, 256 * one - 1)

    y = codes(219, kr, kg, kb, 16, chroma=False)
    cb = codes(224 / (2 * (1 - kb)), -kr, -kg, 1 - kb, 128)
    cr = codes(224 / (2 * (1 - kr)), 1 - kr, -kg, -kb, 128)
    planes = [y, np.stack([cb, cr], -1)]
    if bits == 10:  # at the top of 16
        return b"".join((p.astype("<u2") << 6).tobytes() for p in planes)
    return b"".join(p.astype(np.uint8).tobytes() for p in planes)


def rgba_frames(video: Path, w: int, h: int) -> Iterator[bytes]:
    """The video's frames as ffmpeg decodes them to RGBA8, one by one: a scene's do not fit in memory at once."""
    cmd = [tool("ffmpeg"), "-v", "error", "-i", str(video), "-map", "0:v:0", "-fps_mode", "passthrough", "-f",
           "rawvideo", "-pix_fmt", "rgba", "-"]
    with tempfile.TemporaryFile() as err, subprocess.Popen(cmd, cwd="/", stdout=subprocess.PIPE, stderr=err) as p:
        try:
            while frame := p.stdout.read(w * h * 4):
                yield frame
        finally:
            p.stdout.close()
        if p.wait():
            err.seek(0)
            raise RuntimeError(f"ffmpeg could not decode {video.name}: {err.read().decode(errors='replace')[-1000:]}")


def timestamps(path: Path, stream: Path) -> Path:
    """The decoded stream's presentation times, 'PTS NUM/DEN' a line, as pld-compare reads them."""
    p = run([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries", "frame=pts:stream=time_base",
             "-of", "csv=p=0", stream])
    base, pts = "", []
    for line in p.stdout.splitlines():
        line = line.strip().rstrip(",")
        if "/" in line:
            base = line
        elif line:
            pts.append(line)
    path.write_text("".join(f"{x} {base}\n" for x in pts))
    return path


class CompareError(RuntimeError):
    """pld-compare did not reach a verdict (or reported one that contradicts its exit): an error of
    the gate, never a comparison's outcome."""


# Every check `pld-compare yuv --profile decode-scene` makes (tests/reference/src/compare.cpp).
DECODE_SCENE_CHECKS = ("frame counts equal and non-zero", "timestamps exact", "every plane >= 35 dB")


def judge(sources: Path, decoded: Path, w: int, h: int, src_ts: Path, dec_ts: Path,
          report: Path, pix_fmt: str = "nv12") -> tuple[bool, set[str]]:
    """decode-scene's verdict: (passed, the names of the checks that failed). pld-compare exits 0
    when every check passed, 1 when one failed and 2 on a usage or input error; only 0 and 1
    with a report that agrees are verdicts."""
    p = run([COMPARE, "yuv", sources, decoded, "--size", f"{w}x{h}", "--pix-fmt", pix_fmt, "--profile", "decode-scene",
             "--timestamps", src_ts, dec_ts, "--json", report])
    said = f"pld-compare exited {p.returncode} on {decoded.name}: {(p.stderr or p.stdout).strip()[-1500:]}"
    if p.returncode not in (0, 1):
        raise CompareError(said)
    try:
        verdict = json.loads(report.read_text())
        names = [c["check"] for c in verdict["checks"]]
        if any(not isinstance(c["pass"], bool) for c in verdict["checks"]):
            raise TypeError("a check's verdict is not true or false")
        failed = {c["check"] for c in verdict["checks"] if not c["pass"]}
    except (OSError, ValueError, KeyError, TypeError) as e:
        raise CompareError(f"{said}; its report {report} does not read ({type(e).__name__}: {e})") from e
    missing = [n for n in DECODE_SCENE_CHECKS if names.count(n) != 1]
    if missing:  # a comparator that skipped a check would pass what it never judged
        raise CompareError(f"{said}; its report does not judge each of {missing} exactly once (checks: {names})")
    passed = p.returncode == 0
    if verdict.get("pass") is not passed or passed == bool(failed):
        raise CompareError(f"{said}; its report says pass={verdict.get('pass')!r} with failed checks {sorted(failed)}")
    return passed, failed


def bites(name: str, intended: str, verdict: tuple[bool, set[str]], fail) -> bool:
    """A negative control bites when decode-scene fails it on the check it was made to break."""
    passed, failed = verdict
    if passed:
        fail(f"control: decode-scene passed {name}")
        return False
    if intended not in failed:
        fail(f"control: decode-scene failed {name}, but not on '{intended}' (failed: {sorted(failed)})")
        return False
    return True


def copy_prefix(src: Path, dst: Path, size: int, chunk: int = 1 << 22) -> None:
    """The first `size` bytes of `src` into `dst`, a chunk at a time."""
    with src.open("rb") as i, dst.open("wb") as o:
        left = size
        while left > 0:
            b = i.read(min(chunk, left))
            if not b:
                break
            o.write(b)
            left -= len(b)


def master(sink: str, video: Path, pkg: Path, sized: list[str], env: dict, result: dict) -> dict:
    """`palladion master` into `video`: what it tells of the video, kept in `result` under the sink's name."""
    p = run([BIN / "palladion", "master", pkg, "--sink", sink, "--out", video, "--no-cache", "--json", *sized], env)
    if p.returncode != 0:
        said = (p.stderr or p.stdout).strip()[-1500:]
        raise RuntimeError(f"palladion master --sink {sink} exited {p.returncode}: {said}")
    told = json.loads(p.stdout)["encode"]
    result[sink] = {k: told[k] for k in TOLD}
    return result[sink]


def check(scene: str, flags: list[str], scratch: Path, dest: Path, env: dict, result: dict) -> None:
    fail = result["failures"].append
    run_dir = scratch / "run"
    p = subprocess.run([sys.executable, str(ROOT / "examples" / scene / "scene.py"), "--build", *flags, "--out",
                        str(run_dir)], cwd=ROOT, env=env, capture_output=True, text=True)
    if p.returncode != 0:
        fail(f"the scene script exited {p.returncode}: {p.stderr.strip()[-2000:]}")
        return
    report = json.loads((run_dir / "report.json").read_text())
    build = next((j for j in report["jobs"] if j["job"] == "build" and j.get("ok")), None)
    if not build or len(build.get("rate") or ()) != 2 or not all(build["rate"]):
        fail(f"the build job's report has no frame rate: {build}")
        return
    # The package's rate: what the streams' timestamps must follow (each video reports its own, compared with it below).
    rate = Fraction(*build["rate"])
    sized = settings_of(report)
    if report["preset"].startswith("master") and "--shutter-steps" not in sized:
        sized += ["--shutter-steps", "1"]  # a finished video blurs by itself where `render` does not
    pkg = run_dir / "scene.pldn"
    bare = {k: v for k, v in env.items() if not k.startswith("PYTHON") and k != "VIRTUAL_ENV"}

    video, lossless = scratch / "stream.mp4", scratch / "stream.mkv"
    hardware = master("hardware", video, pkg, sized, bare, result)
    one = {**bare, "PALLADION_FRAME_PATH": hardware["renderer"]}  # `render` chooses by a rule of its own
    readback = master("readback", lossless, pkg, sized, one, result)
    r = run([BIN / "palladion", "render", pkg, "--out", scratch / "raw", "--no-cache", *sized], one)
    if r.returncode != 0:
        fail(f"palladion render exited {r.returncode}: {r.stderr.strip()[-1500:]}")
        return
    frames = json.loads((scratch / "raw" / "frames.json").read_text())
    w, h, n = frames["width"], frames["height"], len(frames["frames"])
    for sink, got in (("hardware", hardware), ("readback", readback)):
        if got["frames"] != n or got["size"] != [w, h] or got["typeset_calls"] or got["backend_errors"]:
            fail(f"{sink}: {got} for {n} frames of {w}x{h}")
        if got["cached"] or got["kept"] or got["cache_readback_bytes"]:
            fail(f"{sink}: frames from the cache or read back for it under --no-cache: {got}")
        if Fraction(*got["rate"]) != rate:
            fail(f"{sink}: encoded at {got['rate']} fps, the package's rate is {rate} fps")
    if readback["renderer"] != hardware["renderer"]:
        fail(f"the finished video is {hardware['renderer']}'s and the lossless one {readback['renderer']}'s")
    # The present renderer counts what it maps. The frame loop's figure is what its sink asked the engine to hold for the
    # CPU, which is the one way there to a frame's bytes; it counts no barriers.
    if hardware["frame_bytes_read_on_cpu"]:
        fail(f"the hardware path read {hardware['frame_bytes_read_on_cpu']} frame bytes on the CPU: not zero-copy")
    # A frame with 3D in it has the present renderer read its counters back, and each of those is a host barrier.
    if hardware["host_barriers"] and not any(f.get("tier1") for f in frames["frames"]):
        fail(f"the hardware path has {hardware['host_barriers']} barriers to the host over flat frames: not zero-copy")

    # The lossless video, bit for bit the raw frames, and the finished one's sources from it. Frame by frame (a scene's
    # frames do not fit in memory at once), with the control: the middle frame with one byte changed must be found.
    bits = hardware["bits"]
    layout, pix_fmt = ("p010", "p010le") if bits == 10 else ("nv12", "nv12")
    sources = scratch / f"sources.{layout}"
    count, different = 0, None
    with sources.open("wb") as out:
        for i, got in enumerate(rgba_frames(lossless, w, h)):
            count += 1
            want = (scratch / "raw" / frames["frames"][i]["file"]).read_bytes() if i < n else b""
            if got != want and different is None:
                different = i
            if i == n // 2:
                changed = bytearray(got)
                changed[len(changed) // 2] ^= 1
                result["control_lossless"] = bytes(changed) != want
            if len(got) == w * h * 4:
                out.write(yuv420(np.frombuffer(got, np.uint8).reshape(h, w, 4), bits, hardware["renderer"]))
    result["lossless"] = different is None and count == n
    if not result["lossless"]:
        result["first_lossless_difference"] = different
        fail(f"the lossless video is not the raw frames bit for bit: {count} frames of {n}, the first to differ "
             f"{different}")
    if not result.get("control_lossless"):
        fail("control: the lossless comparison passed a changed byte")

    # The finished video against them.
    probe = run([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries",
                 "stream=codec_name,r_frame_rate," + ",".join(TAGS), "-of", "json", video])
    stream = result["hardware_stream"] = json.loads(probe.stdout or "{}").get("streams", [{}])[0]
    if stream.get("codec_name") != "hevc":
        fail(f"the hardware stream is not HEVC: {stream}")
    if {k: stream.get(k) for k in TAGS} != TAGS:
        fail(f"the hardware stream's tags are not the ones its sources are converted by: {stream}")
    decoded = scratch / f"decoded.{layout}"
    d = run([tool("ffmpeg"), "-v", "error", "-y", "-i", video, "-map", "0:v:0", "-fps_mode", "passthrough", "-f",
             "rawvideo", "-pix_fmt", pix_fmt, decoded])
    if d.returncode != 0:
        fail(f"ffmpeg could not decode the hardware stream: {d.stderr[-1000:]}")
        return
    src_ts = scratch / "sources.pts"
    src_ts.write_text("".join(f"{i * rate.denominator}/{rate.numerator}\n" for i in range(n)))
    dec_ts = timestamps(scratch / "decoded.pts", video)
    passed, failed = judge(sources, decoded, w, h, src_ts, dec_ts, dest / "decode-scene.json", layout)
    result["decode_scene"] = passed
    if not passed:
        fail(f"the hardware stream fails decode-scene against its sources on {sorted(failed)} (see decode-scene.json)")

    # The negative controls: the comparison must fail on a wrong frame and on a missing one. Each is
    # made from the decoded stream by file copy (a scene's frames do not fit in memory at once).
    frame_bytes = len(yuv420(np.zeros((h, w, 4), np.uint8), bits))
    decoded_bytes = decoded.stat().st_size
    if n >= 2:
        far = n // 2
        with decoded.open("rb") as f:
            first = f.read(frame_bytes)
            f.seek(far * frame_bytes)
            middle = f.read(frame_bytes)
        if first == middle:  # the scene's first and middle frames are equal: no control to make
            result["control_swapped"] = "not made: frames 0 and n/2 are equal"
        else:
            swapped = scratch / f"control-swapped.{layout}"
            shutil.copyfile(decoded, swapped)
            with swapped.open("r+b") as f:
                f.write(middle)  # over the first frame
            result["control_swapped"] = bites(
                "a stream whose first frame is another frame", "every plane >= 35 dB",
                judge(sources, swapped, w, h, src_ts, dec_ts, dest / "control-swapped.json", layout), fail)
    dropped = scratch / f"control-dropped.{layout}"
    copy_prefix(decoded, dropped, max(0, decoded_bytes - frame_bytes))
    dropped_ts = scratch / "control-dropped.pts"
    dropped_ts.write_text("".join(dec_ts.read_text().splitlines(keepends=True)[:-1]))
    result["control_dropped"] = bites(
        "a stream with its last frame dropped", "frame counts equal and non-zero",
        judge(sources, dropped, w, h, src_ts, dropped_ts, dest / "control-dropped.json", layout), fail)

    for name in ("stream.mp4.json", "stream.mkv.json"):
        if (scratch / name).is_file():
            shutil.copy(scratch / name, dest / name)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--preset")
    ap.add_argument("scenes", nargs="*")
    a = ap.parse_args()
    listed = [(s, []) for s in a.scenes] if a.scenes else supported()
    if a.preset:
        listed = [(s, [*flags, "--preset", a.preset]) for s, flags in listed]
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    results, ok = [], True
    with tempfile.TemporaryDirectory(prefix="pldenc-", dir="/tmp") as rt:
        runtime = Path(rt) / "rt"
        runtime.mkdir(mode=0o700)
        env = validation_env()
        env["PALLADION_RUNTIME_DIR"] = str(runtime)
        try:
            for s, flags in listed:
                scene = scene_name(s)
                dest = out / scene
                dest.mkdir(parents=True, exist_ok=True)
                scratch = Path(tempfile.mkdtemp(prefix=f"pld-encode-{scene}-")).resolve()
                print(f"encode-check: {scene}: streams in {scratch}, removed if it passes", flush=True)
                env["PALLADION_CACHE_DIR"] = str(scratch / "cache")
                r: dict = {"scene": scene, "failures": []}
                results.append(r)
                try:
                    check(scene, flags, scratch, dest, env, r)
                except Exception as e:
                    r["failures"].append(f"the check raised {type(e).__name__}: {e}")
                if r["failures"]:
                    ok = False
                    print(f"encode-check: {scene}: kept {scratch}")
                else:
                    shutil.rmtree(scratch)
        finally:
            for path in ("loop", "present"):  # a daemon for the frame loop alone has a socket of its own
                run([BIN / "palladion", "daemon", "stop"],
                    {**os.environ, "PALLADION_FRAME_PATH": path, "PALLADION_RUNTIME_DIR": str(runtime)})
            for log in runtime.glob("*.log"):
                shutil.copy(log, out / log.name)
    (out / "encode-check.json").write_text(json.dumps(results, indent=2) + "\n")
    for r in results:
        print(f"encode-check: {r['scene']}: {'FAIL' if r['failures'] else 'pass'}")
        for f in r["failures"]:
            print(f"encode-check:   {f}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
