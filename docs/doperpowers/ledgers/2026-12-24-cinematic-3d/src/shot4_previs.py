"""shot4_previs.py out_dir scale f,f,f [air=1]: the plan drawn with numpy alone: ball, sun, cloud as paint, air by formula, lines. Seconds a frame"""
import os, sys, numpy as np, cv2
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import shot4_plan as P, shot4_air as Air; from concurrent.futures import ProcessPoolExecutor
O = os.path.expanduser("~/cin3d/assets/s4/"); G = None
def load():
    global G
    g = cv2.imread(O + "ground.jpg", cv2.IMREAD_REDUCED_COLOR_4)[..., ::-1].astype(np.float32) / 255; c = cv2.imread(O + "cloud_all.png", -1).astype(np.float32) / 65535; G = (np.where(g < .04, g / 12.9, ((g + .055) / 1.055) ** 2.4), cv2.resize(c, g.shape[1::-1]), cv2.resize(cv2.imread(O + "coast.png", -1).astype(np.float32) / 65535 * 8 - 4, g.shape[1::-1]))
def one(a):
    f, out, s, do_air = a; cv2.setNumThreads(1)
    if G is None: load()
    t = f / P.FPS; w, h = int(1920 * s), int(1080 * s); e, R, fo = P.axes(t); X = ((np.arange(w) + .5) / w * 2 - 1) * 18 / fo; Y = (1 - (np.arange(h) + .5) / h * 2) * 18 / fo * h / w
    d = np.stack(np.broadcast_arrays(X[None], Y[:, None], -1.), -1); d /= np.linalg.norm(d, axis=-1, keepdims=True); d = d @ R.T; b = d @ e; q = b * b - e @ e + 1; hit = (q > 0) & (b < 0); im = np.zeros((h, w, 3))
    p = e + d[hit] * (-b[hit] - np.sqrt(q[hit]))[:, None]; lon = np.degrees(np.arctan2(p[:, 1], p[:, 0])); lat = np.degrees(np.arcsin(np.clip(p[:, 2], -1, 1))); H, W = G[1].shape; mx, my = ((lon + 180) / 360 * W - .5).astype(np.float32)[None], ((90 - lat) / 180 * H - .5).astype(np.float32)[None]
    samp = lambda T: np.concatenate([cv2.remap(T, mx[:, i:i + 30000], my[:, i:i + 30000], cv2.INTER_LINEAR, borderMode=cv2.BORDER_WRAP)[0] for i in range(0, mx.shape[1], 30000)])
    sun = P.sun(t); mu = p @ sun; T = Air.daylight(mu); c = samp(G[1])[:, None] * P.cloud(t); alb = samp(G[0]) * (1 - c) + .85 * c; hv = P.unit(sun - d[hit]); sea = (samp(G[2]) < 0)[:, None]
    lit = alb * np.maximum(mu, 0)[:, None] * T + sea * (1 - c) * .05 * np.exp(-((1 - np.maximum((hv * p).sum(1), 0)) / .02))[:, None] * T * 6; m = P.drawn(t, 90 - lat)[:, None]; day = .16 + .84 * P.smooth(-.12, .3, mu)[:, None]
    cs = samp(G[2])[:, None]; px = 1.2 * np.linalg.norm(p - e, axis=1)[:, None] / (fo / 36 * w) * 57.3; line = np.clip(1.5 - np.abs(cs) / px, 0, 1); dg = np.where(cs > 0, np.array([.020, .034, .060]), np.array([.0065, .013, .027])) * day * 1.6 + line * .10 * (.4 + .6 * day); im[hit] = lit * (1 - m) + dg * m
    if do_air: L, Th = Air.air(e, d, sun, 1., n=8, power=3.14); k = float(P.air(t)); im = im * (1 - k + k * Th) + L * k
    acc = np.zeros((h, w, 3), np.float32)
    def lines(p3, col, wd):
        r = np.linalg.norm(p3, axis=-1); q, z = P.project(p3, t, w, h); v = P.unit(p3 - e); bb = v @ e; hid = (bb * bb - e @ e + 1 > 0) & (np.linalg.norm(p3 - e, axis=-1) > -bb - np.sqrt(np.maximum(bb * bb - e @ e + 1, 0)) + 1e-3)
        for i in range(len(q) - 1):
            if z[i] > .02 and z[i + 1] > .02 and not hid[i] and np.abs(q[i:i + 2]).max() < 9000: cv2.line(acc, tuple((q[i] * 16).astype(int).tolist()), tuple((q[i + 1] * 16).astype(int).tolist()), tuple(col[i] if np.ndim(col[0]) else col), wd, cv2.LINE_AA, 4)
    x = np.linspace(0, float(P.sailed(t)), 160); lines(P.track(x) * 1.002, (1., .62, .16), 2); lat = np.linspace(0, 88, 60); no = float(P.noon(t))
    for k in range(24):
        lo = -15. * k; u = lat / 88; cm = P.comes(t, lo, u); lines(P.geo(lo, lat, 1 + .045 * P.stands(t, lo, u)), [(.30 * c, .36 * c, .45 * c) for c in cm], 1)
    cm = P.comes(t, 0., lat / 88); lines(P.geo(no, lat, 1 + .05 * P.stands(t, 0., lat / 88)), [(1.4 * c, .85 * c, .25 * c) for c in cm], 3)
    im = im + acc; im = im / (1 + im * .35); im = np.where(im < .0031, 12.92 * im, 1.055 * np.maximum(im, 1e-9) ** (1 / 2.4) - .055); cv2.imwrite(f"{out}/{f:04d}.png", (im[..., ::-1] * 255).clip(0, 255).astype(np.uint8)); return f
if __name__ == "__main__":
    out, s, fr = sys.argv[1:4]; os.makedirs(out, exist_ok=True); a = "air=0" not in sys.argv; fr = [int(x) for x in fr.split(",")] if "," in fr else list(range(0, P.N, int(fr))) if fr != "all" else list(range(P.N))
    for f in os.listdir(out): os.remove(f"{out}/{f}")
    with ProcessPoolExecutor(12) as ex: list(ex.map(one, [(f, out, float(s), a) for f in fr]))
