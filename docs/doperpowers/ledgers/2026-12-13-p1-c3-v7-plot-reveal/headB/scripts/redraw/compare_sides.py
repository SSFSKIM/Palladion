"""B2/B5 redraw (C3 V7 head B): the new run against the f7a962182 run, with head and trunk kept apart, since both
moved (head f7a962182 -> c96da96a5; trunk main cbdcfcf9a -> 700b824ff, which carries A2, M3b and the static draws).
  1. Head side: B2's head_vs_release and alpha1_equals_whole_pixels_differ per case and frame, the head's pictures
     (out-post head_*.png), and b5_head.json and B5's head pictures. A difference here is the one that matters.
  2. Trunk side: B2's trunk_vs_release, b5_trunk.json and B5's trunk pictures.
  3. Head against the new trunk: B2's pixels_differ, largest_code and head_vs_trunk; every frame where the old run had
     head = trunk (0 pixels) is checked to still hold.
    python3 compare_sides.py <old out-post> <new out-post> <old out-b5> <new out-b5>"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from compare_redraw import png_pixels, walk  # noqa: E402

import numpy as np  # noqa: E402

OP, NP, O5, N5 = (Path(a) for a in sys.argv[1:5])
b2o, b2n = json.load(open(OP / "b2_frames.json")), json.load(open(NP / "b2_frames.json"))
HEAD, TRUNK, PAIR = ("head_vs_release", "alpha1_equals_whole_pixels_differ"), ("trunk_vs_release",), \
    ("pixels_differ", "largest_code", "head_vs_trunk")


def fields(keys):
    out = []
    for case in sorted(set(b2o) | set(b2n)):
        fo, fn = b2o.get(case, {}), b2n.get(case, {})
        for j in sorted(set(fo) | set(fn), key=lambda x: int(x)):
            a, b = fo.get(j), fn.get(j)
            if a is None or b is None:
                out.append(f"  {case} frame {j}: only in {'new' if a is None else 'old'}"); continue
            for k in keys:
                if a.get(k) != b.get(k):
                    out.append(f"  {case} frame {j} {k}: {a.get(k)} -> {b.get(k)}")
    return out


def pictures(old, new, prefix):
    out, same = [], 0
    for p in sorted(set(x.name for x in old.glob(prefix + "*.png")) | set(x.name for x in new.glob(prefix + "*.png"))):
        a, b = old / p, new / p
        if not a.exists() or not b.exists():
            out.append(f"  {p}: only in {'new' if b.exists() else 'old'}"); continue
        if a.read_bytes() == b.read_bytes():
            same += 1; continue
        pa, pb = png_pixels(a.read_bytes()), png_pixels(b.read_bytes())
        d = np.abs(pa - pb).max(axis=2)
        out.append(f"  {p}: {int((d > 0).sum())} pixels differ (quarter size), largest {int(d.max())} codes")
    return out, same


def b5(name):
    a, b = json.load(open(O5 / name)), json.load(open(N5 / name))
    return [f"  {p}: {x} -> {y}" for p, x, y in walk(a, b)]


print("== 1. Head side")
h = fields(HEAD)
hp, hs = pictures(OP, NP, "head_")
h5 = b5("b5_head.json")
h5p, h5s = pictures(O5, N5, "head_")
print(f"B2 head readings: {'identical' if not h else f'{len(h)} differ'}"); print("\n".join(h[:60]))
print(f"B2 head pictures: {hs} identical" + (f", {len(hp)} differ" if hp else "")); print("\n".join(hp))
print(f"b5_head.json: {'identical' if not h5 else f'{len(h5)} values differ'}"); print("\n".join(h5[:60]))
print(f"B5 head pictures: {h5s} identical" + (f", {len(h5p)} differ" if h5p else "")); print("\n".join(h5p))
print("== 2. Trunk side (main cbdcfcf9a -> 700b824ff)")
t = fields(TRUNK)
t5 = b5("b5_trunk.json")
t5p, t5s = pictures(O5, N5, "trunk_")
print(f"B2 trunk readings: {'identical' if not t else f'{len(t)} differ'}"); print("\n".join(t[:60]))
print(f"b5_trunk.json: {'identical' if not t5 else f'{len(t5)} values differ'}"); print("\n".join(t5[:60]))
print(f"B5 trunk pictures: {t5s} identical" + (f", {len(t5p)} differ" if t5p else "")); print("\n".join(t5p))
print("== 3. Head against the new trunk")
pr = fields(PAIR)
print(f"B2 head-vs-trunk fields: {'identical' if not pr else f'{len(pr)} differ'}"); print("\n".join(pr[:60]))
held = [(c, j) for c, fr in b2o.items() for j, v in fr.items() if v.get("pixels_differ") == 0]
broke = [(c, j, b2n.get(c, {}).get(j, {}).get("pixels_differ")) for c, j in held
         if b2n.get(c, {}).get(j, {}).get("pixels_differ") != 0]
print(f"frames where the old run had head = trunk: {len(held)}; still 0 pixels: {len(held) - len(broke)}")
for c, j, px in broke:
    print(f"  {c} frame {j}: now {px} pixels")
head_moved = bool(h or hp or h5 or h5p)
print("HEAD SIDE IDENTICAL" if not head_moved else "HEAD SIDE DIFFERS")
sys.exit(1 if head_moved else 0)
