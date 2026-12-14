"""E6b engine side (palladion-cpu): frames of a plot's reveal, trunk against the proposal emulated with the engine's own
clip. 1920x1080 through pld-overlay-pdl and pld-tier0's CPU path; a linear 4 s Create at 60 fps, frame j is alpha j/240.
 trunk     the range-form reveal as the SDK writes it today.
 emulated  the unrevealed plot's own sampling (pld-ir evaluate, float64) cut in Python by the curve's parameter at the
           SDK's knots map, the curve's own point appended at the end, written as a SampledCurve node (dims 2, a NaN row
           between runs) with the plot's stroke. A SampledCurve without a trim is a clipped curve, so the snapshot's
           clip runs on the cut polyline: parameter cut first, clip after, as the proposal orders them.
 reader    a dot whose translation is an expression of the plot node's live anchor box (next_to(RIGHT, buff 0.1)):
           its world translation per frame, trunk against the emulation.
Readings are tests/parity/measure.py's (A3's registered procedure): the white ink's box, whole and in a window about the end.
    PYTHONPATH=<tree>/python python3 e6b_engine.py <tree> <outdir>"""
import json, subprocess, sys
from pathlib import Path as P
import numpy as np
TREE, OUT = P(sys.argv[1]), P(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(TREE / "tests" / "parity"))
import measure
from palladion import Axes, Create, Scene, Dot, WHITE
from palladion.core import SampledCurve
from palladion.mobject import Mobject, RecordedBoxes, using_measure_provider
from palladion.rate import linear
from palladion.theme.default import current_theme

BIN, PLD = TREE / "build/release/bin", TREE / "build/release/cpp/ir/pld-ir"
W, H, FRAMES = 1920, 1080, 240
HALF_PI = float(np.pi / 2)
REG = [24, 60, 120, 180, 216, 240]
BETWEEN = [7, 37, 83, 101, 131, 173, 211, 239]

def foundation_axes():
    ax = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0)
    return ax.shift((-3.6, -0.55, 0.0))

CASES = [
    ("sin", Axes, np.sin, dict(x_range=(-3.0, 3.0)), []),
    ("x2", foundation_axes, lambda x: x * x, dict(x_range=(0, 2)), []),
    ("exp", Axes, np.exp, dict(x_range=(-3.0, 1.3)), []),
    ("sin_short", Axes, np.sin, dict(x_range=(-3.0, 2.995)), [235, 238]),
    # crossing breaks: the knots step at alpha 0.2419 (frame 58.06) and 0.7581 (frame 181.9); frames about each, near the poles
    ("tan_breaks", Axes, np.tan, dict(x_range=(-3.0, 3.0), discontinuities=[-HALF_PI, HALF_PI]),
     [50, 54, 56, 57, 58, 59, 61, 62, 66, 176, 180, 181, 182, 183, 186]),
    ("tan_traced_only", Axes, np.tan, dict(x_range=(-3.0, 3.0)), [50, 54, 56, 57, 58, 59, 61, 62, 66, 181, 182, 183]),
    ("inv_break", Axes, lambda x: 1 / x, dict(x_range=(-3.0, 3.0), discontinuities=[0.0]), [112, 116, 118, 119, 121, 122, 124, 128]),
]

def run(*a): return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True).stdout

def build(scene, stem):
    w, p = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
    w.write_bytes(scene.to_wire()); run(PLD, "build", w, "-o", p)
    return p

def render(package, frame, stem):
    pdl, prefix = OUT / f"{stem}.pdl", OUT / stem
    run(BIN / "pld-overlay-pdl", package, "--frame", frame, "--size", f"{W}x{H}", "--out", pdl)
    run(BIN / "pld-tier0", "render", pdl, "--out", prefix, "--frames", "0")
    (raw,) = OUT.glob(f"{stem}_f*_s*.f32")
    rgba = np.fromfile(raw, dtype="<f4").reshape(H, W, 4)
    raw.unlink(); pdl.unlink()
    return np.round(np.clip(rgba[:, :, :3], 0.0, 1.0) * 255).astype(np.uint8)

def evaluate(package, frames):
    return [json.loads(line) for line in run(PLD, "evaluate", package, "--frames", frames).splitlines()]

def sampling(package):
    (g,) = [n["geometry"] for n in evaluate(package, "0:1")[0]["nodes"].values() if n["geometry"].get("kind") == "Path"]
    pts = np.array([float.fromhex(v) for v in g["points"]]).reshape(-1, 2)
    starts = [i for i, v in enumerate(g["verbs"]) if v == "MoveTo"] + [len(pts)]
    return [pts[a:b] for a, b in zip(starts, starts[1:])]

def piecewise(knots, a):
    a = min(max(a, 0.0), 1.0)
    segs = [(a0, v0, a1, v1) for (a0, v0), (a1, v1) in zip(knots, knots[1:]) if a1 > a0]
    for a0, v0, a1, v1 in segs:
        if a < a1:
            w = (a - a0) / (a1 - a0); return v0 * (1 - w) + v1 * w
    a0, v0, a1, v1 = segs[-1]; w = (a - a0) / (a1 - a0); return v0 * (1 - w) + v1 * w

def cut_parameter(F, t_of, t_end, point):
    """The proposal's cut: each run's vertices whose parameter is at most t_end; where t_end falls inside a run, the
    curve's own point there; an end inside a break adds nothing."""
    out = []
    for R in F:
        ts = t_of(R[:, 0])
        if ts[0] > t_end: break
        n = int(np.searchsorted(ts, t_end, side="right"))
        if n >= len(R): out.append(R); continue
        e = point(t_end)
        out.append(np.vstack([R[:n], e[None]]) if np.isfinite(e).all() and ts[n - 1] < t_end else R[:n])
        break
    return [r for r in out if len(r) >= 2]

def stroke():
    th = current_theme(); return dict(join=th.line_join, cap=th.line_cap, miter_limit=th.miter_limit)

def emulated(runs, like, with_dot=False):
    rows = []
    for R in runs:
        if rows: rows.append((np.nan, np.nan))
        rows.extend((float(x), float(y)) for x, y in R)
    node = SampledCurve(lambda i: rows[int(i)], (0, len(rows) - 1), len(rows), key="plot", type_name="ParametricFunction", **stroke())
    for name in ("stroke_color", "stroke_width", "stroke_opacity", "fill_color", "fill_opacity"):
        setattr(node, name, like.base(name))
    s = Scene(fps=60); s.add(Mobject(node))
    if with_dot: s.add(reader(node))
    return s

def reader(plot_node):
    """A dot placed against the plot's live anchor box: next_to(plot, RIGHT, buff=0.1), as an expression of the box."""
    d = Dot(radius=0.05, key="dot")
    b = lambda k: plot_node.read_box("anchor", k)
    d.node.translation = (b(3) + 0.1 + 0.05, (b(1) + b(4)) / 2, 0.0)
    return d

def dot_at(package, frames):
    ids = {n.get("key"): str(n["id"]) for n in json.loads(run(PLD, "dump", package))["composition"]["nodes"]}
    return [[float.fromhex(e["nodes"][ids["dot"]]["world"][k]) for k in (12, 13)] for e in evaluate(package, frames)]

def reading(frame, window=None):
    r = measure.read(frame, "white", window)
    return None if r is None else {k: r[k] for k in ("x", "y", "width", "height")}

doc = {}
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for name, mk, fn, kw, extra in CASES:
        ax = mk(); g = ax.plot(fn, key="plot", color=WHITE, **kw)
        knots = g._manim_curve_knots()
        o, ex, ey = (np.asarray(ax.c2p(*v), dtype=float) for v in ((0, 0), (1, 0), (0, 1)))
        ox, oy, ux, uy = o[0], o[1], ex[0] - o[0], ey[1] - o[1]
        t_of = lambda x: (x - ox) / ux
        point = lambda t: np.array([ox + ux * t, oy + uy * fn(t)])
        s = Scene(fps=60); s.add(g)
        whole = build(s, f"{name}_whole")
        F = sampling(whole)
        a_img = render(whole, 0, f"{name}_whole_r"); b_img = render(build(emulated(F, g.node), f"{name}_wemu"), 0, f"{name}_wemu_r")
        d = np.abs(a_img.astype(int) - b_img.astype(int)).max(2)
        row = doc[name] = dict(origin=[ox, oy], ux=ux, uy=uy, knots=knots, full_points=sum(len(r) for r in F), runs=len(F),
                               self_check=dict(differ=int((d > 0).sum()), largest=int(d.max())), frames={})
        ax2 = mk(); g2 = ax2.plot(fn, key="plot", color=WHITE, **kw)
        s = Scene(fps=60); s.add(g2); s.timeline = Create(g2, rate_func=linear, run_time=FRAMES / 60, key="reveal")
        reveal = build(s, f"{name}_reveal")
        ax3 = mk(); g3 = ax3.plot(fn, key="plot", color=WHITE, **kw)
        s = Scene(fps=60); s.add(g3, reader(g3.node)); s.timeline = Create(g3, rate_func=linear, run_time=FRAMES / 60, key="reveal")
        trunk_dots = dot_at(build(s, f"{name}_reader"), f"0:{FRAMES + 1}")
        js = sorted(set(REG + BETWEEN + extra))
        print(f"\n== {name}: full sampling {row['full_points']} points in {row['runs']} runs; self-check (the plot against its own sampling as a SampledCurve): "
              f"{row['self_check']['differ']} pixels differ, largest {row['self_check']['largest']} codes", flush=True)
        for j in js:
            a = j / FRAMES
            t_end = piecewise(knots, a)
            cut = cut_parameter(F, t_of, t_end, point)
            e = point(t_end)
            win = (e[0] - 0.3, e[1] - 0.3, e[0] + 0.3, e[1] + 0.3) if np.isfinite(e).all() and abs(e[1]) < 3.6 else None
            T = render(reveal, j, f"{name}_t{j}")
            E = render(build(emulated(cut, g.node), f"{name}_e{j}"), 0, f"{name}_e{j}_r") if cut else np.zeros((H, W, 3), np.uint8)
            d = np.abs(T.astype(int) - E.astype(int)).max(2)
            dot_e = dot_at(build(emulated(cut, g.node, with_dot=True), f"{name}_er{j}"), "0:1")[0] if cut else None
            dot_t = trunk_dots[j]
            fr = row["frames"][j] = dict(alpha=a, t_end=t_end, end=[float(e[0]), float(e[1])], window=win, cut_points=sum(len(r) for r in cut), cut_runs=len(cut),
                                         pixels_differ=int((d > 0).sum()), pixels_differ_over_8=int((d > 8).sum()), largest_code=int(d.max()),
                                         ink_trunk=int((T.max(2) > 127).sum()), ink_emulated=int((E.max(2) > 127).sum()),
                                         trunk=dict(whole=reading(T), end=reading(T, win) if win else None),
                                         emulated=dict(whole=reading(E), end=reading(E, win) if win else None),
                                         dot_trunk=dot_t, dot_emulated=dot_e)
            def worst(p, q):
                return None if p is None or q is None else max(abs(p[k] - q[k]) for k in p) / measure.PIXEL
            w_whole, w_end = worst(fr["trunk"]["whole"], fr["emulated"]["whole"]), worst(fr["trunk"]["end"], fr["emulated"]["end"])
            dd = None if dot_e is None else max(abs(dot_e[0] - dot_t[0]), abs(dot_e[1] - dot_t[1])) * measure.PER_UNIT
            fr.update(reading_px_whole=w_whole, reading_px_end=w_end, dot_px=dd)
            f = lambda v: "none" if v is None else f"{v:.4f}"
            print(f"  frame {j:3d} alpha {a:.4f} cut {fr['cut_points']:4d} pts/{fr['cut_runs']} runs | pixels differing {fr['pixels_differ']:4d} (over 8 codes {fr['pixels_differ_over_8']:3d}, largest {fr['largest_code']:3d}) "
                  f"| A3 reading, trunk vs emulated: whole {f(w_whole)} px, end window {f(w_end)} px | reader dot {f(dd)} px", flush=True)
json.dump(doc, open(OUT / "e6b_engine.json", "w"))
