"fit the even fill to the target's linear pixels: T = B0 + f * X, a channel at a time, over what the candle doesn't burn out"
import sys, numpy as np, OpenEXR
def L(p):
    with OpenEXR.File(p) as e: c = e.channels(); k = next(n for n in ("RGB", "RGBA", "Combined.RGB", "Combined.RGBA") if n in c); return np.array(c[k].pixels)[..., :3].astype(float)
T, B0, Ba = (L(p) for p in sys.argv[1:4]); a = np.array([float(x) for x in sys.argv[4].split(",")]); m = (T.max(-1) < .5) & (np.arange(T.shape[1])[None] < T.shape[1] * .88)
d, X = T - B0, Ba - B0
print("mean target", T[m].mean(0).round(5), "without fill", B0[m].mean(0).round(5), "with", Ba[m].mean(0).round(5)); print("FILL", (a * d[m].mean(0) / X[m].mean(0)).round(5))
