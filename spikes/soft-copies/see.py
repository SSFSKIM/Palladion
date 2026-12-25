"""python see.py OUT.png FILE:W:H ... : pictures side by side (first W*H float4 of each, display-linear); python -c 'from see import *' for the measures."""
import sys, zlib, struct, numpy as np
def load(p, w, h, k=0): return np.fromfile(p, "<f4", count=w * h * 4, offset=k * w * h * 16).reshape(h, w, 4)
def enc(x): x = np.clip(x, 0, 1); return np.where(x <= .0031308, 12.92 * x, 1.055 * np.maximum(x, 1e-9) ** (1 / 2.4) - .055)
def png(p, a):
    a = (np.clip(a, 0, 1) * 255 + .5).astype(np.uint8); h, w = a.shape[:2]; raw = b"".join(b"\0" + a[y].tobytes() for y in range(h)); ck = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d)); open(p, "wb").write(b"\x89PNG\r\n\x1a\n" + ck(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + ck(b"IDAT", zlib.compress(raw, 6)) + ck(b"IEND", b""))
def lab(x):
    m = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]]); n = np.array([[.2104542553, .793617785, -.0040720468], [1.9779984951, -2.428592205, .4505937099], [.0259040371, .7827717662, -.808675766]]); return np.cbrt(np.maximum(x, 0) @ m.T) @ n.T
def off(a, b, where=None):
    """RMS in steps of 255, OKLab distance x100: mean and worst hundredth, over the pixels `where`"""
    w = np.ones(a.shape[:2], bool) if where is None else where; e = (enc(a[..., :3]) - enc(b[..., :3]))[w] * 255; d = np.linalg.norm(lab(a[..., :3]) - lab(b[..., :3]), axis=-1)[w] * 100; return float(np.sqrt((e ** 2).mean())), float(d.mean()), float(np.percentile(d, 99))
if __name__ == "__main__":
    ims = [enc(load(p, int(w), int(h))[..., :3]) for p, w, h in (x.split(":") for x in sys.argv[2:])]; png(sys.argv[1], np.concatenate(ims, 1))
