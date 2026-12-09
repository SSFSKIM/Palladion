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
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from replay_check import BIN, ROOT, scene_name, supported, validation_env  # noqa: E402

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


def judge(sources: Path, decoded: Path, w: int, h: int, src_ts: Path, dec_ts: Path, report: Path) -> bool:
    p = run([COMPARE, "yuv", sources, decoded, "--size", f"{w}x{h}", "--pix-fmt", "nv12", "--profile", "decode-scene",
             "--timestamps", src_ts, dec_ts, "--json", report])
    return p.returncode == 0


def check(scene: str, flags: list[str], scratch: Path, dest: Path, env: dict, result: dict) -> None:
    fail = result["failures"].append
    run_dir = scratch / "run"
    p = subprocess.run([sys.executable, str(ROOT / "examples" / scene / "scene.py"), "--build", *flags, "--out",
                        str(run_dir)], cwd=ROOT, env=env, capture_output=True, text=True)
    if p.returncode != 0:
        fail(f"the scene script exited {p.returncode}: {p.stderr.strip()[-2000:]}")
        return
    report = json.loads((run_dir / "report.json").read_text())
    size = report.get("size") or [0, 0]
    sized = ["--preset", report["preset"]] + (["--size", f"{size[0]}x{size[1]}"] if size[0] else [])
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
        got = encoded(e.stdout)
        result[sink] = got
        if e.returncode != 0 or not got:
            fail(f"palladion encode --sink {sink} exited {e.returncode}: {(e.stderr or e.stdout).strip()[-1500:]}")
            return
        if got["frames"] != n or got["typeset_calls"] or got["backend_errors"]:
            fail(f"{sink}: {got}")
        if got["cache_readback_bytes"]:  # --no-cache: no frame is read back for an entry either
            fail(f"{sink}: {got['cache_readback_bytes']} frame bytes read back for the cache under --no-cache")
        streams[sink] = scratch / name
    if result["hardware"].get("cpu_bytes"):
        fail(f"the hardware path read {result['hardware']['cpu_bytes']} frame bytes on the CPU: not zero-copy")
    rate = (result["hardware"]["rate_num"], result["hardware"]["rate_den"])

    # The hardware stream against its sources.
    decoded = scratch / "decoded.nv12"
    d = run([tool("ffmpeg"), "-v", "error", "-y", "-i", streams["hardware"], "-fps_mode", "passthrough", "-f",
             "rawvideo", "-pix_fmt", "nv12", decoded])
    if d.returncode != 0:
        fail(f"ffmpeg could not decode the hardware stream: {d.stderr[-1000:]}")
        return
    src_ts = scratch / "sources.pts"
    src_ts.write_text("".join(f"{i * rate[1]}/{rate[0]}\n" for i in range(n)))
    dec_ts = timestamps(scratch / "decoded.pts", streams["hardware"])
    result["decode_scene"] = judge(streams["nv12"], decoded, w, h, src_ts, dec_ts, dest / "decode-scene.json")
    if not result["decode_scene"]:
        fail("the hardware stream fails decode-scene against its sources (see decode-scene.json)")

    # The negative controls: the comparison must fail on a wrong frame and on a missing one.
    frame_bytes = w * h * 3 // 2
    data = decoded.read_bytes()  # NV12: 1.5 bytes a pixel
    if n >= 2:
        far = n // 2
        swapped = bytearray(data)
        swapped[0:frame_bytes] = data[far * frame_bytes:(far + 1) * frame_bytes]
        (scratch / "control-swapped.nv12").write_bytes(swapped)
        bites_swap = not judge(streams["nv12"], scratch / "control-swapped.nv12", w, h, src_ts, dec_ts,
                               dest / "control-swapped.json")
        if data[0:frame_bytes] == data[far * frame_bytes:(far + 1) * frame_bytes]:
            bites_swap = True  # the scene's first and middle frames are equal: no control to make
            result["control_swapped"] = "not made: frames 0 and n/2 are equal"
        else:
            result["control_swapped"] = bites_swap
        if not bites_swap:
            fail("control: decode-scene passed a stream whose first frame is another frame")
    (scratch / "control-dropped.nv12").write_bytes(data[:len(data) - frame_bytes])
    dropped_ts = scratch / "control-dropped.pts"
    dropped_ts.write_text("".join(dec_ts.read_text().splitlines(keepends=True)[:-1]))
    result["control_dropped"] = not judge(streams["nv12"], scratch / "control-dropped.nv12", w, h, src_ts, dropped_ts,
                                          dest / "control-dropped.json")
    if not result["control_dropped"]:
        fail("control: decode-scene passed a stream with its last frame dropped")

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
        print(f"encode-check: {r['scene']}: {'pass' if not r['failures'] else 'FAIL'}")
        for f in r["failures"]:
            print(f"encode-check:   {f}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
