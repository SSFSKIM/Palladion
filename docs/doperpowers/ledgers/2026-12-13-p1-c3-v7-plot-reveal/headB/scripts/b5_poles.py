"""B5's pole cases (C3 V7 head B): composite frames of a traced plot's reveal with a dot placed beside it by a live
read of its anchor box (section 9.2's reader: next_to(plot, RIGHT, buff=0.1) written on the box), on one built tree,
against the release's updater (rev2/out/r8_release.json). Linear 4 s Create at 60 fps, frame j is alpha j/240. Each
frame is rendered whole (plot white, dot red) by the tree's pld-overlay-pdl and pld-tier0 (CPU, 1920x1080) and the
dot read by tests/parity/measure.py; the dot's evaluated position is pld-ir evaluate's.
    PYTHONPATH=<tree>/python python3 b5_poles.py <tree> <label> <r8_release.json> <out dir>"""
import json
import struct
import subprocess
import sys
import zlib
from pathlib import Path as P

import numpy as np

TREE, LABEL, RELEASE, OUT = P(sys.argv[1]), sys.argv[2], P(sys.argv[3]), P(sys.argv[4])
OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(TREE / "tests" / "parity"))
import measure  # noqa: E402
from palladion import PURE_RED, WHITE, Axes, Create, Dot, Scene  # noqa: E402
from palladion.mobject import RecordedBoxes, using_measure_provider  # noqa: E402
from palladion.rate import linear  # noqa: E402

BIN, PLD = TREE / "build/release/bin", TREE / "build/release/cpp/ir/pld-ir"
W, H, FRAMES = 1920, 1080, 240
HALF_PI = float(np.pi / 2)
# (name, function, plot arguments, frames, frames after the last pole, frames before the first)
CASES = [
    ("tan_breaks", np.tan, dict(x_range=(-3.0, 3.0), discontinuities=[-HALF_PI, HALF_PI]),
     [0, 30, 57, 58, 59, 60, 100, 150, 181, 182, 183, 200, 239, 240], [182, 183, 200, 239], [0, 30, 57, 58]),
    ("inv_break", lambda x: 1 / x, dict(x_range=(-3.0, 3.0), discontinuities=[0.0]),
     [0, 60, 119, 120, 121, 150, 200, 240], [121, 150, 200], [0, 60, 119]),
]
PICTURES = {"tan_breaks": {30, 100, 182, 200, 239}, "inv_break": {60, 121, 150, 200}}
release = json.load(open(RELEASE))


def run(*a):
    return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True).stdout


def build(scene, stem):
    w, p = OUT / f"{stem}.wire", OUT / f"{stem}.pldn"
    w.write_bytes(scene.to_wire())
    run(PLD, "build", w, "-o", p)
    return p


def render(package, frame, stem):
    pdl, prefix = OUT / f"{stem}.pdl", OUT / stem
    try:
        run(BIN / "pld-overlay-pdl", package, "--frame", frame, "--size", f"{W}x{H}", "--out", pdl)
        run(BIN / "pld-tier0", "render", pdl, "--out", prefix, "--frames", "0")
    except subprocess.CalledProcessError as e:
        return None, f"{P(e.cmd[0]).name} exited {e.returncode}: {(e.stderr or '').strip()[-200:]}"
    (raw,) = OUT.glob(f"{stem}_f*_s*.f32")
    rgba = np.fromfile(raw, dtype="<f4").reshape(H, W, 4)
    raw.unlink()
    pdl.unlink()
    return np.round(np.clip(rgba[:, :, :3], 0.0, 1.0) * 255).astype(np.uint8), None


def reader(node):
    d = Dot(radius=0.05, color=PURE_RED, key="dot")
    b = lambda k: node.read_box("anchor", k)  # noqa: E731
    d.node.translation = (b(3) + 0.1 + 0.05, (b(1) + b(4)) / 2, 0.0)
    return d


def dot_at(package, frames):
    ids = {n.get("key"): str(n["id"]) for n in json.loads(run(PLD, "dump", package))["composition"]["nodes"]}
    out = []
    for line in run(PLD, "evaluate", package, "--frames", frames).splitlines():
        e = json.loads(line)
        out.append([float.fromhex(e["nodes"][ids["dot"]]["world"][k]) for k in (12, 13)])
    return out


def red(img):
    if img is None:
        return None
    r = measure.read(img, "red")
    return None if r is None else [r["x"], r["y"]]


def png(path, a):
    h, w, _ = a.shape
    raw = b"".join(b"\x00" + a[y].tobytes() for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def small(a):
    return a.reshape(H // 4, 4, W // 4, 4, 3).mean((1, 3)).astype(np.uint8)


def px(p, q):
    return None if p is None or q is None else max(abs(p[0] - q[0]), abs(p[1] - q[1])) / measure.PIXEL


doc = {}
fmt = lambda v: "none" if v is None else "(%.4f, %.4f)" % tuple(v)  # noqa: E731
with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
    for name, fn, kw, frames, after, before in CASES:
        g = Axes().plot(fn, key="plot", color=WHITE, **kw)
        s = Scene(fps=60)
        s.add(reader(g.node))
        s.timeline = Create(g, rate_func=linear, run_time=FRAMES / 60, key="reveal")
        pk = build(s, f"{LABEL}_{name}")
        dots = dot_at(pk, f"0:{FRAMES + 1}")
        row = doc[name] = {}
        print(f"== {LABEL} {name}", flush=True)
        for j in frames:
            img, err = render(pk, j, f"{LABEL}_{name}_{j}")
            rel = release[name].get(str(j)) or {}
            drawn = red(img)
            row[j] = dict(dot=dots[j], drawn=drawn, error=err, release_dot=rel.get("dot"), release_drawn=rel.get("drawn"),
                          drawn_vs_release_px=px(drawn, rel.get("drawn")),
                          stretch="after the last pole" if j in after else "before the first pole" if j in before
                          else "the end" if j == FRAMES else "at the pole" if name == "inv_break"
                          else "between the poles")
            if img is not None and j in PICTURES[name]:
                png(OUT / f"{LABEL}_{name}_{j}.png", small(img))
            d = row[j]["drawn_vs_release_px"]
            print(f"  {j:3d} [{row[j]['stretch']}]: dot {fmt(dots[j])}, drawn at {fmt(drawn)}"
                  f" | release drawn at {fmt(rel.get('drawn'))}" + ("" if d is None else f", {d:.3f} px apart")
                  + (f" | {err}" if err else ""), flush=True)
json.dump(doc, open(OUT / f"b5_{LABEL}.json", "w"), indent=1)
