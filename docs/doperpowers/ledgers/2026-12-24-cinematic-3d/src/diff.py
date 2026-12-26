"""diff.py ref.png img...: mean OKLab difference times 100 after a 1.2 px blur, share of pixels over 2, 99th percentile (the 3D light study's measure)"""
import sys, numpy as np, cv2
def ok(f):
    a = cv2.imread(f)[:, :, ::-1].astype(np.float32) / 255; a = np.where(a <= .04045, a / 12.92, ((a + .055) / 1.055) ** 2.4).astype(np.float32); a = cv2.GaussianBlur(a, (0, 0), 1.2)
    l = np.cbrt(a @ np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]], np.float32).T); return l @ np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .7827717662, -.8086757660]], np.float32).T
r = ok(sys.argv[1])
for f in sys.argv[2:]: d = np.linalg.norm(ok(f) - r, axis=-1) * 100; print(f"{f.split('/')[-1]:22s} mean {d.mean():5.2f}  over 2: {(d > 2).mean() * 100:5.1f}%  p99 {np.percentile(d, 99):5.1f}")
