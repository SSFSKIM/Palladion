"""The engine on T5's shape with each cap style, against release_t5_caps.py's frames: a Line (-3, -1) to (2, 1),
stroke width 20, trim_start 0.25 set on its node (V5's rule: Create moves the end and keeps the author's start),
then Create(linear, 1 s) and a 0.1 s Wait, 60 fps, 1920x1080, rendered by pld-overlay-pdl and pld-tier0.
Prints per frame the lit pixel count (any channel > 8), the lit box, and against the release's frame the pixels
differing by more than 8 codes and the largest difference.
    tools/env python3 -B engine_t5_caps.py <tree> <release dir> <out> <label>"""
import subprocess, sys
from pathlib import Path
import numpy as np
TREE, REL, OUT, LABEL = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]), sys.argv[4]
OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(TREE / "python"))
from palladion import Create, Line, Scene, Sequential, Wait, WHITE
from palladion.core.nodes import CAPS
from palladion.rate import linear
BIN, PLD = TREE / "build/release/bin", TREE / "build/release/cpp/ir/pld-ir"
W, H = 1920, 1080

def run(*a):
    return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True)

def render(package, frame, stem):
    pdl, prefix = OUT / f"{stem}.pdl", OUT / stem
    run(BIN / "pld-overlay-pdl", package, "--frame", frame, "--size", f"{W}x{H}", "--out", pdl)
    run(BIN / "pld-tier0", "render", pdl, "--out", prefix, "--frames", "0")
    (raw,) = OUT.glob(f"{stem}_f*_s*.f32")
    rgba = np.fromfile(raw, dtype="<f4").reshape(H, W, 4); raw.unlink(); pdl.unlink()
    return np.round(np.clip(rgba[:, :, :3], 0.0, 1.0) * 255).astype(np.uint8)

for cap in ("butt", "round", "square"):
    g = Line((-3.0, -1.0, 0.0), (2.0, 1.0, 0.0), color=WHITE, stroke_width=20, key="subj")
    g.node.trim_start = 0.25
    g.node.cap = CAPS[cap]
    s = Scene(fps=60)
    s.timeline = Sequential(Create(g, rate_func=linear, run_time=1.0), Wait(0.1))
    w, p = OUT / f"{cap}.wire", OUT / f"{cap}.pldn"
    w.write_bytes(s.to_wire()); run(PLD, "build", w, "-o", p)
    print(f"[{LABEL}] {cap}")
    for k in list(range(0, 17)) + [30, 45, 59]:
        img = render(p, k, f"{cap}_{k}")
        lit = np.argwhere(img.max(axis=2) > 8)
        box = (f"x {lit[:, 1].min()}..{lit[:, 1].max()}, y {lit[:, 0].min()}..{lit[:, 0].max()}" if len(lit) else "-")
        rel = np.load(REL / cap / f"f{k}.npy")
        d = np.abs(img.astype(int) - rel.astype(int)).max(axis=2)
        print(f"  frame {k:2d}: lit {len(lit):6d}  box {box:28s} vs release: >8 codes {int((d > 8).sum()):6d}, largest {int(d.max())}")
