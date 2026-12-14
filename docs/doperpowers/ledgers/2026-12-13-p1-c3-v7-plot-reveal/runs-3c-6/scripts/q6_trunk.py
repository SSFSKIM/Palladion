"""Q6 trunk side (palladion-cpu, tree 4a1fa4e83): the scenes of q6_release.py in trunk's SDK, a 1 s warp then a 4 s
linear reveal at 60 fps (reveal alpha a at frame 60 + 240 a). Each either refuses at to_wire (the exception printed) or
builds; a built one is rendered at alpha 0.25 / 0.5 / 0.75 through pld-overlay-pdl and pld-tier0's CPU path at
1920x1080, read by tests/parity/measure.py (the white ink's box, whole and in the release's window about each drawn
end), and the plot node's evaluated geometry is read (its point count and its drawn ends).
    cd <tree> && tools/env python3 q6_trunk.py <tree> <q6_release.json> <outdir>"""
import json, subprocess, sys, traceback
from pathlib import Path as P
import numpy as np
TREE, REL, OUT = P(sys.argv[1]), json.load(open(sys.argv[2])), P(sys.argv[3]); OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(TREE / "tests" / "parity"))
import measure
from palladion import ApplyMatrix, ApplyPointwiseFunction, Axes, ShowPassingFlash, Uncreate, WHITE
from palladion.timeline import Scene, Sequential
from palladion.rate import linear
BIN, PLD = TREE / "build/release/bin", TREE / "build/release/cpp/ir/pld-ir"
W, H = 1920, 1080
SHEAR = [[1.0, 0.5], [0.0, 1.0]]
PLOTS = {"x2": (lambda x: x * x, dict(x_range=(-2, 2))), "sin": (np.sin, dict(x_range=(-3, 3)))}
WARPS = {"shear": lambda g: ApplyMatrix(SHEAR, g, run_time=1),
         "pointwise": lambda g: ApplyPointwiseFunction(lambda p: (p[0], p[1] + 0.1 * p[0] ** 2, p[2]), g, run_time=1)}
REVEALS = {"uncreate": lambda g: Uncreate(g, rate_func=linear, run_time=4),
           "flash": lambda g: ShowPassingFlash(g, time_width=0.4, rate_func=linear, run_time=4)}
ALPHAS = (0.25, 0.5, 0.75)
LEAD = 60
if len(sys.argv) > 4 and sys.argv[4] == "--no-warp":  # the control: the same reveals of the unwarped plot, from frame 0
    WARPS, LEAD = {"none": None}, 0

def run(*a): return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True).stdout

def render(package, frame, stem):
    pdl, prefix = OUT / f"{stem}.pdl", OUT / stem
    run(BIN / "pld-overlay-pdl", package, "--frame", frame, "--size", f"{W}x{H}", "--out", pdl)
    run(BIN / "pld-tier0", "render", pdl, "--out", prefix, "--frames", "0")
    (raw,) = OUT.glob(f"{stem}_f*_s*.f32")
    rgba = np.fromfile(raw, dtype="<f4").reshape(H, W, 4)
    raw.unlink(); pdl.unlink()
    return np.round(np.clip(rgba[:, :, :3], 0.0, 1.0) * 255).astype(np.uint8)

def reading(img, window=None):
    r = measure.read(img, "white", window)
    return None if r is None else {k: float(r[k]) for k in ("x", "y", "width", "height")}

def geometry(package, frame):
    ids = {n.get("key"): str(n["id"]) for n in json.loads(run(PLD, "dump", package))["composition"]["nodes"]}
    (e,) = [json.loads(l) for l in run(PLD, "evaluate", package, "--frames", f"{frame}:{frame + 1}").splitlines()]
    n = e["nodes"][ids["plot"]]
    g = n.get("geometry", {})
    out = dict(kind=g.get("kind"), props={k: v for k, v in n.items() if k not in ("geometry", "world")})
    if "points" in g:
        pts = np.array([float.fromhex(v) for v in g["points"]]).reshape(-1, 2)
        Wm = [float.fromhex(v) for v in n["world"]]
        M = np.array(Wm).reshape(4, 4).T  # column-major
        world = (M[:2, :2] @ pts.T).T + M[:2, 3]
        out.update(points=len(pts), verbs=g.get("verbs", [])[:3], first=world[0].tolist(), last=world[-1].tolist())
    return out

doc = {}
for pname, (fn, kw) in PLOTS.items():
    for wname, warp in WARPS.items():
        for rname, rev in REVEALS.items():
            key = f"{pname}/{wname}/{rname}"
            ax = Axes(); g = ax.plot(fn, key="plot", color=WHITE, **kw)
            s = Scene(fps=60); s.add(g); s.timeline = Sequential(warp(g), rev(g)) if warp is not None else Sequential(rev(g))
            stem = key.replace("/", "_")
            rec = doc[key] = {}
            try:
                wire = s.to_wire()
            except Exception as e:
                rec.update(built=False, error=f"{type(e).__module__}.{type(e).__name__}: {e}", where=traceback.format_exc().splitlines()[-8:])
                print(f"== {key}: REFUSED at to_wire: {rec['error']}", flush=True); continue
            w, pk = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
            w.write_bytes(wire)
            try:
                run(PLD, "build", w, "-o", pk)
            except subprocess.CalledProcessError as e:
                rec.update(built=False, error=f"pld-ir build: {e.stderr.strip()[:2000]}"); print(f"== {key}: REFUSED at pld-ir build: {rec['error']}", flush=True)
                w.unlink(); continue
            rec["built"] = True
            print(f"== {key}: BUILDS", flush=True)
            for a in ALPHAS:
                j = LEAD + int(round(240 * a))
                img = render(pk, j, f"{stem}_{j}")
                measure.write_png(OUT / f"{stem}_a{a}.png", img)
                rel = REL[f"{pname}/{wname}/{rname}/{a}"]
                fr = rec[str(a)] = dict(frame=j, whole=reading(img), ink=int((img.max(2) > 127).sum()), geometry=geometry(pk, j), ends={})
                worst = lambda p, q: None if p is None or q is None else max(abs(p[k] - q[k]) for k in p) / measure.PIXEL
                fr["whole_px_vs_release"] = worst(fr["whole"], rel["whole"])
                for side, e in rel["ends"].items():
                    r = reading(img, tuple(e["window"]))
                    fr["ends"][side] = dict(reading=r, px_vs_release=worst(r, e["reading"]))
                gm = fr["geometry"]
                print(f"  alpha {a} frame {j}: whole box {fr['whole']} | release {rel['whole']} | worst {fr['whole_px_vs_release']} px; "
                      f"end windows: " + "; ".join(f"{s_}: {v['px_vs_release']} px (engine {v['reading']})" for s_, v in fr["ends"].items())
                      + f" | geometry {gm.get('kind')} pts={gm.get('points')} first={gm.get('first')} last={gm.get('last')} props={gm.get('props')}", flush=True)
            w.unlink(); pk.unlink()
json.dump(doc, open(OUT / ("q6_trunk_nowarp.json" if LEAD == 0 else "q6_trunk.json"), "w"))
