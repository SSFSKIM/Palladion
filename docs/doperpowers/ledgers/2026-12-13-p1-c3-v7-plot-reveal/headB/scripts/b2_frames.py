"""B2 (C3 V7 head B; on palladion-cpu: the smooth cases at ec4bc9cc9 on 2026-12-13 at 07:30Z; every case after the A2
merge, 7f363f177, on 2026-12-14 at 04:28Z, out/b2_frames.txt and .json; the pole cases without A2, cd03eaeab, at 04:24Z,
out/b2_poles_without_a2.txt and .json; trunk 7444e3931 throughout): a traced plot's reveal on the built head against trunk and the release, section 9.1's
comparison with the real cut in place of the emulation. Each tree's SDK writes its wires (b2_wires.py), its pld-ir
builds them and its pld-overlay-pdl and pld-tier0 render them (CPU, 1920x1080). Read with tests/parity/measure.py
(A3's procedure): the white ink's box, whole and in the 0.6-unit window about the end that the design's engine run
used (e6b_engine.json); the release's readings are the design's Cairo run (e6_release.json). At alpha 1 the head's
frame is compared with the never-revealed plot's, pixel for pixel.
A frame a tree's tools refuse is recorded with the refusal, not compared. For the pole cases (named exception: compared
with trunk only) the head's frames either side of each pole are kept as quarter-size pictures.
    python3 b2_frames.py <before tree> <after tree> <e6b_engine.json> <e6_release.json> <out dir> [case ...]"""
import json
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path

import numpy as np

BEFORE, AFTER, E6B, E6R, OUT = (Path(a) for a in sys.argv[1:6])
ONLY = sys.argv[6:]
OUT.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(AFTER / "tests" / "parity"))
import measure  # noqa: E402

W, H = 1920, 1080
TREES = {"trunk": BEFORE, "head": AFTER}
engine_run, release = json.load(open(E6B)), json.load(open(E6R))


def run(*a, env=None):
    return subprocess.run([str(x) for x in a], check=True, capture_output=True, text=True, env=env).stdout


for label, tree in TREES.items():
    run(sys.executable, Path(__file__).with_name("b2_wires.py"), OUT / label,
        env=dict(os.environ, PYTHONPATH=str(tree / "python")))


def build(label, stem):
    tree = TREES[label]
    p = OUT / label / f"{stem}.pldn"
    run(tree / "build/release/cpp/ir/pld-ir", "build", OUT / label / f"{stem}.wire", "-o", p)
    return p


POLES = {"tan_breaks": {58, 59, 182, 183}, "tan_traced_only": {59, 182}, "inv_break": {120, 121}}
refused = {}


def render(label, package, frame):
    tree, stem = TREES[label], OUT / label / f"r{frame}"
    pdl = stem.with_suffix(".pdl")
    try:
        run(tree / "build/release/bin/pld-overlay-pdl", package, "--frame", frame, "--size", f"{W}x{H}", "--out", pdl)
        run(tree / "build/release/bin/pld-tier0", "render", pdl, "--out", stem, "--frames", "0")
    except subprocess.CalledProcessError as e:
        refused[label] = f"{Path(e.cmd[0]).name} exited {e.returncode}: {(e.stderr or '').strip()[-200:]}"
        return None
    (raw,) = (OUT / label).glob(f"r{frame}_f*_s*.f32")
    rgba = np.fromfile(raw, dtype="<f4").reshape(H, W, 4)
    raw.unlink()
    pdl.unlink()
    return np.round(np.clip(rgba[:, :, :3], 0.0, 1.0) * 255).astype(np.uint8)


def png(path, a):
    a = a.reshape(H // 4, 4, W // 4, 4, 3).mean((1, 3)).astype(np.uint8)
    h, w, _ = a.shape
    raw = b"".join(b"\x00" + a[y].tobytes() for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def reading(img, window=None):
    r = measure.read(img, "white", window)
    return None if r is None else {k: r[k] for k in ("x", "y", "width", "height")}


def worst(p, q):
    return None if p is None or q is None else max(abs(p[k] - q[k]) for k in p) / measure.PIXEL


f = lambda v: "  none" if v is None else f"{v:6.3f}"  # noqa: E731
doc = {}
for name in release:
    if ONLY and name not in ONLY:
        continue
    pk = {label: build(label, name) for label in TREES}
    whole = render("head", build("head", f"{name}_whole"), 0)
    frames = sorted(int(j) for j in release[name])
    row = doc[name] = {}
    print(f"== {name}: {len(frames)} frames", flush=True)
    for j in frames:
        win = engine_run[name]["frames"][str(j)]["window"]
        refused.clear()
        T, B = render("trunk", pk["trunk"], j), render("head", pk["head"], j)
        if T is None or B is None:
            row[j] = dict(refused=dict(refused))
            print(f"  {j:3d}: refused: {refused}", flush=True)
            continue
        if j in POLES.get(name, ()):
            png(OUT / f"head_{name}_{j}.png", B)
        d = np.abs(T.astype(int) - B.astype(int)).max(2)
        rel = release[name][str(j)]
        t_whole, b_whole = reading(T), reading(B)
        t_end, b_end = (reading(T, win), reading(B, win)) if win else (None, None)
        fr = row[j] = dict(pixels_differ=int((d > 0).sum()), largest_code=int(d.max()),
                           head_vs_trunk=[worst(b_whole, t_whole), worst(b_end, t_end)],
                           trunk_vs_release=[worst(t_whole, rel["whole"]), worst(t_end, rel.get("end"))],
                           head_vs_release=[worst(b_whole, rel["whole"]), worst(b_end, rel.get("end"))])
        if j == 240:
            fr["alpha1_equals_whole_pixels_differ"] = int((np.abs(B.astype(int) - whole.astype(int)).max(2) > 0).sum())
        print(f"  {j:3d}: trunk vs head {fr['pixels_differ']:5d} px differ, largest {fr['largest_code']:3d} | A3 head vs trunk "
              f"{f(fr['head_vs_trunk'][0])} {f(fr['head_vs_trunk'][1])} | vs release: trunk {f(fr['trunk_vs_release'][0])} "
              f"{f(fr['trunk_vs_release'][1])}, head {f(fr['head_vs_release'][0])} {f(fr['head_vs_release'][1])}"
              + (f" | alpha 1 vs never revealed: {fr['alpha1_equals_whole_pixels_differ']} px" if j == 240 else ""),
              flush=True)
if not ONLY or "create_then_shear" in ONLY:  # B7: trunk against the head only, frame for frame
    pk = {label: build(label, "create_then_shear") for label in TREES}
    row = doc["create_then_shear"] = {}
    print("== create_then_shear (B7, against trunk)", flush=True)
    for j in (0, 15, 30, 45, 60, 75, 90, 105, 120):
        T, B = render("trunk", pk["trunk"], j), render("head", pk["head"], j)
        d = np.abs(T.astype(int) - B.astype(int)).max(2)
        row[j] = dict(pixels_differ=int((d > 0).sum()), largest_code=int(d.max()),
                      head_vs_trunk=[worst(reading(B), reading(T))])
        print(f"  {j:3d}: trunk vs head {row[j]['pixels_differ']:5d} px differ, largest {row[j]['largest_code']:3d} | "
              f"A3 {f(row[j]['head_vs_trunk'][0])}", flush=True)
json.dump(doc, open(OUT / "b2_frames.json", "w"), indent=1)
