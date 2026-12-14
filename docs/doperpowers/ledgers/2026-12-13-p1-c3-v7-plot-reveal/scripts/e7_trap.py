"""E7 (palladion-cpu): is the unclipped trimmed plot a present defect on trunk? A sampled plot with a pole, revealed by
Create (its reveal is the node's trim, so clips_curve leaves it whole), against the same plot never revealed (clipped).
What the snapshot writes (largest |x|, |y| of the drawn points, float32) and what Tier 0's CPU path draws at 1920x1080.
    PYTHONPATH=<tree>/python python3 e7_trap.py <bin dir> <pld-ir> <outdir>"""
import json, math, struct, subprocess, sys
from pathlib import Path as P
import numpy as np
from palladion import Axes, Create, Scene
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.rate import linear

BIN, PLD, OUT = P(sys.argv[1]), sys.argv[2], P(sys.argv[3]); OUT.mkdir(parents=True, exist_ok=True)
W, H = 1920, 1080
HALF_PI = math.pi / 2
def run(*a): return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True).stdout
def num(v): return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0] if isinstance(v, str) else float(v)

def build(scene, stem):
    w, p = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
    w.write_bytes(scene.to_wire()); run(PLD, "build", w, "-o", p); return p

def render(package, frame, stem):
    pdl, prefix = OUT / f"{stem}.pdl", OUT / stem
    run(BIN / "pld-overlay-pdl", package, "--frame", frame, "--size", f"{W}x{H}", "--out", pdl)
    run(BIN / "pld-tier0", "render", pdl, "--out", prefix, "--frames", "0")
    (raw,) = OUT.glob(f"{stem}_f*_s*.f32")
    rgba = np.fromfile(raw, dtype="<f4").reshape(H, W, 4); raw.unlink(); pdl.unlink()
    return np.round(np.clip(rgba[:, :, :3], 0.0, 1.0) * 255).astype(np.uint8)

def written(package, frame):
    s = json.loads(run(PLD, "snapshot", package, "--frame", frame))
    out = []
    for d in s["overlay"]["steps"][0]["draws"]:
        g = d["geometry"]["value"]
        if "points" in g:
            xs = [abs(num(q["x"])) for q in g["points"]]; ys = [abs(num(q["y"])) for q in g["points"]]
            out.append(dict(points=len(xs), runs=sum(1 for v in g["verbs"] if v == 0), max_abs_x=max(xs), max_abs_y=max(ys),
                            transform=[num(v) for v in d["transform"]["m"]]))
    return out

CASES = {
    "tan sampled (math.tan), discontinuities at +-pi/2": lambda ax: ax.plot(lambda x: math.tan(x), x_range=(-3, 3), discontinuities=[-HALF_PI, HALF_PI], key="plot"),
    "1/x sampled (a branch), discontinuity at 0": lambda ax: ax.plot(lambda x: 1 / x if x != 0 else math.inf, x_range=(-3, 3), discontinuities=[0.0], key="plot"),
    "tan traced, samples=801, discontinuities": lambda ax: ax.plot(np.tan, x_range=(-3, 3), samples=801, discontinuities=[-HALF_PI, HALF_PI], key="plot"),
    "tan traced (the range-form reveal, for comparison)": lambda ax: ax.plot(np.tan, x_range=(-3, 3), key="plot"),
}
frames = {}
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for k, (name, make) in enumerate(CASES.items()):
        ax = Axes(); g = make(ax); s = Scene(fps=60); s.add(g)
        still = build(s, f"t{k}_still")
        ax = Axes(); g = make(ax); s = Scene(fps=60); s.add(g)
        s.timeline = Create(g, rate_func=linear, run_time=1.0, key="reveal")
        rev = build(s, f"t{k}_reveal")
        n = len(run(PLD, "keys", rev).splitlines())
        node = type(g.node).__name__
        print(f"\n== {name}: node {node}; reveal has {n} frames")
        print("  never revealed, frame 0:", json.dumps(written(still, 0)))
        for f in (n // 2, n - 1):
            print(f"  revealed, frame {f}:", json.dumps(written(rev, f)))
        try:
            a = render(still, 0, f"t{k}_still_r"); b = render(rev, n - 1, f"t{k}_rev_r")
        except subprocess.CalledProcessError as e:
            print(f"  NOT DRAWN by the CPU path: {P(e.cmd[0]).name} {' '.join(e.cmd[2:6])} exited {e.returncode}: {(e.stderr or e.stdout).strip()[-700:]}", flush=True)
            for f in (1, n // 4, n // 2):
                try: render(rev, f, f"t{k}_rev_r{f}"); print(f"    frame {f}: drawn")
                except subprocess.CalledProcessError as e2: print(f"    frame {f}: {P(e2.cmd[0]).name} exited {e2.returncode}: {(e2.stderr or e2.stdout).strip()[-300:]}")
            continue
        frames[f"{k}/still"], frames[f"{k}/revealed_last"] = a, b
        d = np.abs(a.astype(int) - b.astype(int)).max(2)
        ys, xs = np.nonzero(d > 8)
        print(f"  picture, whole plot never revealed vs the reveal's last frame: pixels differing by more than 8 codes {int((d > 8).sum())}, any {int((d > 0).sum())}, "
              f"largest code difference {int(d.max())}; ink pixels (code > 127) still {int((a.max(2) > 127).sum())}, revealed {int((b.max(2) > 127).sum())}"
              + (f"; differing pixels span columns {xs.min()}..{xs.max()}, rows {ys.min()}..{ys.max()}" if len(xs) else ""), flush=True)
np.savez_compressed(OUT / "e7_frames.npz", **frames)
