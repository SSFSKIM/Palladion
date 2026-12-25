"""python judge.py CASE sharp|blur FORM,FORM... [x,y,w,h,zoom PNG]   errors against the counted picture over the pixels that a copy touches: RMS in steps of 255; the same after a mean over 4 x 4 pixels
(what is off as a whole and not grain); OKLab x 100, mean and worst hundredth; mean brightness against the exact one. Pixels where the
solids have an edge of their own are left out: the engine's last step has a rule for those. exact mean: the exact light and cover of the pixel, developed once: as near as a form that hands on the mean can come. A strip: exact, today, the forms; below, the errors four times enlarged."""
import sys, os, struct, numpy as np; from pathlib import Path; from see import *
def film(c):
    A = np.array([[.544814746, .373787398, .0813978551], [.140416948, .754137555, .105445497], [.0888104196, .178871756, .732317824]]); O = np.array([[1.29171069, -.259251839, -.0324588477], [-.205037121, 1.23749597, -.0324588477], [-.205037121, -.259251839, 1.46428896]]); B = np.array([[1.660491, -.587641139, -.0728498633], [-.124550475, 1.1328999, -.0083494226], [-.0181507634, -.100578898, 1.11872966]])
    x = np.clip((np.log2(np.maximum(np.maximum(c, 0) @ A.T, 1e-10)) + 12.969008) / 16.499999, 0, 1); y = x * -17.86 + 78.01
    for k in (-126.7, 92.06, -28.72, 4.361, -.1718, .002857): y = y * x + k
    return np.clip(np.maximum(np.maximum(y, 0) ** 1.2 @ O.T, 0) ** 2.2 @ B.T, 0, 1)
def place(m, bg): w = np.clip(m[..., 3:], 0, 1); k = np.clip(bg, 0, 1); return np.concatenate([(1 - w) * bg + (1 - k) * film(m[..., :3]) + k * w * film(m[..., :3] / np.maximum(w, 1e-6)), 0 * w + 1], -1)
R = Path(__file__).resolve().parent; n, how = sys.argv[1:3]; forms = [f for f in sys.argv[3].split(",") if f]; H = struct.unpack("<8i8f", open(R / f"cases/{n}.case", "rb").read(64)); w, h = H[1:3]; bg = np.array(H[11:14]); s = "s" if how == "sharp" else ""
G = lambda p: load(R / p, w, h); M = lambda p: place(load(R / p, w, h, 1), bg); T = {"exact": G(f"truth/{n}.w{s}"), "exact mean": M(f"truth/{n}.w{s}"), "today": G(f"truth/{n}.t{s}"), **{f: G(f"out/{n}.{f}") for f in forms}}; bare = G(f"truth/{n}.n{s}"); E = enc(T["exact"][..., :3]); on = np.abs(E - enc(bare[..., :3])).max(-1) > 1 / 255
on &= np.abs(enc(bare[..., :3]) - enc(M(f"truth/{n}.n{s}")[..., :3])).max(-1) < 1.5 / 255; few = lambda a: a[:h // 4 * 4, :w // 4 * 4].reshape(h // 4, 4, w // 4, 4, -1).mean((1, 3)); on4 = few(on[..., None] * 1.)[..., 0] > .5; print(f"{n} {how}: a copy touches {on.mean() * 100:.0f}% of the pixels")
for k, p in T.items():
    if k == "exact": continue
    a, b, c = off(p, T["exact"], on); e4 = (few(enc(p[..., :3])) - few(E))[on4] * 255; print(f"  {k:<16}{a:7.2f} {np.sqrt((e4 ** 2).mean()):7.2f}   {b:6.2f} {c:6.2f}   {(p[..., :3][on].sum() / T['exact'][..., :3][on].sum()):.3f}")
if len(sys.argv) > 5:
    x, y, cw, ch, z = map(int, sys.argv[4].split(",")); C = lambda a: np.repeat(np.repeat(a[y:y + ch, x:x + cw, :3], z, 0), z, 1); gap = np.ones((ch * z, 4, 3)); top, low = [], []
    for k, p in T.items(): top += [C(enc(p)), gap]; low += [C(np.clip(np.abs(enc(p) - enc(T["exact"])) * 4, 0, 1)), gap]
    png(sys.argv[5], np.concatenate([np.concatenate(top, 1), np.concatenate(low, 1)], 0))
