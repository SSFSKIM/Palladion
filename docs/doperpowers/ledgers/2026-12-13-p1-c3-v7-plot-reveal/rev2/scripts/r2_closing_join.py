"""R2 (palladion-cpu, the binaries of an existing trunk checkout, nothing built): does the clip remove a visible closing join?
A closed traced curve (one continuous piece, first point == last point exactly) that leaves the clip's box and returns
to a seam on screen, where its two ends meet at a right angle. Thick miter stroke, butt caps (the plot's defaults), white.
  clipped    untrimmed: today's clipped curve (clips_curve holds)
  whole      the same curve with TrimEnd set to 2 (the whole range: drawn as its source, but a declared trim, so not clipped)
  small      the same shape with K = 2 (inside the box, never cut): the corner as a joined closed curve draws it
Also the read's sampled square (0,0),(0,2048),(2048,2048),(2048,0),(0,0), clipped and whole.
    PYTHONPATH=python python3 r2_closing_join.py <tree> <outdir>"""
import json, struct, subprocess, sys
from pathlib import Path as P
import numpy as np
TREE, OUT = P(sys.argv[1]), P(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(TREE / "tests" / "parity"))
import measure
from palladion import Scene, WHITE
from palladion.plot import ParametricFunction
from palladion.mobject import RecordedBoxes, using_measure_provider
BIN, PLD = TREE / "build/release/bin", TREE / "build/release/cpp/ir/pld-ir"
W, H = 1920, 1080
SEAM = (-2.0, -1.0)
def run(*a): return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True).stdout
def num(v): return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0] if isinstance(v, str) else float(v)

def loop(K):
    # u = 1 - t^2 is exactly 0 at both ends, so both ends are the seam itself. Leaves upward, returns from the right.
    def f(t):
        u = 1 - t * t
        return (SEAM[0] + K * u * (1 + t), SEAM[1] + K * u * (1 - t), 0)
    return ParametricFunction(f, t_range=(-1, 1), color=WHITE, stroke_width=40, key="plot")

SQUARE = [(0.0, 0.0), (0.0, 2048.0), (2048.0, 2048.0), (2048.0, 0.0), (0.0, 0.0)]
def square():
    def f(t):
        x, y = SQUARE[int(round(float(t)))]          # needs a number: sampled at build (a SampledCurve)
        return (SEAM[0] + x, SEAM[1] + y, 0)
    return ParametricFunction(f, t_range=(0, 4), samples=5, color=WHITE, stroke_width=40, key="plot")

def scene(make, whole):
    g = make()
    if whole:
        g.node.trim_end = 2.0
    s = Scene(fps=60); s.add(g)
    return s

def build(s, stem):
    w, p = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
    w.write_bytes(s.to_wire()); run(PLD, "build", w, "-o", p); return p

def render(package, stem):
    pdl, prefix = OUT / f"{stem}.pdl", OUT / stem
    run(BIN / "pld-overlay-pdl", package, "--frame", 0, "--size", f"{W}x{H}", "--out", pdl)
    run(BIN / "pld-tier0", "render", pdl, "--out", prefix, "--frames", "0")
    (raw,) = OUT.glob(f"{stem}_f*_s*.f32")
    rgba = np.fromfile(raw, dtype="<f4").reshape(H, W, 4); raw.unlink(); pdl.unlink()
    return np.round(np.clip(rgba[:, :, :3], 0.0, 1.0) * 255).astype(np.uint8)

def written(package):
    s = json.loads(run(PLD, "snapshot", package, "--frame", 0))
    d = s["overlay"]["steps"][0]["draws"][0]; g = d["geometry"]["value"]
    pts = [(num(q["x"]), num(q["y"])) for q in g["points"]]
    starts = [i for i, v in enumerate(g["verbs"]) if v == 0] + [len(pts)]
    runs = [(pts[a], pts[b - 1], b - a) for a, b in zip(starts, starts[1:])]
    return dict(points=len(pts), runs=len(runs), first_of_first_run=runs[0][0], last_of_last_run=runs[-1][1],
                max_abs_y=max(abs(y) for _, y in pts), stroke=d["stroke"]["join"], width=num(d["stroke"]["width"]))

px, py = measure.to_pixels(*SEAM)
c0, r0 = int(px) - 60, int(py) - 60
frames = {}
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for name, make, whole in (("loop_clipped", lambda: loop(1000.0), False), ("loop_whole", lambda: loop(1000.0), True), ("loop_small", lambda: loop(2.0), False),
                              ("square_clipped", square, False), ("square_whole", square, True)):
        p = build(scene(make, whole), name)
        frames[name] = render(p, name)
        crop = frames[name][r0:r0 + 120, c0:c0 + 120]
        measure_png = OUT / f"{name}_seam.png"
        big = np.kron(crop, np.ones((4, 4, 1), dtype=np.uint8))
        import zlib
        def png(path, a):
            h, w, _ = a.shape
            raw = b"".join(b"\x00" + a[y].tobytes() for y in range(h))
            def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
            path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
        png(measure_png, big)
        print(name, json.dumps(written(p)), "| ink pixels in the 120 px window about the seam:", int((crop[:, :, 0] > 127).sum()), flush=True)
def diff(a, b):
    d = np.abs(frames[a].astype(int) - frames[b].astype(int)).max(2)
    ys, xs = np.nonzero(d > 8)
    where = f"columns {xs.min()}..{xs.max()}, rows {ys.min()}..{ys.max()}" if len(xs) else "none"
    return f"{a} vs {b}: pixels differing by more than 8 codes {int((d > 8).sum())} (any {int((d > 0).sum())}), largest {int(d.max())}; where: {where}"
print("seam at pixel", (round(px, 1), round(py, 1)), "| stroke 40 = 0.4 units = 54 px wide")
for a, b in (("loop_clipped", "loop_whole"), ("square_clipped", "square_whole")):
    print(diff(a, b))
# the outer corner of the miter: the half-width square beyond both strokes' ends, below-left of the seam
half = int(0.2 * 135)
for name in frames:
    corner = frames[name][int(py) + 2:int(py) + half - 2, int(px) - half + 2:int(px) - 2, 0]
    print(f"{name}: mean code in the miter's outer-corner square ({corner.shape[0]}x{corner.shape[1]} px, below-left of the seam): {corner.mean():.1f}")
