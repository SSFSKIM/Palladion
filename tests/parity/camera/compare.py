"""The 2D camera in pixels (C3 V10): `examples/camera_pixels` rendered on this host and read with
the registered parity measure, compared twice.

    python3 tests/parity/camera/compare.py --out DIR [--renderer gpu|cpu] [--keep FRAMES]

It builds two packages, each through a daemon that this script starts in a private runtime
directory and stops at the end: the example (the camera) and its no-camera twin
(`twin.py`). It renders each registered frame (`registered.FRAMES`) of both at
1920 x 1080 and reads one quantity per colour with `measure.read`. Then it compares:

- camera against Manim: each reading against the pinned Manim's reading of the same frame
  (`tests/parity/goldens/v10_camera.json`, committed numbers), by `measure.agree`;
- camera against twin: each reading against the twin's, rendered here, by the same rule.

A quantity read on one side and not the other disagrees.

`--renderer gpu` (the default) renders with the daemon (`palladion frame`, the preview preset:
Metal on macOS, Vulkan on Linux). `--renderer cpu` evaluates the frame's overlay
(`pld-overlay-pdl`) and draws it with Tier 0's CPU path (`pld-tier0`), which needs no device.

With the GPU, the example's package is made by running it as the `examples` gate job does (its
SUPPORTED line, every artifact, at the line's small size), timed: that is the scene's cost on
that job on this host, and its frame manifest names the device. DIR receives `camera.json`
(every reading, each verdict, the worst difference in pixels, the device, and that run's
seconds) and `previews/`, each registered frame at a quarter size
(480 x 270, box-averaged) for a reader to look at. The raw frames stay in a scratch directory,
which is removed when the run passes and kept, its path printed, when it does not. `--keep`
also copies them to FRAMES. Exit 0 when every comparison agrees.
"""

from __future__ import annotations

import argparse
import base64
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path[:0] = [str(HERE), str(HERE.parent)]
import measure  # noqa: E402
import registered  # noqa: E402

BIN = ROOT / "build" / "release" / "bin"
GOLDEN = HERE.parent / "goldens" / "v10_camera.json"
SIZE = f"{measure.WIDTH}x{measure.HEIGHT}"
KEYS = ("x", "y", "width", "height", "plateau", "level")


def manim_readings() -> dict[int, list]:
    """Each registered frame's readings by the pinned Manim, per colour (dicts, or None)."""
    doc = json.loads(GOLDEN.read_text())
    out = {}
    for case in doc["cases"]:
        row = []
        for v in case["readings"]:
            if v is None:
                row.append(None)
                continue
            a = np.frombuffer(base64.b64decode(v["f64le"]), "<f8")
            r = dict(zip(KEYS, (float(x) for x in a)))
            r["level"] = None if np.isnan(r["level"]) else r["level"]
            row.append(r)
        out[case["frame"]] = row
    return out


def build(script: Path, out: Path, env: dict, *flags: str) -> Path:
    p = subprocess.run([sys.executable, str(script), *(flags or ("--build",)), "--out", str(out)], cwd=ROOT, env=env,
                       capture_output=True, text=True)
    if p.returncode != 0:
        raise SystemExit(f"camera: {script.relative_to(ROOT)} {' '.join(flags or ('--build',))} exited "
                         f"{p.returncode}:\n{p.stderr[-3000:]}")
    (package,) = out.glob("*.pldn")
    return package


def as_examples_runs_it(env: dict, scratch: Path) -> tuple[Path, dict]:
    """The example run as the `examples` gate job runs it (its line in examples/SUPPORTED, every
    artifact), timed on the warm daemon the twin's build started: its cost on this host. Its
    package is the one compared (a package does not depend on the size it is drawn at), and its
    frame manifest names the device that drew it."""
    script = ROOT / "examples/camera_pixels/scene.py"
    line = next(ln.split("#", 1)[0].split() for ln in (ROOT / "examples/SUPPORTED").read_text().splitlines()
                if ln.split("#", 1)[0].split()[:1] == ["camera_pixels"])
    t0 = time.perf_counter()
    package = build(script, scratch / "camera", env, "--all", "--preset", "preview", *line[1:])
    seconds = time.perf_counter() - t0
    manifest = json.loads((scratch / "camera" / "frames.json").read_text())
    return package, {"flags": line[1:], "seconds": round(seconds, 2), "frames": len(manifest["frames"]),
                     "device": manifest["device"]}


def render_gpu(package: Path, frame: int, png: Path, env: dict) -> dict:
    """By the present renderer, which pld-tier0 is the CPU's side of."""
    env = {**env, "PALLADION_FRAME_PATH": "present"}
    p = subprocess.run([str(BIN / "palladion"), "frame", str(package), "--preset", "preview", "--size", SIZE,
                        "--frame", str(frame), "--png", str(png), "--no-cache"], cwd="/", env=env,
                       capture_output=True, text=True)
    if p.returncode != 0:
        raise SystemExit(f"camera: palladion frame {frame} exited {p.returncode}: {p.stderr.strip()[-2000:]}")
    reply = json.loads(p.stdout)
    if reply.get("index") != frame or reply.get("source") != "rendered":
        raise SystemExit(f"camera: palladion frame {frame} replied {reply}: not frame {frame} rendered")
    return reply


def render_cpu(package: Path, frame: int, png: Path, env: dict) -> dict:
    pdl, prefix = png.with_suffix(".pdl"), png.with_suffix("")
    for cmd in ([str(BIN / "pld-overlay-pdl"), str(package), "--frame", str(frame), "--size", SIZE, "--out", str(pdl)],
                [str(BIN / "pld-tier0"), "render", str(pdl), "--out", str(prefix), "--frames", "0"]):
        p = subprocess.run(cmd, env=env, capture_output=True, text=True)
        if p.returncode != 0:
            raise SystemExit(f"camera: {Path(cmd[0]).name} exited {p.returncode}: {p.stderr.strip()[-2000:]}")
    (raw,) = png.parent.glob(f"{prefix.name}_f*_s*.f32")
    rgba = np.fromfile(raw, dtype="<f4").reshape(measure.HEIGHT, measure.WIDTH, 4)
    measure.write_png(png, np.round(np.clip(rgba[:, :, :3], 0.0, 1.0) * 255).astype(np.uint8))  # over black: opaque
    raw.unlink()
    pdl.unlink()
    return {"index": frame, "source": "tier0-cpu"}


def read(png: Path) -> list:
    frame = measure.read_png(png)
    return [measure.read(frame, c) for c in registered.COLOURS]


def preview(png: Path, out: Path) -> None:
    f = measure.read_png(png)[:, :, :3].astype(np.float64)
    small = f.reshape(measure.HEIGHT // 4, 4, measure.WIDTH // 4, 4, 3).mean(axis=(1, 3))
    measure.write_png(out, np.round(small).astype(np.uint8))


def verdict(ours, theirs) -> dict:
    if ours is None or theirs is None:
        return {"agree": ours is None and theirs is None, "worst_px": None}
    return {"agree": measure.agree(ours, theirs), "worst_px": round(measure.worst(ours, theirs), 4)}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--renderer", choices=("gpu", "cpu"), default="gpu")
    ap.add_argument("--keep")
    a = ap.parse_args()
    out = Path(a.out).resolve()
    (out / "previews").mkdir(parents=True, exist_ok=True)
    manim = manim_readings()
    if sorted(manim) != sorted(registered.FRAMES):
        raise SystemExit(f"camera: the golden's frames {sorted(manim)} are not the registered {sorted(registered.FRAMES)}")
    # /tmp, not $TMPDIR: the daemon's socket path must stay short (macOS allows 104 bytes).
    scratch = Path(tempfile.mkdtemp(prefix="pld-v10cam-", dir="/tmp"))
    runtime = scratch / "rt"
    runtime.mkdir(mode=0o700)
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(scratch / "cache")}
    print(f"camera: scratch {scratch} ({a.renderer})", flush=True)
    ok = False
    try:
        # The twin first: its build starts the daemon, so the example's timed run meets a warm one,
        # as in the examples job, where every listed scene shares one daemon.
        twin = build(HERE / "twin.py", scratch / "twin", env)
        if a.renderer == "gpu":
            camera, examples = as_examples_runs_it(env, scratch)
        else:  # no device: built only
            camera, examples = build(ROOT / "examples/camera_pixels/scene.py", scratch / "camera", env), None
        packages = {"camera": camera, "twin": twin}
        render = render_gpu if a.renderer == "gpu" else render_cpu
        frames = {}
        for side, package in packages.items():
            for k in registered.FRAMES:
                png = scratch / f"{side}-{k:04d}.png"
                render(package, k, png, env)
                frames[side, k] = read(png)
                preview(png, out / "previews" / f"{side}-{k:04d}.png")
        rows, ok = [], True
        for k, what in registered.FRAMES.items():
            row = {"frame": k, "what": what, "quantities": []}
            for i, colour in enumerate(registered.COLOURS):
                cam, twin, man = frames["camera", k][i], frames["twin", k][i], manim[k][i]
                q = {"colour": colour, "camera": cam, "twin": twin, "manim": man,
                     "camera_vs_manim": verdict(cam, man), "camera_vs_twin": verdict(cam, twin)}
                ok &= q["camera_vs_manim"]["agree"] and q["camera_vs_twin"]["agree"]
                row["quantities"].append(q)
                print(f"camera: frame {k:3d} ({what}), {colour:5s}: vs manim "
                      f"{'agree' if q['camera_vs_manim']['agree'] else 'DIFFER'} ({q['camera_vs_manim']['worst_px']} px), "
                      f"vs twin {'agree' if q['camera_vs_twin']['agree'] else 'DIFFER'} "
                      f"({q['camera_vs_twin']['worst_px']} px)", flush=True)
            rows.append(row)
        (out / "camera.json").write_text(json.dumps({
            "host": os.environ.get("PALLADION_GATE_HOST"), "renderer": a.renderer, "size": SIZE,
            "device": examples["device"] if examples else "tier0-cpu", "examples": examples, "tolerance_px": measure.TOLERANCE / measure.PIXEL,
            "agree": ok, "frames": rows}, indent=1) + "\n")
        if a.keep:
            keep = Path(a.keep)
            keep.mkdir(parents=True, exist_ok=True)
            for png in scratch.glob("*.png"):
                shutil.copy(png, keep / png.name)
        print(f"camera: {'every comparison agrees' if ok else 'FAILED: a comparison disagrees'}", flush=True)
    finally:
        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=env, capture_output=True)
        if ok:
            shutil.rmtree(scratch)
        else:
            print(f"camera: frames kept in {scratch}", flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
