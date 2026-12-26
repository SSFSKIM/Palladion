"""Heights and depths from the public terrain tiles on AWS (Terrarium: ETOPO1, GMTED, SRTM), zoom 6, laid out by longitude and latitude -> dl4/relief.npy (m, 10800 x 5400)"""
import os, urllib.request, numpy as np, cv2; from concurrent.futures import ThreadPoolExecutor
D = os.path.expanduser("~/cin3d/dl4/terr/"); os.makedirs(D, exist_ok=True); Zm = 6; n = 2 ** Zm
def get(a):
    x, y = a; f = f"{D}{x}_{y}.png"
    for k in range(5):
        if os.path.exists(f): break
        try: b = urllib.request.urlopen(f"https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{Zm}/{x}/{y}.png", timeout=60).read(); open(f + ".p", "wb").write(b); os.replace(f + ".p", f)
        except Exception as e: err = e
    im = cv2.imread(f).astype(np.float32); return x, y, im[..., 2] * 256 + im[..., 1] + im[..., 0] / 256 - 32768
M = np.zeros((n * 256, n * 256), np.float32)
with ThreadPoolExecutor(24) as ex:
    for x, y, h in ex.map(get, [(x, y) for x in range(n) for y in range(n)]): M[y * 256:y * 256 + 256, x * 256:x * 256 + 256] = h
W, H = 10800, 5400; la = np.radians(np.clip(90 - (np.arange(H) + .5) / H * 180, -85, 85)); my = (1 - np.log(np.tan(np.pi / 4 + la / 2)) / np.pi) / 2 * n * 256 - .5; mx = (np.arange(W) + .5) / W * n * 256 - .5
M = cv2.GaussianBlur(M, (0, 0), .7); out = np.concatenate([cv2.remap(M[:, :], mx.astype(np.float32)[None].repeat(b - a, 0), my[a:b].astype(np.float32)[:, None].repeat(W, 1), cv2.INTER_LINEAR) for a, b in [(i, min(i + 900, H)) for i in range(0, H, 900)]]) ; np.save(os.path.expanduser("~/cin3d/dl4/relief.npy"), out); print(out.shape, out.min(), out.max())
