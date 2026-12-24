"""python judge.py CASE FORM,FORM... [x,y,w,h,zoom]   errors against the counted picture, over the pixels that a line touches; a strip: truth, truth
of the width as it is, today, the forms; below them the errors' size (four times)"""
import sys, os, struct, numpy as np; from pathlib import Path; from see import *
R = Path(__file__).resolve().parent; n = sys.argv[1]; forms = sys.argv[2].split(","); H = struct.unpack("<3i", open(R / f"cases/{n}.case", "rb").read(12)); w, h = H[1:]
G = lambda p: load(R / p, w, h); T = {"exact": G(f"truth/{n}.w"), "as it is": G(f"truth/{n}.s"), "today": G(f"truth/{n}.t"), **{f: G(f"out/{n}.{f}") for f in forms}}; bare = G(f"truth/{n}.n")
on = np.abs(enc(T["exact"][..., :3]) - enc(bare[..., :3])).max(-1) > 1 / 255; print(f"{n}: a line touches {on.mean() * 100:.0f}% of the pixels; RMS of 255, OKLab x100 mean and worst hundredth, mean brightness against the exact one")
for k, p in T.items():
    if k == "exact": continue
    print(f"  {k:<12}" + "  ".join(f"{x:6.2f}" for x in off(p, T["exact"], on)) + f"   {(p[..., :3][on].sum() / T['exact'][..., :3][on].sum()):.3f}")
if len(sys.argv) > 3:
    x, y, cw, ch, z = map(int, sys.argv[3].split(",")); C = lambda a: np.repeat(np.repeat(a[y:y + ch, x:x + cw, :3], z, 0), z, 1); gap = np.ones((ch * z, 4, 3)); top, low = [], []
    for k, p in T.items(): top += [C(enc(p)), gap]; low += [C(np.clip(np.abs(enc(p) - enc(T["exact"])) * 4, 0, 1)), gap]
    os.makedirs(R / "png", exist_ok=True); png(R / f"png/{n}.png", np.concatenate([np.concatenate(top, 1), np.concatenate(low, 1)], 0))
