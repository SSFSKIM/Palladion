"""K9's entry in the `reference` gate job (C1 G5; FD15's row "the fixture's 2D layer against the
exact-area reference": PSNR at least 48 dB, K4's profile `psnr-48`).

One frame of examples/foundation_seams with 2D content and no Tier-1 content, rendered by the
host's daemon (Metal on the mini, Vulkan on the L4, under the backend's validation), against K4's
exact-area reference of the same frame:

1. the scene script builds the package (`--build`; the narration's audio must be in the host's
   blob store, which the gate sees to through ci/blobs/k9.json);
2. `palladion render` renders the frame at the `preview` preset (1920 x 1080, one shutter step);
3. `pld-overlay-pdl` (cpp/daemon/lint) turns the frame's evaluated overlay into PDL v1, from the
   package through K1's evaluator, linking nothing of the renderer; it refuses a frame with
   Tier-1 content;
4. `pld-exact` (tests/reference) renders that list exactly, and `pld-compare image ... --profile
   psnr-48` judges the daemon's raw frame against it.

What this does not judge: the evaluator's output itself (both sides start from it), stroke
outlines (the converter expands strokes with cpp/curve's stroker, which Tier 0 uses too), and
Tier 1 (the lit surface and the card), which stays on K6's closed-form fixtures and on the
OpenColorIO comparison.

    python3 examples/tools/reference_check.py --out DIR [--frame N]

DIR keeps the comparison's JSON, the converter's and pld-exact's JSON, the reference and the
candidate as PNG, the difference heat map, the display list, and reference.json, the summary;
on a failure also the last 256 KiB of each daemon log (daemon-*.log).
Raw frames and float images stay in a scratch directory on the host, removed when the check
passes and kept, with its path printed, when it fails. DIR over ARTIFACT_CAP fails the check.
Exit status: pld-compare's when every step ran (0 passed, 1 a check failed), else 2.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BIN = ROOT / "build" / "release" / "bin"
SCENE = "foundation_seams"
# 38.0 s into the fixture: the integral's caption is part way through its fade (its window runs
# from the cue "eight strips", about 35.0 s, to "hundred strips", about 40.9 s, where the 3D part
# begins), so the frame holds every 2D element the scene shows before the 3D part (title, axes
# with ticks and arrow tips, the traced curve, the sampled staircase, the dot, the table of
# sums) and that caption at fractional opacity, and no Tier-1 content: the converter refuses one that has.
FRAME = 1140
PROFILE = "psnr-48"
ARTIFACT_CAP = 64 * 2**20
DAEMON_LOG_KEPT_BYTES = 256 * 2**10  # bytes of each daemon log kept when the check fails


def validation_env() -> dict[str, str]:
    env = dict(os.environ)
    if sys.platform == "darwin":
        # Metal's API checks alone: beside its shader checks they end a daemon whose kernel takes more than half the group memory.
        env.update(MTL_DEBUG_LAYER="1", MTL_SHADER_VALIDATION="0", MTL_DEBUG_LAYER_ERROR_MODE="assert")
    else:
        env["PALLADION_GPU_VALIDATION"] = "1"
    return env


def write_png(path: Path, width: int, height: int, rgba: bytes) -> None:
    """An 8-bit RGBA PNG of `rgba` (row-major, straight alpha as stored)."""
    stride = width * 4
    raw = b"".join(b"\0" + rgba[y * stride:(y + 1) * stride] for y in range(height))

    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def run(cmd: list[str], env: dict[str, str], result: dict, step: str) -> subprocess.CompletedProcess:
    print("reference: $ " + " ".join(str(c) for c in cmd), flush=True)
    p = subprocess.run([str(c) for c in cmd], cwd=ROOT, env=env, capture_output=True, text=True)
    result["steps"][step] = {"status": p.returncode}
    if p.returncode != 0:
        result["steps"][step]["stderr"] = p.stderr.strip()[-4000:]
    return p


def check(frame: int, scratch: Path, out: Path, env: dict[str, str], result: dict) -> int | None:
    """Runs the four steps; returns pld-compare's status, or None when an earlier step failed."""
    run_dir, render_dir = scratch / "run", scratch / "render"
    p = run([sys.executable, ROOT / "examples" / SCENE / "scene.py", "--build", "--out", run_dir], env, result, "build")
    if p.returncode != 0:
        return None
    package = run_dir / "scene.pldn"
    p = run([BIN / "palladion", "render", package, "--frames", str(frame), "--out", render_dir], env, result, "render")
    if p.returncode != 0:
        return None
    frames = json.loads((render_dir / "frames.json").read_text())
    w, h = frames["width"], frames["height"]
    [entry] = frames["frames"]
    candidate = render_dir / entry["file"]
    result.update(size=[w, h], device=frames["device"], preset_key=frames["preset_key"], frame_key=entry["frame_key"])
    write_png(out / "candidate.png", w, h, candidate.read_bytes())

    pdl = out / "frame.pdl"
    p = run([BIN / "pld-overlay-pdl", package, "--frame", str(frame), "--size", f"{w}x{h}", "--out", pdl,
             "--json", out / "overlay.json"], env, result, "convert")
    if p.returncode != 0:
        return None
    exact = scratch / "exact"
    p = run([BIN / "pld-exact", pdl, "--out", exact, "--frames", "0"], env, result, "exact")
    if p.returncode != 0:
        return None
    shutil.copy(scratch / "exact_f0_s1.png", out / "reference.png")
    shutil.copy(scratch / "exact_f0_s1.json", out / "exact.json")
    p = run([BIN / "pld-compare", "image", scratch / "exact_f0_s1.f32", candidate, "--size", f"{w}x{h}",
             "--cand-format", "rgba8", "--profile", PROFILE, "--json", out / "compare.json", "--heatmap",
             out / "heatmap.png"], env, result, "compare")
    print(p.stdout, flush=True)
    if p.returncode not in (0, 1):
        return None
    result["compare"] = json.loads((out / "compare.json").read_text())
    return p.returncode


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--frame", type=int, default=FRAME)
    a = ap.parse_args()
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="pld-reference-")).resolve()
    # Raw frames left in a failed run's scratch must never sit where the gate fetches artifacts.
    artifacts = [out] + ([Path(os.environ["PALLADION_ARTIFACTS"]).resolve()]
                         if os.environ.get("PALLADION_ARTIFACTS") else [])
    if any(scratch == d or d in scratch.parents for d in artifacts):
        shutil.rmtree(scratch)
        ap.error(f"the scratch directory {scratch} is inside the artifacts: set TMPDIR elsewhere")
    print(f"reference: {SCENE} frame {a.frame}: raw frames in {scratch}, removed if the check passes", flush=True)
    result: dict = {"scene": SCENE, "frame": a.frame, "profile": PROFILE, "steps": {}}
    status = None
    with tempfile.TemporaryDirectory(prefix="pldrt-", dir="/tmp") as rt:
        runtime = Path(rt) / "rt"
        runtime.mkdir(mode=0o700)
        env = validation_env()
        env["PALLADION_RUNTIME_DIR"] = str(runtime)
        try:
            status = check(a.frame, scratch, out, env, result)
        except Exception as e:  # the evidence is kept, as for any failure
            result["error"] = f"{type(e).__name__}: {e}"
        finally:
            subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=env, capture_output=True)
            if status != 0:  # the daemon's log names a backend error; the runtime directory goes next
                for log in sorted(runtime.glob("*.log")):
                    try:
                        with log.open("rb") as f:
                            f.seek(max(0, log.stat().st_size - DAEMON_LOG_KEPT_BYTES))
                            (out / f"daemon-{log.name}").write_bytes(f.read())
                    except OSError as e:  # reported beside the check's own failure, never instead of it
                        result.setdefault("log_copy_errors", []).append(f"{log.name}: {e}")
    size = sum(f.stat().st_size for f in out.rglob("*") if f.is_file())
    result["artifact_bytes"] = size
    if size > ARTIFACT_CAP:
        result["error"] = f"the artifacts hold {size} bytes, over the cap of {ARTIFACT_CAP}"
        status = None
    result["pass"] = status == 0
    (out / "reference.json").write_text(json.dumps(result, indent=2) + "\n")
    if status == 0:
        shutil.rmtree(scratch)
    else:
        print(f"reference: FAILED; scratch kept in {scratch}", flush=True)
        for step, r in result["steps"].items():
            if r["status"] != 0:
                print(f"reference: {step} exited {r['status']}: {r.get('stderr', '')}", flush=True)
        if "error" in result:
            print(f"reference: {result['error']}", flush=True)
    return 2 if status is None else status


if __name__ == "__main__":
    sys.exit(main())
