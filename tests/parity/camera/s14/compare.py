"""The camera on an owner scene (C3 V10, head 2): `S14_P14Solve` translated (`scene.py`), drawn on
this host, and read against the pinned Manim by the comparison registered before any Palladion
frame existed (`registration.json`; the ledger's section "The camera on an owner scene").

    python3 tests/parity/camera/s14/compare.py --out DIR [--renderer gpu|cpu] [--keep FRAMES] [--full]

What it builds is the registered fallback, the comparison cut to the stretch (`scene.py`'s
docstring says why): calls 18 to 22, from the state at call 18's end authored directly. `--full`
builds the whole translation instead (it builds since K3 2b set a `Tex` as a paragraph). It builds the package through a daemon that this script starts in a private
runtime directory and stops at the end, renders each of the 94 registered frames at 1920 x 1080
(a registered (call, offset) is the solved start of that call plus the offset, and `scene.py`
checks before it builds that every call it makes takes the frames the release's own clock gives
it, `timeline.json`), and reads
each registered quantity with the registered measurement (`tests/parity/measure.py`) in its
registered window, against Manim's reading in `registration.json`, by `A3` (`measure.agree`).
A quantity read on one side and not the other disagrees. The two criteria:

- the corner dot, in all 94 frames;
- the three dots, in the 63 frames where Manim's frame holds all three.

A second package plays the script's own two camera lines (`scene.py --own-camera`), which go between the same
views at this engine's pace: it is read by the same measure where the two paces agree, before, at the
start of and after each zoom (`OWN`).

`--renderer gpu` (the default) renders with the daemon (`palladion frame`, the preview preset:
Metal on macOS, Vulkan on Linux), after building the package as a scene run is timed: every
artifact (`--all --preset preview`) at 640 x 360, on a daemon an earlier build warmed; its
seconds and its frame manifest's device are recorded. `--renderer cpu` evaluates each frame's
overlay (`pld-overlay-pdl`) and draws it with Tier 0's CPU path (`pld-tier0`), which needs no
device.

DIR receives `s14.json` (every reading, each verdict, each criterion with its count and worst
difference in pixels, the device, the timing) and `previews/`, each registered frame at a
quarter size (480 x 270, box-averaged). Raw frames stay in a scratch directory, removed when
the run passes and kept, its path printed, when it does not; `--keep` also copies them to
FRAMES. Exit 0 when both criteria hold in every registered frame.
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
sys.path[:0] = [str(HERE.parents[1]), str(HERE.parent)]
import measure  # noqa: E402

_spec = importlib.util.spec_from_file_location("camera_compare", HERE.parent / "compare.py")
_head1 = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_head1)
preview, render_cpu, render_gpu = _head1.preview, _head1.render_cpu, _head1.render_gpu  # head 1's renderers
_spec = importlib.util.spec_from_file_location("s14_scene", HERE / "scene.py")
S = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(S)  # its timeline functions only: building happens in its own process

BIN = ROOT / "build" / "release" / "bin"
REGISTRATION = HERE / "registration.json"
SCENE = HERE / "scene.py"
CRITERIA = {"corner dot": 94, "three dots": 63}  # registered frames each quantity is read in
OWN = (909, 910, 958, 987, 988, 1030)  # of these, those where the script's own zooms stand still, begin or have ended


def build(out: Path, env: dict, full: bool, *flags: str) -> Path:
    flags = (("--full",) if full else ()) + (flags or ("--build",))
    p = subprocess.run([sys.executable, str(SCENE), *flags, "--out", str(out)], cwd=ROOT, env=env,
                       capture_output=True, text=True)
    if p.returncode != 0:
        raise SystemExit(f"s14: scene.py {' '.join(flags)} exited {p.returncode}:\n{p.stderr[-4000:]}")
    (package,) = out.glob("*.pldn")
    return package


def timed_run(env: dict, scratch: Path, full: bool) -> dict:
    """The scene run as a scene run is (every artifact, the preview preset, 640 x 360) on the
    warm daemon the package's build started: its cost on this host, and the device."""
    t0 = time.perf_counter()
    build(scratch / "timed", env, full, "--all", "--preset", "preview", "--size", "640x360")
    seconds = time.perf_counter() - t0
    manifest = json.loads((scratch / "timed" / "frames.json").read_text())
    return {"flags": ["--all", "--preset", "preview", "--size", "640x360"], "seconds": round(seconds, 2),
            "frames": len(manifest["frames"]), "device": manifest["device"]}


def verdict(ours, theirs) -> dict:
    if ours is None or theirs is None:
        return {"agree": ours is None and theirs is None, "worst_px": None}
    return {"agree": measure.agree(ours, theirs), "worst_px": round(measure.worst(ours, theirs), 4)}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--renderer", choices=("gpu", "cpu"), default="gpu")
    ap.add_argument("--keep")
    ap.add_argument("--full", action="store_true",
                    help="the whole translation (its problem statement a Tex paragraph since K3 2b), "
                         "in place of the registered fallback cut to the stretch")
    a = ap.parse_args()
    out = Path(a.out).resolve()
    (out / "previews").mkdir(parents=True, exist_ok=True)
    reg = json.loads(REGISTRATION.read_text())
    frames = reg["frames"]
    counts = {name: sum(1 for f in frames for q in f["quantities"] if q["name"] == name) for name in CRITERIA}
    if len(frames) != 94 or counts != CRITERIA:
        raise SystemExit(f"s14: registration.json holds {len(frames)} frames and {counts}, not 94 and {CRITERIA}")
    # /tmp, not $TMPDIR: the daemon's socket path must stay short (macOS allows 104 bytes).
    scratch = Path(tempfile.mkdtemp(prefix="pld-v10s14-", dir="/tmp"))
    runtime = scratch / "rt"
    runtime.mkdir(mode=0o700)
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(scratch / "cache")}
    print(f"s14: scratch {scratch} ({a.renderer})", flush=True)
    ok = False
    try:
        t0 = time.perf_counter()
        package = build(scratch / "pkg", env, a.full)
        built = round(time.perf_counter() - t0, 2)
        timing = timed_run(env, scratch, a.full) if a.renderer == "gpu" else None
        # A registered (call, offset) is the solved start of the call plus the offset; the scene
        # checked at its build that every call it makes takes the release's frames.
        first = 0 if a.full else S.STRETCH[0]
        starts = [0]
        for _, n in S.manim_calls():
            starts.append(starts[-1] + n)
        index = {f["absolute"]: starts[f["call"]] - starts[first] + f["offset"] for f in frames}
        assert all(starts[f["call"]] + f["offset"] == f["absolute"] for f in frames)
        assert all(first <= f["call"] < S.STRETCH[1] for f in frames)
        render = render_gpu if a.renderer == "gpu" else render_cpu
        rows = []
        tally = {name: {"agree": 0, "of": 0, "worst_px": 0.0, "differ": []} for name in CRITERIA}
        for f in frames:
            png = scratch / f"s14-{f['absolute']:04d}.png"
            render(package, index[f["absolute"]], png, env)
            frame = measure.read_png(png)
            preview(png, out / "previews" / png.name)
            row = {**{k: f[k] for k in ("call", "offset", "absolute")}, "ours": index[f["absolute"]]}
            row["quantities"] = []
            for q in f["quantities"]:
                ours = measure.read(frame, tuple(q["colour"]), window=q["window"])
                v = verdict(ours, q["manim"])
                t = tally[q["name"]]
                t["of"] += 1
                t["agree"] += v["agree"]
                if v["worst_px"] is not None:
                    t["worst_px"] = max(t["worst_px"], v["worst_px"])
                if not v["agree"]:
                    t["differ"].append(f["absolute"])
                row["quantities"].append({"name": q["name"], "ours": ours, "manim": q["manim"], **v})
                print(f"s14: frame {f['absolute']} (call {f['call']}, offset {f['offset']:2d}), {q['name']:10s}: "
                      f"{'agree' if v['agree'] else 'DIFFER'} ({v['worst_px']} px)", flush=True)
            rows.append(row)
        package = build(scratch / "own", env, a.full, "--own-camera", "--build")
        own = []
        for f in (f for f in frames if f["absolute"] in OWN):
            png = scratch / f"s14-own-{f['absolute']:04d}.png"
            render(package, index[f["absolute"]], png, env)
            frame = measure.read_png(png)
            for q in f["quantities"]:
                v = verdict(measure.read(frame, tuple(q["colour"]), window=q["window"]), q["manim"])
                own.append({"absolute": f["absolute"], "name": q["name"], **v})
                print(f"s14: the script's own camera, frame {f['absolute']}, {q['name']:10s}: "
                      f"{'agree' if v['agree'] else 'DIFFER'} ({v['worst_px']} px)", flush=True)
        ok = all(t["agree"] == t["of"] == CRITERIA[name] for name, t in tally.items()) and len(
            {v["absolute"] for v in own}) == len(OWN) and all(v["agree"] for v in own)
        (out / "s14.json").write_text(json.dumps({
            "host": os.environ.get("PALLADION_GATE_HOST"), "renderer": a.renderer,
            "scene": "whole translation" if a.full else "registered fallback: cut to the stretch, calls 18 to 22", "size": f"{measure.WIDTH}x{measure.HEIGHT}",
            "device": timing["device"] if timing else "tier0-cpu", "build_seconds": built, "timed_run": timing,
            "tolerance_px": measure.TOLERANCE / measure.PIXEL, "criteria": tally, "own_camera": own, "agree": ok, "frames": rows},
            indent=1) + "\n")
        for name, t in tally.items():
            print(f"s14: {name}: {t['agree']} of {t['of']} agree, worst {t['worst_px']} px"
                  + (f"; differ at {t['differ']}" if t["differ"] else ""), flush=True)
        if a.keep:
            keep = Path(a.keep)
            keep.mkdir(parents=True, exist_ok=True)
            for png in scratch.glob("*.png"):
                shutil.copy(png, keep / png.name)
        print(f"s14: {'every comparison agrees' if ok else 'FAILED: a comparison disagrees'}", flush=True)
    finally:
        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=env, capture_output=True)
        if ok:
            shutil.rmtree(scratch)
        else:
            print(f"s14: frames kept in {scratch}", flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
