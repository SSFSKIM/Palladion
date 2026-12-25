"The three painted skies of shot 1 (.exr) as 8-bit pictures with their own top brightness, for shot1_engine.py:  python3 shot1_engine_tex.py <folder of sky, flash, flash2.exr> data/s1tex.npz"
import OpenEXR, numpy as np, os, sys
A = os.path.join(sys.argv[1], ""); out = {}; tops = []
for n in ("sky", "flash", "flash2"):
    c = OpenEXR.File(A + n + ".exr").channels(); k = next(iter(c)); a = np.array(c[k].pixels)[..., :3].astype(np.float32); print(n, a.shape, a.max(), np.quantile(a, .999), a.mean((0, 1))); top = float(np.quantile(a, .9998)); tops.append(top); out[n] = (np.sqrt(np.clip(a / top, 0, 1)) * 255 + np.random.default_rng(1).random(a.shape)).clip(0, 255).astype(np.uint8)
np.savez(sys.argv[2], tops=np.array(tops), **out)
