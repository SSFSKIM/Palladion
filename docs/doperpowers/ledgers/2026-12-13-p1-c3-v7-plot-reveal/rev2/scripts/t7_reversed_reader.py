"""T7 (ruling 4), cut from t_trunk_batch.py's helpers. Revision 2's trunk runs (palladion-cpu, binaries of an existing trunk checkout at 4a1fa4e83, nothing built). One process,
its pld-ir calls one after another. Sections: T1 (ruling 1's premise), T2 (ruling 4: readers at empty states),
T3 (ruling 5: the stair function), T5 (ruling 10: an authored trim under Create), T6 (ruling 9: the held frame).
    PYTHONPATH=python python3 t_trunk_batch.py <tree> <outdir> [sections]"""
import json, struct, subprocess, sys, time, traceback
from pathlib import Path as P
import numpy as np
TREE, OUT = P(sys.argv[1]), P(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
WHICH = sys.argv[3].split(",") if len(sys.argv) > 3 else ["T1", "T2", "T3", "T5", "T6"]
from palladion import (Axes, Create, Dot, Line, Scene, Sequential, ShowPassingFlash, Uncreate, ValueTracker, VGroup, Wait, WHITE, PURE_RED)
from palladion.plot import ParametricFunction
from palladion.rate import linear
from palladion.mobject import RecordedBoxes, using_measure_provider
BIN, PLD = TREE / "build/release/bin", TREE / "build/release/cpp/ir/pld-ir"
W, H = 1920, 1080

def run(*a, check=True):
    return subprocess.run([str(x) for x in a], check=check, capture_output=True, text=True)
def build(s, stem):
    w, p = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
    w.write_bytes(s.to_wire()); run(PLD, "build", w, "-o", p); return p
def evaluate(p, a, b):
    return [json.loads(l) for l in run(PLD, "evaluate", p, "--frames", f"{a}:{b}").stdout.splitlines()]
def ids(p):
    return {n.get("key"): str(n["id"]) for n in json.loads(run(PLD, "dump", p).stdout)["composition"]["nodes"] if n.get("key")}
def fx(v): return float.fromhex(v)
def geo(n):
    g = n["geometry"]
    pts = [fx(v) for v in g.get("points", [])]
    return dict(kind=g.get("kind"), points=len(pts) // 2, first=pts[:2], last=pts[-2:], complete=g.get("complete"))
def render(package, frame, stem):
    pdl, prefix = OUT / f"{stem}.pdl", OUT / stem
    run(BIN / "pld-overlay-pdl", package, "--frame", frame, "--size", f"{W}x{H}", "--out", pdl)
    run(BIN / "pld-tier0", "render", pdl, "--out", prefix, "--frames", "0")
    (raw,) = OUT.glob(f"{stem}_f*_s*.f32")
    rgba = np.fromfile(raw, dtype="<f4").reshape(H, W, 4); raw.unlink(); pdl.unlink()
    return np.round(np.clip(rgba[:, :, :3], 0.0, 1.0) * 255).astype(np.uint8)
def axes():
    return Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0).shift((-3.6, -0.55, 0.0))
def reader(node):
    d = Dot(radius=0.05, color=PURE_RED, key="dot")
    b = lambda k: node.read_box("anchor", k)
    d.node.translation = (b(3) + 0.1 + 0.05, (b(1) + b(4)) / 2, 0.0)
    return d


print("load", open("/proc/loadavg").read().split()[0], flush=True)
print("==== T7: what a reader of a path under a reversed range (no points) and under an interior equal range reads on trunk")
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for kind in ("line", "sampled", "traced"):
        for a, b in ((0.25, 0.0), (0.5, 0.5), (0.25, 0.75)):
            try:
                if kind == "line": g = Line((-3.0, -1.0, 0.0), (2.0, 1.0, 0.0), color=WHITE, key="subj")
                elif kind == "sampled": g = axes().plot(lambda x: x * x, x_range=(0, 2), samples=41, color=WHITE, key="subj")
                else: g = axes().plot(lambda x: x * x, x_range=(0, 2), color=WHITE, key="subj")
                g.node.trim_start = a; g.node.trim_end = b
                d = reader(g.node)
                s = Scene(fps=60); s.add(g, d); s.timeline = Sequential(Wait(0.1))
                p = build(s, f"t7_{kind}"); k = ids(p)
                e = evaluate(p, 0, 1)[0]["nodes"]; sub = e[k["subj"]]; gg = geo(sub)
                dot = [fx(e[k["dot"]]["world"][j]) for j in (12, 13)]
                print(f"  {kind:7s} trim ({a}, {b}): geometry {gg['kind']} {gg['points']} points first {[round(v, 4) for v in gg['first']]} last {[round(v, 4) for v in gg['last']]} | dot at ({dot[0]:.4f}, {dot[1]:.4f})", flush=True)
            except Exception as ex:
                print(f"  {kind} trim ({a}, {b}): {type(ex).__name__}: {str(ex)[:300]}", flush=True)
