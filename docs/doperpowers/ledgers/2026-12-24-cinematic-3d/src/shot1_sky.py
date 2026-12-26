"""The sky plates of shot 1, once: three generated pictures of the same cloud (still, lightning inside it, sheet lightning behind it) made linear,
their lights given back the range a picture loses. venv/bin/python src/shot1_sky.py <dir with the png> -> assets/s1/*.exr"""
import os, sys, numpy as np, cv2, OpenEXR
D = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets", "s1")
def lin(p): a = cv2.imread(p)[:, :, ::-1].astype(np.float32) / 255; a = cv2.bilateralFilter(a, 5, .04, 2); a = cv2.resize(a, None, fx=2, fy=2, interpolation=cv2.INTER_CUBIC).clip(0, 1); return np.where(a <= .04045, a / 12.92, ((a + .055) / 1.055) ** 2.4)
def save(n, a): OpenEXR.File({"compression": OpenEXR.ZIP_COMPRESSION, "type": OpenEXR.scanlineimage}, {"RGB": np.ascontiguousarray(a.astype(np.float16))}).write(os.path.join(D, n))
if __name__ == "__main__":
    s, a, b = (lin(os.path.join(sys.argv[1], f"s1_{k}.png")) for k in ("sky", "flash", "flash2")); lum = lambda x: x @ np.array([.21, .72, .07])
    open_ = lambda x, k: x / (1 + k - np.minimum(lum(x), 1))[..., None] ** 1.0
    save("sky.exr", open_(s, .25)); A = np.clip(a - s, 0, None); y, x = np.mgrid[0:A.shape[0], 0:A.shape[1]] / A.shape[0]; w = np.exp(-(((x - 1.24) / .50) ** 2 + ((y - .36) / .40) ** 2) ** 1.5); m = cv2.GaussianBlur(w, (0, 0), 9)[..., None]
    save("flash.exr", open_(A * m, .06)); save("flash2.exr", open_(np.clip(b - s * .8, 0, None), .06)); print("sky ready")
