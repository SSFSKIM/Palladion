"""M2's cost rows (C3 V7): a plot's sampling and clip, timed through `pld-ir`, before and
after, on core-SDK nodes only (a core ParametricCurve), so the same script times any tree
whose SDK and `pld-ir` it is given: the trunk the slot contains as "before", the slot's
head as "after". Not a test (pytest does not collect it); it prints one row a line.

    PYTHONPATH=<tree>/python python3 bench_plot.py --pld-ir <tree>/build/release/cpp/ir/pld-ir [--runs 5]

What is timed. A static curve is sampled once, at the first frame, so a time through
`pld-ir keys` holds the process start. To leave it out, a row's curve reads the scene's
time (1e-300 times it, which moves no sample), so it is sampled again at every frame,
and a row's cost per frame is the difference between `keys` over 1 + F frames and over 1
frame, over F: sampling, the clip ("after" only), the snapshot and its key. Each of the
two is the best of `--runs`.

The "beside a mover" rows also print, where asked, the whole frame through the renderer and
the clip's own time with its share of each. --palladion <tree>/build/release/bin/palladion
times `palladion render --no-reuse` (every frame rendered, the frame cache off) over 1 + F
frames less 1 frame, over F, the daemon started before and untimed; the render writes each
frame's raw RGBA (no flag leaves it out), to /dev/shm where there is one. The daemon's
presets all render 1 shutter step, so the 8-step rows have no whole frame. It needs a GPU:
the CPU build machine has no Vulkan device. --scene-test <pld_eval_scene_test> runs
curve_clip_test.cpp's DISABLED_TheClipsTimePerCall for the clip's time per call on the same
plots (entered once a frame: AStaticPlotIsCutOnceAFrame); clip_curve is the same function
under the move, so a head's binary serves any tree. The refusal row cannot leave the process out (a refused
curve has no second frame): it is the refused snapshot's time less a trivial scene's.

What is checked, untimed, before a row is timed: one snapshot of its first frame must
draw the row's curves, each a stroke with a segment to draw (a pole plot cut to nothing,
or a workload short of a curve, stops the run). A curve the tree refuses there
(PLOT_UNRESOLVED: "before" samples tan at zoom 16 to a depth it cannot resolve) is timed
as a refusal row instead, and the run goes on; any other failure stops it. Every timed
invocation of a refusal row must refuse with PLOT_UNRESOLVED: a success or a crash there
stops the run.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import re
import shutil
import subprocess
import tempfile
import time

import numpy as np

from palladion import expr as X
from palladion.core import Group, ParametricCurve, Scene

FRAMES = 20


def curve(fn, t_range, zoom: float = 1.0, varies: bool = True) -> Group:
    """A stroked curve under a group scaled by `zoom`; reading time (by a term that moves
    no sample) where `varies`, so each frame samples it anew."""
    drift = X.time() * 1e-300 if varies else 0.0

    def traced(t):
        x, y = fn(t)
        return x, y + drift

    c = ParametricCurve(traced, t_range)
    c.stroke_width = 0.04
    c.stroke_opacity = 1.0
    g = Group(c)
    g.scale = (zoom, zoom, 1.0)
    return g


def build(scene: Scene, d: str, name: str) -> str:
    wire, pldn = os.path.join(d, name + ".wire"), os.path.join(d, name + ".pldn")
    scene.write_wire(wire)
    subprocess.run([PLD_IR, "build", wire, "-o", pldn], check=True, capture_output=True)
    return pldn


def refused(p: subprocess.CompletedProcess) -> bool:
    """A refusal of an unresolved curve: pld-ir's error status with PLOT_UNRESOLVED."""
    return p.returncode == 1 and "PLOT_UNRESOLVED" in p.stderr


def drawn_strokes(snapshot) -> int:
    """The stroke draws in a snapshot's JSON (pld-ir's dump: a union as {"type", "value"})
    whose inline path has a segment to draw (a verb other than MoveTo, which is 0)."""
    found = 0

    def walk(v) -> None:
        nonlocal found
        if isinstance(v, dict):
            if v.get("_type") == "Draw2D":
                path = (v.get("geometry") or {}).get("value") or {}
                found += bool(v.get("stroke")) and any(x != 0 for x in path.get("verbs", []))
                return
            for x in v.values():
                walk(x)
        elif isinstance(v, list):
            for x in v:
                walk(x)

    walk(snapshot)
    return found


def draws(pldn: str, strokes: int) -> bool:
    """Untimed: whether frame 0 draws `strokes` stroked curves with a segment each (True),
    or refuses a curve with PLOT_UNRESOLVED (False). Anything else stops the run."""
    p = subprocess.run([PLD_IR, "snapshot", pldn, "--frame", "0"], capture_output=True, text=True)
    if refused(p):
        return False
    if p.returncode != 0:
        raise RuntimeError(f"snapshot of {pldn}: status {p.returncode}: {p.stderr[:400]}")
    n = drawn_strokes(json.loads(p.stdout))
    if n != strokes:
        raise RuntimeError(f"snapshot of {pldn}: {n} stroked paths with a segment to draw, expected {strokes}")
    return True


def best(cmd: list[str], runs: int, refusal: bool = False) -> float:
    """The best time of `runs` invocations, each of which must succeed, or, for a
    `refusal`, refuse with PLOT_UNRESOLVED."""
    times = []
    for _ in range(runs):
        t = time.perf_counter()
        p = subprocess.run(cmd, capture_output=True, text=True)
        times.append(time.perf_counter() - t)
        if refusal and not refused(p):
            raise RuntimeError(f"{cmd}: expected a PLOT_UNRESOLVED refusal, got status {p.returncode}: "
                               f"{p.stderr[:400]}")
        if not refusal and p.returncode != 0:
            raise RuntimeError(f"{cmd}: {p.stderr[:400]}")
    return min(times) * 1000


def per_frame(pldn: str, runs: int, steps: int = 1) -> float:
    one = best([PLD_IR, "keys", pldn, "--frames", "0:1", "--steps", str(steps)], runs)
    many = best([PLD_IR, "keys", pldn, "--frames", f"0:{1 + FRAMES}", "--steps", str(steps)], runs)
    return (many - one) / FRAMES


def row(name: str, ms: float, note: str = "") -> None:
    utc = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
    print(f"{utc}  load {os.getloadavg()[0]:5.2f}  {name:<44} {ms:9.3f} ms  {note}", flush=True)


def clip_times(scene_test: str) -> dict[str, float]:
    """The clip's best time per call (us) on each "beside a mover" plot, by name."""
    p = subprocess.run([scene_test, "--gtest_also_run_disabled_tests",
                        "--gtest_filter=CurveClip.DISABLED_TheClipsTimePerCall"], capture_output=True, text=True)
    if p.returncode != 0:
        raise RuntimeError(f"{scene_test}: status {p.returncode}: {p.stdout[-400:]}{p.stderr[-400:]}")
    found = {m.group(1).strip(): float(m.group(2))
             for m in re.finditer(r"^CLIP (.+?)\s+\d+ segments in,\s+\d+ out, best\s+([\d.]+) us", p.stdout, re.M)}
    if not found:
        raise RuntimeError(f"{scene_test}: no CLIP line (does it hold DISABLED_TheClipsTimePerCall?)")
    return found


def whole_frame(palladion: str, pldn: str, runs: int, out: str) -> float:
    """The whole frame through the renderer, per frame (ms): `palladion render --no-reuse`
    over 1 + F frames less over 1 frame, over F."""
    def render(frames: str) -> list[str]:
        return [palladion, "render", pldn, "--frames", frames, "--no-reuse", "--out", out]
    one = best(render("0"), runs)
    many = best(render(f"0-{FRAMES}"), runs)
    return (many - one) / FRAMES


def raw_write_ms(out: str, runs: int) -> float:
    """Writing one 1920x1080 RGBA8 frame (as `palladion render` writes each frame, a file of
    its own) into `out`, per frame (ms): F files, best of `runs`, the files removed after."""
    frame = bytes(1920 * 1080 * 4)
    times = []
    for _ in range(runs):
        names = [os.path.join(out, f"raw{k}.rgba") for k in range(FRAMES)]
        t = time.perf_counter()
        for name in names:
            with open(name, "wb") as f:
                f.write(frame)
        times.append(time.perf_counter() - t)
        for name in names:
            os.remove(name)
    return min(times) * 1000 / FRAMES


def refusal_ms(pldn: str, trivial: str, runs: int) -> float:
    """A refused snapshot's time less a trivial scene's (the process left out)."""
    return best([PLD_IR, "snapshot", pldn, "--frame", "0"], runs, refusal=True) - \
        best([PLD_IR, "snapshot", trivial, "--frame", "0"], runs)


def timed(name: str, pldn: str, strokes: int, trivial: str, runs: int, steps: int = 1,
          whole: float | None = None, clip_us: float | None = None) -> None:
    """A per-frame row, or a refusal row where the tree refuses the curve. `whole` (a whole
    frame's ms through the renderer) and `clip_us` (the clip's time per call, once a frame)
    are printed beside the evaluator's frame time, with the clip's share of each."""
    if not draws(pldn, strokes):
        row(f"{name}, refused", refusal_ms(pldn, trivial, runs), "refused (PLOT_UNRESOLVED)")
        return
    ms = per_frame(pldn, runs, steps)
    notes = []
    if whole is not None:
        notes.append(f"whole frame {whole:.3f} ms")
    if clip_us is not None:
        notes.append(f"clip {clip_us:.1f} us a call, {100 * clip_us / 1000 / ms:.1f}% of the evaluator's frame"
                     + (f", {100 * clip_us / 1000 / whole:.1f}% of the whole frame" if whole else ""))
    row(f"{name}, per frame", ms, "; ".join(notes))


def beside_rows(beside: dict, frames_out: str, trivial: str, clips: dict, a, d: str) -> None:
    """The "beside a mover" rows: each plot's evaluator frame time at 1 and 8 steps, with
    the whole frame (1 step) and the clip's time and shares where asked."""
    for name, (fn, rng, zoom) in beside.items():
        s = Scene(fps=60)
        s.beat(1.0)  # 60 frames: the renderer renders only the scene's own
        mover = curve(lambda t: (t, 0.0 * t), (0.0, 0.5), varies=False)
        mover.translation = (X.time() * 0.1, 0.0, 0.0)
        s.add(curve(fn, rng, zoom, varies=False), mover)
        pldn = build(s, d, "beside")
        for steps in (1, 8):
            whole = None
            if a.palladion and steps == 1 and draws(pldn, 2):
                whole = whole_frame(a.palladion, pldn, a.runs, frames_out)
            timed(f"static {name} beside a mover, {steps} step{'s' if steps > 1 else ''}", pldn, 2, trivial,
                  a.runs, steps, whole, clips.get(name))


def main() -> int:
    global PLD_IR
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", required=True)
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--palladion", help="the native CLI, for the whole frame through the renderer (a GPU host)")
    ap.add_argument("--scene-test", help="a pld_eval_scene_test holding DISABLED_TheClipsTimePerCall")
    a = ap.parse_args()
    PLD_IR = a.pld_ir
    clips = clip_times(a.scene_test) if a.scene_test else {}
    if a.palladion:
        subprocess.run([a.palladion, "daemon", "start", "--wait", "60"], check=True, capture_output=True)
    poles = {
        "tan [-3, 3]": (lambda t: (t, np.tan(t)), (-3.0, 3.0)),
        "1/x [-3, 3]": (lambda t: (t, 1.0 / t), (-3.0, 3.0)),
        "x tan x [-7, 7]": (lambda t: (t, t * np.tan(t)), (-7.0, 7.0)),
    }
    with tempfile.TemporaryDirectory() as d:
        # A trivial scene: what a refusal row leaves out (the process).
        s = Scene(fps=60)
        s.add(curve(lambda t: (t, t), (0.0, 1.0), varies=False))
        trivial = build(s, d, "trivial")
        if not draws(trivial, 1):
            raise RuntimeError("the trivial scene is refused")
        # The pole table: a sampling (and its clip) per frame, at three zooms.
        for name, (fn, rng) in poles.items():
            for zoom in (1, 16, 1000):
                s = Scene(fps=60)
                s.add(curve(fn, rng, zoom))
                timed(f"pole {name} zoom {zoom}", build(s, d, "pole"), 1, trivial, a.runs)
        # One re-sample of an ordinary plot.
        s = Scene(fps=60)
        s.add(curve(lambda t: (t, np.sin(t)), (-7.0, 7.0)))
        timed("ordinary sin [-7, 7], a re-sample", build(s, d, "sin"), 1, trivial, a.runs)
        # The plot workload's frame time with the clip: K1's two functions and k sin x (k
        # a runtime input), static, so each frame is the clip, the snapshot and its key.
        s = Scene(fps=60)
        k = s.runtime_input("k", 0.5, min=0.0, max=1.0, label="k")
        s.add(curve(lambda t: (t, np.tan(t)), (-3.0, 3.0), varies=False),
              curve(lambda t: (t, t * np.sin(t)), (0.0, 100.0), varies=False),
              curve(lambda t: (t, k * np.sin(t)), (0.0, 2 * math.pi), varies=False))
        timed("workload tan, t sin t, k sin x", build(s, d, "workload"), 3, trivial, a.runs)
        # A static pole plot, cut by the box where the tree clips, beside a node that moves
        # (its translation reads time), so a frame's shutter steps do not collapse to one:
        # the frame time at 1 and at 8 steps; a long plot (tan on [-50, 50]) and one mostly
        # outside the box (1/x at zoom 1000) beside it.
        # The clip's own time per call on these plots: curve_clip_test.cpp's
        # DISABLED_TheClipsTimePerCall, which prints it beside the segments in and out.
        beside = {
            "1/x [-3, 3]": (lambda t: (t, 1.0 / t), (-3.0, 3.0), 1.0),
            "tan [-50, 50]": (lambda t: (t, np.tan(t)), (-50.0, 50.0), 1.0),
            "1/x [-3, 3] zoom 1000": (lambda t: (t, 1.0 / t), (-3.0, 3.0), 1000.0),
        }
        frames_out = tempfile.mkdtemp(dir="/dev/shm" if os.path.isdir("/dev/shm") else d)
        try:
            # What writing the raw frames costs, which the whole-frame figure holds: a
            # 1080p RGBA8 frame written to the same place, and (on a GPU host) a trivial
            # scene through the renderer, an upper bound on it with the render included.
            row("write a raw 1080p frame, per frame", raw_write_ms(frames_out, a.runs), frames_out.rsplit("/", 1)[0])
            if a.palladion:
                s = Scene(fps=60)
                s.beat(1.0)
                s.add(curve(lambda t: (t, t), (0.0, 1.0), varies=False))
                row("trivial scene through the renderer, per frame",
                    whole_frame(a.palladion, build(s, d, "trivial60"), a.runs, frames_out), "write included")
            beside_rows(beside, frames_out, trivial, clips, a, d)
        finally:
            shutil.rmtree(frames_out, ignore_errors=True)
        # The antiderivative's sampling, without the process: the integral of k u^2 from 0
        # to x as 50 trapezoids, its k reading time so each frame samples it anew.
        k = 1.0 + X.time() * 1e-300

        def integral(t):
            h = t / 50.0
            f = [k * (i * h) * (i * h) for i in range(51)]
            return t, h * (sum(f[1:50]) + 0.5 * (f[0] + f[50]))

        s = Scene(fps=60)
        s.add(curve(integral, (-3.0, 3.0), varies=False))
        timed("antiderivative (50 trapezoids)", build(s, d, "integral"), 1, trivial, a.runs)
        # The time to refuse a curve that fails in one narrow stretch (sin 1/x near 0), the
        # process included, less a trivial scene's (a refused curve has no second frame).
        s = Scene(fps=60)
        s.add(curve(lambda t: (t, np.sin(1.0 / t)), (-1.0, 1.0), varies=False))
        unresolved = build(s, d, "refused")
        if draws(unresolved, 1):
            raise RuntimeError("sin(1/x) on [-1, 1] resolved: the refusal row has nothing to time")
        row("refuse sin(1/x) [-1, 1], less a trivial scene", refusal_ms(unresolved, trivial, a.runs), "refused")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
