"""Revision 2's trunk runs (palladion-cpu, binaries of an existing trunk checkout at 4a1fa4e83, nothing built). One process,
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

def section(name):
    def wrap(fn):
        if name in WHICH:
            print(f"\n==== {name}: {fn.__doc__.strip().splitlines()[0]}", flush=True)
            try:
                with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
                    fn()
            except Exception:
                print("SECTION FAILED:\n" + traceback.format_exc()[-1500:], flush=True)
        return fn
    return wrap

@section("T1")
def t1():
    """Equal polylines, different interior values: x = 8t - 4 + w max(0, min(t, 1/64 - t)), y = 0, w a tracker 0 -> 4."""
    w = ValueTracker(0.0, key="w")
    g = ParametricFunction(lambda t: (8 * t - 4 + w.value * np.maximum(0.0, np.minimum(t, 1 / 64 - t)), 0.0 * t, 0), t_range=(0, 1), color=WHITE, key="plot")
    s = Scene(fps=60); s.add(w, g)
    s.timeline = w.animate(run_time=1.0, rate_func=linear).set_value(4.0)
    p = build(s, "t1"); k = ids(p)
    ev = evaluate(p, 0, 61)
    a, b = ev[0]["nodes"][k["plot"]]["geometry"], ev[60]["nodes"][k["plot"]]["geometry"]
    print("  w at frame 0 and 60:", fx(ev[0]["nodes"][k["w"]]["properties"]["value"][0]), fx(ev[60]["nodes"][k["w"]]["properties"]["value"][0]))
    print("  points:", len(a["points"]) // 2, len(b["points"]) // 2, "| verbs equal:", a["verbs"] == b["verbs"], "| points bit-equal:", a["points"] == b["points"],
          "| complete:", a.get("complete"), b.get("complete"))
    f = lambda t, wv: 8 * t - 4 + wv * max(0.0, min(t, 1 / 64 - t))
    print("  the function at t = 1/128: w=0 ->", f(1 / 128, 0.0), " w=4 ->", f(1 / 128, 4.0), "| apart", (f(1 / 128, 4.0) - f(1 / 128, 0.0)) * 135, "px")
    xs = [fx(v) for v in a["points"][0::2]]
    print("  the sampling's first vertices x:", xs[:3], "(t = 0, 1/64, 2/64 give", f(0, 0), f(1 / 64, 0), f(2 / 64, 0), ")")
    mids = sorted({json.dumps(e["nodes"][k["plot"]]["geometry"]["points"]) for e in ev})
    print("  distinct samplings over the 61 frames:", len(mids))

@section("T2")
def t2():
    """Readers at empty states on trunk: a dot on the subject's live anchor box, for a traced plot, a sampled plot and a Line."""
    def subject(kind):
        if kind == "traced": ax = axes(); return ax.plot(lambda x: x * x, x_range=(0, 2), color=WHITE, key="subj")
        if kind == "sampled": ax = axes(); return ax.plot(lambda x: x * x, x_range=(0, 2), samples=41, color=WHITE, key="subj")
        return Line((-3.0, -1.0, 0.0), (2.0, 1.0, 0.0), color=WHITE, key="subj")
    def case(kind, anim):
        g = subject(kind); s = Scene(fps=60); d = reader(g.node)
        if anim == "create":
            s.add(d); s.timeline = Sequential(Create(g, rate_func=linear, run_time=1.0), Wait(0.1)); frames = (0, 1, 30, 60)
        elif anim == "uncreate":
            s.add(g, d); s.timeline = Sequential(Uncreate(g, rate_func=linear, run_time=1.0), Wait(0.1)); frames = (0, 30, 59, 60, 63)
        elif anim == "flash":
            s.add(g, d); s.timeline = Sequential(ShowPassingFlash(g, time_width=0.4, rate_func=linear, run_time=1.0), Wait(0.1)); frames = (0, 1, 30, 59, 60, 63)
        elif anim == "lagged":
            first = Line((-5.0, 3.0, 0.0), (-4.0, 3.0, 0.0), color=WHITE, key="first")
            s.add(d); s.timeline = Sequential(Create(VGroup(first, g), rate_func=linear, run_time=1.0), Wait(0.1)); frames = (0, 15, 29, 31, 45, 60)
        p = build(s, f"t2_{kind}_{anim}"); k = ids(p)
        n = len(run(PLD, "keys", p).stdout.splitlines())
        for f in frames:
            if f >= n: continue
            e = evaluate(p, f, f + 1)[0]["nodes"]
            sub = e[k["subj"]]; pr = sub["properties"]
            trackers = [[fx(v) for v in x["properties"]["value"]] for i, x in e.items() if i not in (k.get("subj"), k.get("dot"), k.get("first")) and any(fx(v) != 0 for v in x["properties"]["value"])]
            dot = [fx(e[k["dot"]]["world"][j]) for j in (12, 13)]
            gg = geo(sub)
            print(f"  {kind:7s} {anim:8s} frame {f:2d}: trim ({fx(pr['trim_start'][0]):.4f}, {fx(pr['trim_end'][0]):.4f}) other values {trackers} | geometry {gg['kind']} {gg['points']} points"
                  f" first {[round(v, 4) for v in gg['first']]} last {[round(v, 4) for v in gg['last']]} | visible {sub['visible']} | dot at ({dot[0]:.4f}, {dot[1]:.4f})", flush=True)
    for kind in ("traced", "sampled", "line"):
        for anim in ("create", "uncreate", "flash", "lagged"):
            try: case(kind, anim)
            except Exception as ex: print(f"  {kind} {anim}: {type(ex).__name__}: {str(ex)[:300]}", flush=True)

@section("T3")
def t3():
    """A stair function floor(N t)/N on [0, 1]: the whole plot, and a reveal held by its rate to the first 1%."""
    for N in (256, 1024, 2048, 4096):
        def make():
            return ParametricFunction(lambda t: (8 * t - 4, 4 * np.floor(N * t) / N - 2, 0), t_range=(0, 1), color=WHITE, key="plot")
        g = make(); s = Scene(fps=60); s.add(g)
        try:
            p = build(s, f"t3_whole_{N}"); k = ids(p)
            t0 = time.perf_counter(); e = evaluate(p, 0, 1)[0]["nodes"][k["plot"]]; dt = time.perf_counter() - t0
            gg = geo(e)
            snap = run(PLD, "snapshot", p, "--frame", 0, check=False)
            print(f"  N={N} whole plot: node {type(g.node).__name__}; {gg['points']} points, complete {gg['complete']}, evaluated in {dt:.2f} s | snapshot exit {snap.returncode} {snap.stderr.strip()[:260]}", flush=True)
        except Exception as ex:
            print(f"  N={N} whole: {type(ex).__name__}: {str(ex)[:400]}", flush=True)
        g = make(); s = Scene(fps=60)
        s.timeline = Create(g, rate_func=lambda t: 0.01 * t, run_time=1.0)
        try:
            p = build(s, f"t3_reveal_{N}"); k = ids(p)
            for f in (1, 30, 59):
                t0 = time.perf_counter(); e = evaluate(p, f, f + 1)[0]["nodes"][k["plot"]]; dt = time.perf_counter() - t0
                gg = geo(e)
                snap = run(PLD, "snapshot", p, "--frame", f, check=False)
                print(f"  N={N} reveal to 1%, frame {f}: {gg['points']} points, last x {gg['last'][:1]}, complete {gg['complete']}, evaluated in {dt:.2f} s | snapshot exit {snap.returncode} {snap.stderr.strip()[:200]}", flush=True)
        except Exception as ex:
            print(f"  N={N} reveal: {type(ex).__name__}: {str(ex)[:400]}", flush=True)

@section("T5")
def t5():
    """An authored trim (start 0.25, end 0.75) and then Create, on trunk: a Line, a sampled plot, a traced plot."""
    for kind in ("line", "sampled", "traced"):
        try:
            if kind == "line": g = Line((-3.0, -1.0, 0.0), (2.0, 1.0, 0.0), color=WHITE, key="subj")
            elif kind == "sampled": g = axes().plot(lambda x: x * x, x_range=(0, 2), samples=41, color=WHITE, key="subj")
            else: g = axes().plot(lambda x: x * x, x_range=(0, 2), color=WHITE, key="subj")
            g.node.trim_start = 0.25; g.node.trim_end = 0.75
            s = Scene(fps=60); s.timeline = Sequential(Create(g, rate_func=linear, run_time=1.0), Wait(0.1))
            p = build(s, f"t5_{kind}"); k = ids(p)
            row = []
            for f in (0, 10, 15, 16, 30, 45, 59, 60, 63):
                sub = evaluate(p, f, f + 1)[0]["nodes"][k["subj"]]; pr = sub["properties"]
                row.append(f"f{f}: ({fx(pr['trim_start'][0]):.3f}, {fx(pr['trim_end'][0]):.3f}) {geo(sub)['points']}pts")
            print(f"  {kind}: " + " | ".join(row), flush=True)
        except Exception as ex:
            print(f"  {kind}: {type(ex).__name__}: {str(ex)[:420]}", flush=True)

@section("T6")
def t6():
    """E7's traced control: the never-revealed tan against the reveal's frame 59 (alpha 59/60) and a frame held after it."""
    def tan(): return Axes().plot(np.tan, x_range=(-3, 3), color=WHITE, key="plot")
    g = tan(); s = Scene(fps=60); s.add(g); still = render(build(s, "t6_still"), 0, "t6_still_r")
    g = tan(); s = Scene(fps=60); s.timeline = Sequential(Create(g, rate_func=linear, run_time=1.0), Wait(0.5))
    p = build(s, "t6_reveal")
    for f in (59, 60, 75):
        img = render(p, f, f"t6_r{f}")
        d = np.abs(still.astype(int) - img.astype(int)).max(2)
        ys, xs = np.nonzero(d > 8)
        print(f"  never revealed vs the reveal at frame {f}: pixels differing {int((d > 0).sum())}, by more than 8 codes {int((d > 8).sum())}, largest {int(d.max())}"
              + (f"; the >8 pixels span columns {xs.min()}..{xs.max()}" if len(xs) else ""), flush=True)
    print("  x = 2.95 and x = 3 fall at columns", round(960 + 135 * 2.95 * 12 / 14, 1), round(960 + 135 * 3 * 12 / 14, 1), "(default axes: 12 units over 14)")
