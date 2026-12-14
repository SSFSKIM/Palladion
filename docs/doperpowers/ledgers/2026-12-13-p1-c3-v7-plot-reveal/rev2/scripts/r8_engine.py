"""R8 / R4 engine side (palladion-cpu, trunk binaries, nothing built): composite frames of a plot's reveal with a dot
placed beside it by a live read of its anchor box (next_to(plot, RIGHT, buff=0.1) as an expression), linear 4 s Create at
60 fps (frame j is alpha j/240). trunk: the range-form reveal. emulated: the proposal, the unrevealed plot's sampling cut by
parameter in Python (a SampledCurve node; at equal ends the degenerate segment at the start, as the engine's trim gives a
path today), with the same dot reading that node's box. Each frame rendered whole (plot white, dot red), the dot read by
tests/parity/measure.py.
    PYTHONPATH=python python3 r8_engine.py <tree> <outdir>"""
import json, struct, subprocess, sys, zlib
from pathlib import Path as P
import numpy as np
TREE, OUT = P(sys.argv[1]), P(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(TREE / "tests" / "parity"))
import measure
from palladion import Axes, Create, Scene, Dot, WHITE, PURE_RED
from palladion.core import SampledCurve
from palladion.mobject import Mobject, RecordedBoxes, using_measure_provider
from palladion.rate import linear
from palladion.theme.default import current_theme
BIN, PLD = TREE / "build/release/bin", TREE / "build/release/cpp/ir/pld-ir"
W, H, FRAMES = 1920, 1080, 240
HALF_PI = float(np.pi / 2)
def foundation_axes():
    return Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0).shift((-3.6, -0.55, 0.0))
CASES = [
    ("x2", foundation_axes, lambda x: x * x, dict(x_range=(0, 2)), [0, 1, 7, 120, 240]),
    ("tan_breaks", Axes, np.tan, dict(x_range=(-3.0, 3.0), discontinuities=[-HALF_PI, HALF_PI]), [0, 30, 57, 60, 100, 150, 181, 182, 200, 239, 240]),
    ("inv_break", Axes, lambda x: 1 / x, dict(x_range=(-3.0, 3.0), discontinuities=[0.0]), [0, 60, 119, 121, 150, 200, 240]),
]
def run(*a): return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True).stdout
def build(scene, stem):
    w, p = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
    w.write_bytes(scene.to_wire()); run(PLD, "build", w, "-o", p); return p
def render(package, frame, stem):
    pdl, prefix = OUT / f"{stem}.pdl", OUT / stem
    try:
        run(BIN / "pld-overlay-pdl", package, "--frame", frame, "--size", f"{W}x{H}", "--out", pdl)
        run(BIN / "pld-tier0", "render", pdl, "--out", prefix, "--frames", "0")
    except subprocess.CalledProcessError as e:
        return None, f"{P(e.cmd[0]).name} exited {e.returncode}: {(e.stderr or '').strip()[-160:]}"
    (raw,) = OUT.glob(f"{stem}_f*_s*.f32")
    rgba = np.fromfile(raw, dtype="<f4").reshape(H, W, 4); raw.unlink(); pdl.unlink()
    return np.round(np.clip(rgba[:, :, :3], 0.0, 1.0) * 255).astype(np.uint8), None
def evaluate(package, frames): return [json.loads(l) for l in run(PLD, "evaluate", package, "--frames", frames).splitlines()]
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
    out = []
    for R in F:
        ts = t_of(R[:, 0])
        if ts[0] > t_end: break
        n = int(np.searchsorted(ts, t_end, side="right"))
        if n >= len(R): out.append(R); continue
        e = point(t_end)
        out.append(np.vstack([R[:n], e[None]]) if np.isfinite(e).all() and ts[n - 1] < t_end else R[:n])
        break
    if out and len(out[0]) == 1: out[0] = np.vstack([out[0], out[0]])        # equal ends: the degenerate segment at the start
    return [r for r in out if len(r) >= 2]
def stroke():
    th = current_theme(); return dict(join=th.line_join, cap=th.line_cap, miter_limit=th.miter_limit)
def reader(node):
    d = Dot(radius=0.05, color=PURE_RED, key="dot")
    b = lambda k: node.read_box("anchor", k)
    d.node.translation = (b(3) + 0.1 + 0.05, (b(1) + b(4)) / 2, 0.0)
    return d
def emulated(runs, like):
    rows = []
    for R in runs:
        if rows: rows.append((np.nan, np.nan))
        rows.extend((float(x), float(y)) for x, y in R)
    node = SampledCurve(lambda i: rows[int(i)], (0, len(rows) - 1), len(rows), key="plot", type_name="ParametricFunction", **stroke())
    for name in ("stroke_color", "stroke_width", "stroke_opacity", "fill_color", "fill_opacity"):
        setattr(node, name, like.base(name))
    s = Scene(fps=60); s.add(Mobject(node), reader(node))
    return s
def dot_at(package, frames):
    ids = {n.get("key"): str(n["id"]) for n in json.loads(run(PLD, "dump", package))["composition"]["nodes"]}
    return [[float.fromhex(e["nodes"][ids["dot"]]["world"][k]) for k in (12, 13)] for e in evaluate(package, frames)]
def red(img):
    if img is None: return None
    r = measure.read(img, "red")
    return None if r is None else [round(r["x"], 4), round(r["y"], 4)]
def png(path, a):
    h, w, _ = a.shape
    raw = b"".join(b"\x00" + a[y].tobytes() for y in range(h))
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
def small(a): return a.reshape(H // 4, 4, W // 4, 4, 3).mean((1, 3)).astype(np.uint8)

doc = {}
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for name, mk, fn, kw, js in CASES:
        ax = mk(); g = ax.plot(fn, key="plot", color=WHITE, **kw)
        knots = g._manim_curve_knots()
        o, ex, ey = (np.asarray(ax.c2p(*v), dtype=float) for v in ((0, 0), (1, 0), (0, 1)))
        ox, oy, ux, uy = o[0], o[1], ex[0] - o[0], ey[1] - o[1]
        t_of = lambda x: (x - ox) / ux
        point = lambda t: np.array([ox + ux * t, oy + uy * fn(t)])
        s = Scene(fps=60); s.add(g); F = sampling(build(s, f"{name}_whole"))
        ax3 = mk(); g3 = ax3.plot(fn, key="plot", color=WHITE, **kw)
        s = Scene(fps=60); s.add(reader(g3.node)); s.timeline = Create(g3, rate_func=linear, run_time=FRAMES / 60, key="reveal")
        trunk = build(s, f"{name}_trunk")
        tdots = dot_at(trunk, f"0:{FRAMES + 1}")
        doc[name] = {}
        print(f"\n== {name}", flush=True)
        for j in js:
            a = j / FRAMES; t_end = piecewise(knots, a)
            cut = cut_parameter(F, t_of, t_end, point)
            T, terr = render(trunk, j, f"{name}_t{j}")
            ep = build(emulated(cut, g.node), f"{name}_e{j}")
            edot = dot_at(ep, "0:1")[0]
            E, eerr = render(ep, 0, f"{name}_e{j}_r")
            doc[name][j] = dict(alpha=a, trunk_dot=tdots[j], emulated_dot=edot, trunk_red=red(T), emulated_red=red(E), trunk_error=terr, emulated_error=eerr)
            for side, img in (("trunk", T), ("emulated", E)):
                if img is not None and name != "x2" and j in (150, 200): png(OUT / f"{name}_{side}_{j}.png", small(img))
            f = lambda v: "(%.4g, %.4g)" % tuple(v)
            print(f"  frame {j:3d}: trunk dot {f(tdots[j])}, drawn at {red(T)} {terr or ''} | proposal dot {f(edot)}, drawn at {red(E)} {eerr or ''}", flush=True)
json.dump(doc, open(OUT / "r8_engine.json", "w"))
