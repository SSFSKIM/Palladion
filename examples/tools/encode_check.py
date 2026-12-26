"""K9's entry of `encode-check` (C1 FD15's decode-and-compare on scenes, G4): each scene of
examples/SUPPORTED encoded by the daemon's encode job, decoded with the pinned ffmpeg and judged
against its sources.

For each scene, built by its script into a scratch directory and rendered with the native
binary, under the backend's validation, with no frame cache:
- the hardware stream (VideoToolbox on the mini, NVENC on the L4) on the zero-copy path: no
  frame byte read on the CPU and no host barrier during the job; decoded and compared with the
  GPU conversion's own NV12 (the encode job's `nv12` sink) by K4's pld-compare under FD15's
  `decode-scene` profile: frame count and timestamps exact, every plane at least 35 dB;
- the readback stream, lossless: decoded to RGBA, bit for bit the raw frames the render job
  wrote;
- the check bites: the same comparison over the decoded stream with one frame replaced by a
  distant one, and with its last frame dropped, must fail, and the lossless comparison with one
  byte changed must fail;
- no call into the typesetting library while encoding, zero backend errors.

The encode job is the present renderer's. A scene that it refuses as NOT_DRAWN_YET, and that the frame loop alone draws, is
passed over: named, with the refusal, and counted.

    python3 examples/tools/encode_check.py --out DIR [SCENE ...]   # default: examples/SUPPORTED

Raw frames and streams stay in a scratch directory; DIR keeps each scene's reports and the
small JSON files. Exit 0 when every scene passes.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from fractions import Fraction
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from replay_check import BIN, ROOT, scene_name, settings_of, supported, validation_env  # noqa: E402

COMPARE = ROOT / "build" / "release" / "bin" / "pld-compare"


def tool(name: str) -> str:
    install = os.environ.get("PALLADION_INSTALL")
    return str(Path(install) / "bin" / name) if install else name


def run(cmd: list[str], env: dict | None = None) -> subprocess.CompletedProcess:
    return subprocess.run([str(c) for c in cmd], cwd="/", env=env, capture_output=True, text=True)


def encoded(stdout: str) -> dict:
    m = re.search(r"encoded (\d+) frames \((\d+) rendered, (\d+) reused, (\d+) cached\) at (\d+)x(\d+), (\d+)/(\d+) "
                  r"fps.*frame bytes read on the CPU (\d+), cache readback bytes (\d+), typeset calls (\d+), "
                  r"backend errors (\d+)", stdout)
    if not m:
        return {}
    k = ["frames", "rendered", "reused", "cached", "width", "height", "rate_num", "rate_den", "cpu_bytes",
         "cache_readback_bytes", "typeset_calls", "backend_errors"]
    return dict(zip(k, map(int, m.groups())))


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
          report: Path) -> tuple[bool, set[str]]:
    """decode-scene's verdict: (passed, the names of the checks that failed). pld-compare exits 0
    when every check passed, 1 when one failed and 2 on a usage or input error; only 0 and 1
    with a report that agrees are verdicts."""
    p = run([COMPARE, "yuv", sources, decoded, "--size", f"{w}x{h}", "--pix-fmt", "nv12", "--profile", "decode-scene",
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
    # The package's rate: what the streams' timestamps must follow (each encode reports its own,
    # compared with it below).
    rate = Fraction(*build["rate"])
    sized = settings_of(report)
    pkg = run_dir / "scene.pldn"
    bare = {k: v for k, v in env.items() if not k.startswith("PYTHON") and k != "VIRTUAL_ENV"}

    # Sources: the raw frames, and the GPU conversion's NV12.
    r = run([BIN / "palladion", "render", pkg, "--out", scratch / "raw", "--no-cache", *sized], bare)
    if r.returncode != 0:
        fail(f"palladion render exited {r.returncode}: {r.stderr.strip()[-1500:]}")
        return
    frames = json.loads((scratch / "raw" / "frames.json").read_text())
    w, h, n = frames["width"], frames["height"], len(frames["frames"])
    streams = {}
    for sink, name in (("nv12", "sources.nv12"), ("hardware", "stream.mp4"), ("readback", "stream.mkv")):
        e = run([BIN / "palladion", "encode", pkg, "--sink", sink, "--out", scratch / name, "--no-cache", *sized], bare)
        if e.returncode and frames["renderer"] == "loop" and "NOT_DRAWN_YET" in e.stderr:
            result["passed_over"] = e.stderr.strip()[-1500:]
            return
        got = encoded(e.stdout)
        result[sink] = got
        if e.returncode != 0 or not got:
            fail(f"palladion encode --sink {sink} exited {e.returncode}: {(e.stderr or e.stdout).strip()[-1500:]}")
            return
        if got["frames"] != n or got["typeset_calls"] or got["backend_errors"]:
            fail(f"{sink}: {got}")
        if Fraction(got["rate_num"], got["rate_den"]) != rate:
            fail(f"{sink}: encoded at {got['rate_num']}/{got['rate_den']} fps, the package's rate is {rate} fps")
        if got["cache_readback_bytes"]:  # --no-cache: no frame is read back for an entry either
            fail(f"{sink}: {got['cache_readback_bytes']} frame bytes read back for the cache under --no-cache")
        streams[sink] = scratch / name
    if result["hardware"].get("cpu_bytes"):
        fail(f"the hardware path read {result['hardware']['cpu_bytes']} frame bytes on the CPU: not zero-copy")

    # The hardware stream against its sources.
    decoded = scratch / "decoded.nv12"
    d = run([tool("ffmpeg"), "-v", "error", "-y", "-i", streams["hardware"], "-fps_mode", "passthrough", "-f",
             "rawvideo", "-pix_fmt", "nv12", decoded])
    if d.returncode != 0:
        fail(f"ffmpeg could not decode the hardware stream: {d.stderr[-1000:]}")
        return
    src_ts = scratch / "sources.pts"
    src_ts.write_text("".join(f"{i * rate.denominator}/{rate.numerator}\n" for i in range(n)))
    dec_ts = timestamps(scratch / "decoded.pts", streams["hardware"])
    passed, failed = judge(streams["nv12"], decoded, w, h, src_ts, dec_ts, dest / "decode-scene.json")
    result["decode_scene"] = passed
    if not passed:
        fail(f"the hardware stream fails decode-scene against its sources on {sorted(failed)} (see decode-scene.json)")

    # The negative controls: the comparison must fail on a wrong frame and on a missing one. Each is
    # made from the decoded stream by file copy (a scene's frames do not fit in memory at once).
    frame_bytes = w * h * 3 // 2  # NV12: 1.5 bytes a pixel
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
            swapped = scratch / "control-swapped.nv12"
            shutil.copyfile(decoded, swapped)
            with swapped.open("r+b") as f:
                f.write(middle)  # over the first frame
            result["control_swapped"] = bites(
                "a stream whose first frame is another frame", "every plane >= 35 dB",
                judge(streams["nv12"], swapped, w, h, src_ts, dec_ts, dest / "control-swapped.json"), fail)
    dropped = scratch / "control-dropped.nv12"
    copy_prefix(decoded, dropped, max(0, decoded_bytes - frame_bytes))
    dropped_ts = scratch / "control-dropped.pts"
    dropped_ts.write_text("".join(dec_ts.read_text().splitlines(keepends=True)[:-1]))
    result["control_dropped"] = bites(
        "a stream with its last frame dropped", "frame counts equal and non-zero",
        judge(streams["nv12"], dropped, w, h, src_ts, dropped_ts, dest / "control-dropped.json"), fail)

    # The readback stream, bit for bit.
    rgba = scratch / "decoded.rgba"
    d = run([tool("ffmpeg"), "-v", "error", "-y", "-i", streams["readback"], "-fps_mode", "passthrough", "-f",
             "rawvideo", "-pix_fmt", "rgba", rgba])
    if d.returncode != 0:
        fail(f"ffmpeg could not decode the readback stream: {d.stderr[-1000:]}")
        return
    # Frame by frame (a scene's frames do not fit in memory at once), with the control: the same
    # comparison of the middle frame with one byte changed must find it.
    size = w * h * 4
    result["lossless"] = rgba.stat().st_size == size * n
    with rgba.open("rb") as dec:
        for i, f in enumerate(frames["frames"]):
            got = dec.read(size)
            want = (scratch / "raw" / f["file"]).read_bytes()
            if got != want:
                result["lossless"] = False
                result["first_lossless_difference"] = f["frame"]
                break
            if i == n // 2:
                changed = bytearray(got)
                changed[size // 2] ^= 1
                result["control_lossless"] = bytes(changed) != want
    if not result["lossless"]:
        fail("the readback stream is not the raw frames bit for bit")
    if result.get("control_lossless") is False:
        fail("control: the lossless comparison passed a changed byte")
    probe = run([tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries",
                 "stream=codec_name,r_frame_rate", "-of", "json", streams["hardware"]])
    result["hardware_stream"] = json.loads(probe.stdout or "{}").get("streams", [{}])[0]
    if result["hardware_stream"].get("codec_name") != "hevc":
        fail(f"the hardware stream is not HEVC: {result['hardware_stream']}")
    for name in ("stream.mp4.json", "stream.mkv.json"):
        if (scratch / name).is_file():
            shutil.copy(scratch / name, dest / name)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("scenes", nargs="*")
    a = ap.parse_args()
    listed = [(s, []) for s in a.scenes] if a.scenes else supported()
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
            run([BIN / "palladion", "daemon", "stop"], {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime)})
            for log in runtime.glob("*.log"):
                shutil.copy(log, out / log.name)
    (out / "encode-check.json").write_text(json.dumps(results, indent=2) + "\n")
    for r in results:
        print(f"encode-check: {r['scene']}: {'FAIL' if r['failures'] else 'passed over: ' + r['passed_over'] if 'passed_over' in r else 'pass'}")
        for f in r["failures"]:
            print(f"encode-check:   {f}")
    over = [r["scene"] for r in results if "passed_over" in r]
    print(f"encode-check: {len(results) - len(over)} scenes judged, {len(over)} passed over ({', '.join(over) or 'none'})")
    if len(over) == len(results):
        print("encode-check: FAIL: no scene was judged")
        ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
