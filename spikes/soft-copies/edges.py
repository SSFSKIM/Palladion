"""python edges.py CASE sharp|blur FORM,...   what the judge leaves out: errors within 4 pixels of a jump in the solids' depth, where a copy lies over them. The solids' own edge is averaged as light in the runner
where the engine develops each place, so every form is compared with the exact mean light developed once, and with the exact mean of the solids under it: only the crowd's share of the error is left."""
import sys, struct, numpy as np; from pathlib import Path; from see import *
sys.argv, args = [sys.argv[0], sys.argv[1], sys.argv[2], ""], sys.argv[1:]; import io, contextlib
with contextlib.redirect_stdout(io.StringIO()): import judge as J
n, how, forms = args[0], args[1], args[2].split(","); s = J.s; w, h = J.w, J.h; R = J.R
Z = np.fromfile(R / f"truth/{n}.n4", "<f4", w * h * 4, offset=2 * w * h * 16).reshape(h, w, 4); lo, hi = Z.min(-1), Z.max(-1)
for ax in (0, 1):
    for k in (1, 1, 1, 1): lo = np.minimum(lo, np.minimum(np.roll(lo, k, ax), np.roll(lo, -k, ax))); hi = np.maximum(hi, np.maximum(np.roll(hi, k, ax), np.roll(hi, -k, ax)))
E, B = J.M(f"truth/{n}.w{s}"), J.M(f"truth/{n}.n{s}"); band = (hi > lo * 1.05) & (np.abs(enc(E[..., :3]) - enc(B[..., :3])).max(-1) > 4 / 255)
print(f"{n} {how}: {band.mean() * 100:.1f}% of the pixels lie within 4 of a solid's outline with copies over them: RMS, worst hundredth, worst, in steps of 255")
for f in forms: p = load(R / f"out/{n}.{f}", w, h); e = np.abs(enc(p[..., :3]) - enc(E[..., :3])).max(-1)[band] * 255; print(f"  {f:<22}{np.sqrt((e ** 2).mean()):6.2f} {np.percentile(e, 99):6.2f} {e.max():6.1f}")
