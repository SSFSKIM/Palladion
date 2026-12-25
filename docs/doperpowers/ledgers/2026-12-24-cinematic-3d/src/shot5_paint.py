"""The painter of shot 5: from plain passes (where, which way it faces, what it is, how much sun) to a painting. numpy and one C++ file; needs no Blender.

    marks = marks(v, grab, ...)        # once a shot: places on the surfaces where a brush will touch, each with its size, brush and lot; they never move on their surface
    picture = paint(v, f, g, cam, r, cam2, marks, ship, lines, size)       # one frame: a pure function of these

The order of one frame: 1 colour of every pixel (light as five flat tones a thing, chosen by hand; air by distance), also for the picture from under the water. 2 the marks: each reads
the colour at its own place, and is laid down along the form, far to near, coarse to fine; what is nearer hides it, over what is farther it may run (so silhouettes are the brush's).
3 drawn rigging. 4 mist in sheets and shafts, by depth. 5 glints, wake and birds, on twos."""
import os, ctypes, hashlib, subprocess, math, time
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); F = np.float32; A = np.asarray
K = dict(SKY=0, GROUND=1, BUSH=2, FROND=3, TRUNK=4, WALL=5, ROOF=6, WINDOW=7, WOOD=8, HULL=9, SPAR=10, SAIL=11, PENNANT=12, BOAT=13, LEAF=14, BARK=15, FLOWER=16, ROCK=17, FAR=18, CREW=19, WATER=30, BIRD=31)
def sstep(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def hexc(h): return A([(h >> 16 & 255) / 255, (h >> 8 & 255) / 255, (h & 255) / 255], F)

def lib():
    "the compiled inner loops: a built copy beside this file (s5build.sh, for a machine without a compiler), else built here"
    if hasattr(lib, "l"): return lib.l
    src = os.path.join(HERE, "shot5_paint.cpp"); h = hashlib.sha1(open(src, "rb").read()).hexdigest()[:12]; d = os.path.join(ROOT, "sim"); os.makedirs(d, exist_ok=True); so = os.path.join(HERE, f"shot5_paint-{h}.so"); so = so if os.path.exists(so) else os.path.join(d, f"shot5_paint-{h}-{os.uname().nodename}.so")
    if not os.path.exists(so): t = f"{so}.{os.getpid()}"; subprocess.run(["g++", "-O3", "-march=native", "-ffast-math", "-fopenmp", "-shared", "-fPIC", "-std=c++17", src, "-o", t], check=True); os.replace(t, so)
    lib.l = ctypes.CDLL(so); n = int(os.environ.get("PAINT_THREADS", "0")); lib.l.threads(n or min(4, os.cpu_count())); return lib.l
P_ = lambda a: None if a is None else a.ctypes.data_as(ctypes.c_void_p)
class Par(ctypes.Structure): _fields_ = [(n, ctypes.c_float) for n in "t dawn shapes hue haze edges water twos sunaz sunel sunr drift px tw".split()] + [("sun", ctypes.c_float * 3), ("skyu", ctypes.c_float), ("skyv", ctypes.c_float), ("skys", ctypes.c_float), ("pw", ctypes.c_int), ("ph", ctypes.c_int)]

# -- what the hand holds ---------------------------------------------------------------------------
_c = {}
def brushes():
    "24 real strokes cut from one generated sheet (white gouache on black): coverage, and the relief of the bristles"
    if "b" in _c: return _c["b"]
    a = load(os.path.join(ROOT, "assets", "s5", "s5_brush.png")).mean(-1); h, w = a.shape; out = []
    for r in range(6):
        for c in range(4):
            q = a[h * r // 6:h * (r + 1) // 6, w * c // 4:w * (c + 1) // 4]; on = q > .25; ys = np.flatnonzero(on.sum(1) > 6); xs = np.flatnonzero(on.sum(0) > 2); q = q[ys[0]:ys[-1] + 1, xs[0]:xs[-1] + 1]; q = resize(q[..., None], 256, 64)[..., 0]; out.append(np.stack([sstep(.12, .55, q), np.clip((q - .55) * 2 + .5, 0, 1)], -1))
    _c["b"] = np.ascontiguousarray(A(out, F)); return _c["b"]
DRY = [1, 4, 6, 11, 14, 17, 19, 21, 23]; FULL = [0, 5, 7, 10, 12, 13, 20]; SHORT = [3, 9, 15, 16]
def load(p):
    try: import OpenImageIO as oiio
    except ImportError: import cv2; return (cv2.imread(p)[..., ::-1] / 255.).astype(F)
    b = oiio.ImageBuf(p); return A(b.get_pixels(oiio.FLOAT), F)[..., :3]
def resize(a, w, h):
    "area average down, linear up"
    H, W = a.shape[:2]; k = max(1, int(min(W / w, H / h))); a = a[:H // k * k, :W // k * k].reshape(H // k, k, W // k, k, -1).mean((1, 3)); H, W = a.shape[:2]; y, x = np.clip((np.arange(h) + .5) * H / h - .5, 0, H - 1.001), np.clip((np.arange(w) + .5) * W / w - .5, 0, W - 1.001); j, i = y.astype(int), x.astype(int); v, u = (y - j)[:, None, None], (x - i)[None, :, None]; j1, i1 = np.minimum(j + 1, H - 1), np.minimum(i + 1, W - 1)
    return ((a[j][:, i] * (1 - u) + a[j][:, i1] * u) * (1 - v) + (a[j1][:, i] * (1 - u) + a[j1][:, i1] * u) * v).astype(F)
def blur(a, s):
    r = int(3 * s); k = np.exp(-.5 * (np.arange(-r, r + 1) / s) ** 2); k /= k.sum(); a = np.pad(a, ((r, r), (0, 0)), "edge"); a = sum(k[i] * a[i:a.shape[0] - 2 * r + i] for i in range(2 * r + 1)); a = np.pad(a, ((0, 0), (r, r)), "edge"); return sum(k[i] * a[:, i:a.shape[1] - 2 * r + i] for i in range(2 * r + 1))
def plate():
    "the painted sky and which way its paint runs"
    if "s" not in _c:
        a = np.ascontiguousarray(load(os.path.join(ROOT, "assets", "s5", "s5_sky2.png"))); l = blur(resize(a, 384, 216).mean(-1), 1.2); gy, gx = np.gradient(l); jx, jy, jj = blur(gx * gx, 5), blur(gy * gy, 5), blur(gx * gy, 5); th = .5 * np.arctan2(2 * jj, jx - jy) + math.pi / 2; _c["s"] = (a, th.astype(F))
    return _c["s"]

def detail():
    "how much goes on in the sky there, 0 to 1: broad marks stay out of it"
    if "d" not in _c: l = blur(resize(plate()[0], 384, 216).mean(-1), 1.); gy, gx = np.gradient(l); e = blur(np.hypot(gx, gy), 3); _c["d"] = np.clip(e / np.quantile(e, .96), 0, 1)
    return _c["d"]
def unlook(rgb):
    "light that finish.py's look=vivid turns into exactly these codes"
    x = np.clip(rgb, 0, 1).astype(np.float64); x = x * np.minimum(1, .975 / np.maximum(x.max(-1, keepdims=True), 1e-6)); y = np.where(x <= .04045, x / 12.92, ((x + .055) / 1.055) ** 2.4); d = .24; to = y.max(-1, keepdims=True); top = np.where(to >= .76, d * d / np.maximum(1 - to, 1e-3) - d + .76, to); w = 1 - 1 / (.15 * (top - to) + 1); c = (y - to * w) / (1 - w); c = np.maximum(c, 0) * top / np.maximum(to, 1e-6); low = c.min(-1, keepdims=True); full = np.where(low < .04, np.sqrt(low / 6.25), low + .04); return (c + full - low).astype(F)
def save(p, rgb):
    a = np.ascontiguousarray(unlook(rgb))
    try: import OpenImageIO as oiio
    except ImportError:
        import OpenEXR; OpenEXR.File({"compression": OpenEXR.ZIP_COMPRESSION, "type": OpenEXR.scanlineimage}, {"RGB": a.astype(np.float16)}).write(p); return
    pass; s = oiio.ImageSpec(a.shape[1], a.shape[0], 3, oiio.HALF); t = p[:-4] + ".part.exr"; o = oiio.ImageOutput.create(t); o.open(t, s); o.write_image(a); o.close(); os.replace(t, p)

# -- the script of the shot ------------------------------------------------------------------------
SUN_AZ, SUN_R, SUN = -.118, .029, (75., 300., 140.)
def par(v, t, px, W):
    q = Par(); a, _ = plate(); q.t = t; q.shapes, q.hue, q.haze, q.edges, q.water, q.twos = [float(v.on(k)) for k in ("shapes", "shadowhue", "haze", "edges", "waterstrokes", "twos")]; q.water = q.water if v.on("marks") else 0.; q.dawn = 0. if v.on("dawn") else 1.; q.tw = float(sstep(.3, 5.6, t)) if v.on("dawn") else 1.
    q.sunaz = SUN_AZ + .0035 * t; q.sunel = .148 + .064 * float(sstep(-1.0, 6.0, t)); q.sunr = SUN_R; q.drift = .0016 * t; q.px = px; q.sun[:] = SUN; q.skyu, q.skyv, q.skys = .34 + .118 * SKYS, .60 + .185 * SKYS * a.shape[1] / a.shape[0], SKYS; q.pw, q.ph = a.shape[1], a.shape[0]; return q
SKYS = .95
#        y,   x0,   x1, fade, top, soft, scale, strength, warmth, bottom   (far to near)
MIST = [(1420, -900, 1400, 80, 100, 44, 420, .90, .35, 0), (860, -500, 900, 60, 56, 24, 260, .92, .45, 0), (540, -300, 420, 40, 19, 11, 170, .75, .85, 0), (392, -330, -10, 26, 58, 18, 90, .80, .70, 0),
        (262, -260, -52, 14, 62, 7, 80, .72, .45, 44), (250, -230, -20, 16, 24, 10, 74, .85, .30, 0), (236, 40, 260, 9, 24, 9, 60, .80, .30, 0), (168, 78, 260, 8, 13, 4, 50, .62, .10, 3), (214, -230, -50, 14, 21, 6, 56, .72, .10, 7)]

# -- the marks -------------------------------------------------------------------------------------
#            length width cover spill relief jitter bend
HAND = {K["GROUND"]: (34, 11, 1.7, 1, .16, .030, .05), K["BUSH"]: (23, 11, 2.6, 1, .16, .040, .10), K["FAR"]: (44, 12, 1.8, 1, .12, .018, .05), K["ROCK"]: (24, 11, 2.0, 1, .18, .030, .03), K["WALL"]: (22, 9, 1.1, 0, .12, .022, 0), K["ROOF"]: (20, 7, 1.4, 0, .16, .035, 0), K["HULL"]: (30, 6, 1.3, 0, .16, .025, .02), K["SAIL"]: (42, 12, 1.4, 0, .10, .016, .04),
        K["BOAT"]: (14, 5, 1., 0, .12, .02, 0), K["LEAF"]: (120, 24, 2.2, 1, .20, .035, .05), K["BARK"]: (50, 17, 2.2, 1, .20, .026, .10), K["FROND"]: (70, 14, 1.8, 1, .18, .03, .03), K["FLOWER"]: (30, 13, 2.0, 1, .16, .02, .06)}
def where(cam, P, W, H):
    q = P - cam[:3]; d = q @ cam[9:12]; e = np.maximum(d, .05); return (.5 + cam[12] * (q @ cam[3:6]) / e) * W, H * .5 - W * cam[12] * (q @ cam[6:9]) / e, d
def rays(cam, W, H): x, y = np.meshgrid((np.arange(W) + .5) / W - .5, ((np.arange(H) + .5) - H / 2) / W); return cam[9:12] + x[..., None] * cam[3:6] / cam[12] - y[..., None] * cam[6:9] / cam[12]
def marks(v, grab, ship_at, cache=None):
    """places for the brush, taken from three moments of the shot: a pixel becomes a mark with the chance that gives its kind the wanted cover, and the mark is then the property of the surface
    (of the ship: in the ship's own frame). A later moment adds only what the earlier ones did not see."""
    src = "".join(open(os.path.join(HERE, x)).read() for x in ("shot5_world.py", "shot5_ship.py", "shot5.py")) + repr(sorted(HAND.items())) + "with camera"; key = hashlib.sha1((src + str(v.on("scatter"))).encode()).hexdigest()[:12]; p = os.path.join(cache or ".", f"shot5-marks-{key}.npz")
    if os.path.exists(p): return dict(np.load(p))
    r = np.random.default_rng(5); out = []; past = []; fs = (84, 0, 167)
    for f in fs:
        g, cam = grab(f); H, W = g["ao"].shape; D = rays(cam, W, H); kind = (g["what"][..., 0] + .5).astype(int); Pw = g["P"]; z = np.where(kind > 0, (Pw - cam[:3]) @ cam[9:12], 1e9); zw = np.where(D[..., 2] < 0, -cam[2] / np.minimum(D[..., 2], -1e-6), 1e9); wat = (zw < z) & (zw < 4000); kind = np.where(wat, 30, kind); Pw = np.where(wat[..., None], cam[:3] + D * zw[..., None], Pw); Pw = np.where((kind == 0)[..., None], cam[:3] + D * 1e5, Pw); z = np.where(wat, zw, z); new = np.ones(kind.shape, bool)
        for k2, z2, cam2 in past:                                                # seen before?
            x, y, d = where(cam2, Pw.reshape(-1, 3), W, H); ok = (x >= 0) & (x < W) & (y >= 0) & (y < H) & (d > 0); i, j = np.clip(x, 0, W - 1).astype(int), np.clip(y, 0, H - 1).astype(int); kk = kind.ravel(); ok &= (k2[j, i] == kk) & ((np.abs(z2[j, i] - d) < .05 * d + .5) | (kk == 0)); new &= ~ok.reshape(kind.shape)
        past.append((kind, z, cam)); S = ship_at(f)
        for k in list(HAND) + [0, 30]:
            m = (kind == k) & new
            if k == K["FROND"]: m &= z < 60
            j = np.flatnonzero(m.ravel())
            if not len(j): continue
            d = z.ravel()[j]; near = np.ones(len(j))
            if k == 0: L, w, cov = np.full(len(j), 92.), np.full(len(j), 25.), 4.0
            elif k == 30: L = np.clip(15000 / d, 26, 260); w = np.clip(1150 / d, 2.6, 21); cov = 2.4
            else:
                L, w, cov = HAND[k][:3]; big = (1.5 if k == 1 else 2.3) if k in (1, 17) else 1.; near = np.where(d < 45, big, np.clip(190 / np.maximum(d, 1), .62, 1.25) if k in (1, 2, 17) else 1.); L, w = L * near, w * near
            u = r.uniform(size=len(j)); fine = r.uniform(size=len(j)) < .62; sz = np.where(fine, .66, 1.45); area = L * w * sz * sz * .7; keep = u < 4 * cov * .5 / area / np.where(fine, .62, .38); j, d, sz, fine = j[keep], d[keep], sz[keep], fine[keep]; n = len(j); onship = k in (9, 11)
            L, w = np.broadcast_to(L, keep.shape)[keep] * sz, np.broadcast_to(w, keep.shape)[keep] * sz; P = Pw.reshape(-1, 3)[j]; Nn = g["N"].reshape(-1, 3)[j]; fl = g["flow"].reshape(-1, 3)[j]
            if onship: Ri = S[:, :3]; P = (P - S[:, 3]) @ Ri; Nn = Nn @ Ri
            hand = HAND.get(k, (0, 0, 0, 1 if k == 0 else 0, .10, .012, .06 if k == 0 else .01)); o = np.zeros((n, 21), F); o[:, :3], o[:, 3:6], o[:, 6:9] = P, Nn, fl; o[:, 9] = k; o[:, 10] = L * r.uniform(.75, 1.3, n); o[:, 11] = w * r.uniform(.8, 1.25, n); o[:, 12] = r.uniform(size=n); o[:, 13] = np.where(fine, 1, 0); o[:, 14] = r.normal(size=n); o[:, 15] = r.uniform(-1, 1, n); o[:, 16] = d; o[:, 17] = onship; o[:, 18] = r.normal(size=n); o[:, 19] = r.uniform(size=n); o[:, 20] = g['data'].reshape(-1, 3)[j][:, 0]; out.append(o)
    m = np.concatenate(out); group = np.where(m[:, 9] == 0, 0, np.where(m[:, 9] == 30, 1, 2 + np.maximum(24 - np.floor(np.log2(np.maximum(m[:, 16], 1)) * 2), 0))); m = m[np.lexsort((m[:, 12], m[:, 13], group))]; print("marks:", len(m), {int(k): int((m[:, 9] == k).sum()) for k in np.unique(m[:, 9])}, flush=True)
    if cache: t = f"{p}.{os.getpid()}.npz"; np.savez(t, m=m, cam=past[0][2]); os.replace(t, p)
    return {"m": m, "cam": past[0][2]}

def brush_of(lot, k, fine):
    "which stroke of the sheet: full ones to lay in, dry ones over them, short ones for leaves"
    pick = lambda s: A(s)[(lot * 997 % 1 * len(s)).astype(int)]; b = np.where(fine > 0, np.where(lot < .55, pick(DRY), pick(FULL)), pick(FULL)); return np.where((k == K["BUSH"]) | (k == K["FLOWER"]), np.where(lot < .5, pick(SHORT), pick(FULL)), b)

def paint(v, f, g, cam, r, cam2, M, ship, lines, size):
    L = lib(); cam, cam2 = A(cam, F), A(cam2, F); t = f / 24; tw = math.floor((f + 1e-6) / 2) * 2 / 24 if v.on("twos") else t; W1, H1 = size; H, W = g["ao"].shape; RH, RW = r["ao"].shape; u = W / 1920.; sky, th = plate(); q = par(v, t, 1 / (cam[12] * 1920) * 1., W); c_ = lambda a: np.ascontiguousarray(a, F); q2 = par(v, t, 1 / (cam[12] * 1920), RW)
    def field(g, cam, W, H, q, rc=None):
        o, z, k = np.empty((H, W, 3), F), np.empty((H, W), F), np.empty((H, W), F); L.field(W, H, P_(cam), ctypes.byref(q), *[P_(c_(g[n])) for n in ("what", "data", "flow", "tint", "P", "N", "light", "ao")], P_(sky), P_(rc), RW, RH, P_(cam2 if rc is not None else None), P_(o), P_(z), P_(k)); return o, z, k
    mist = A(MIST, F) if v.on("haze") else np.zeros((0, 10), F)
    R, Rz, Rk = field(r, cam2, RW, RH, q2); L.glaze(RW, RH, P_(cam2), ctypes.byref(q2), P_(R), P_(Rz), len(mist), P_(mist), 1); C, Z, Kd = field(g, cam, W, H, q, R)
    if v.on("marks"):
        m = M["m"]; k = m[:, 9].astype(int); P = m[:, :3].astype(np.float64); fl = m[:, 6:9].astype(np.float64); s = m[:, 17] > 0
        if s.any(): P[s] = P[s] @ ship[:, :3].T + ship[:, 3]
        sk = k == 0; wt = k == 30
        if sk.any(): a = q.drift - par(v, 84 / 24, 1, W).drift; c0, s0 = math.cos(a), math.sin(a); d = P[sk] - cam[:3]; P[sk] = cam[:3] + np.stack([c0 * d[:, 0] + s0 * d[:, 1], -s0 * d[:, 0] + c0 * d[:, 1], d[:, 2]], -1)
        if wt.any(): P[wt, 0] += .16 * (tw - 3.5) * (1 if v.on("life") else 0)
        if v.spec.get("screen"): x, y, d = where(A(M["cam"], F), P, W, H); xi, yi = np.clip(x, 0, W - 1).astype(int), np.clip(y, 0, H - 1).astype(int); d = Z[yi, xi].astype(np.float64); k = Kd[yi, xi].astype(int); P = cam[:3] + (cam[9:12] + ((x / W - .5) / cam[12])[:, None] * cam[3:6] - ((y - H / 2) / W / cam[12])[:, None] * cam[6:9]) * np.minimum(d, 1e5)[:, None]                              # marks that belong to the glass: the wrong way, for comparison
        else: x, y, d = where(cam, P, W, H)
        ok = (x > -100 * u) & (x < W + 100 * u) & (y > -60 * u) & (y < H + 60 * u) & (d > 0); m, k, P, fl, x, y, d = m[ok], k[ok], P[ok], fl[ok], x[ok], y[ok], d[ok]; sk, wt = k == 0, k == 30; n = len(m); lot, fine, jt, tilt, j2, l2 = m[:, 12], m[:, 13], m[:, 14], m[:, 15], m[:, 18], m[:, 19]; ds = np.where(sk, 1e9, d)
        x1, y1, _ = where(cam, P + fl * (d * .01)[:, None], W, H); ang = np.arctan2(y1 - y, x1 - x); no = np.hypot(x1 - x, y1 - y) < 1e-3 * W * .1; short = np.clip(np.hypot(x1 - x, y1 - y) / (np.linalg.norm(fl, axis=1) * .01 * cam[12] * W + 1e-9), .38, 1) ** .8; short[no | sk | wt] = 1; ang = np.where(no, .3, ang); Nw = m[:, 3:6].astype(np.float64); ship_ = m[:, 17] > 0; Nw[ship_] = Nw[ship_] @ ship[:, :3].T; vd = P - cam[:3]; vd /= np.linalg.norm(vd, axis=1)[:, None]; fc = np.abs((Nw * vd).sum(1)); ca = np.arctan2(Nw @ cam[3:6], Nw @ cam[6:9]); tw_ = sstep(.62, .25, fc) * np.isin(k, (1, 17, 18, 15, 9)); dA = (ca - ang + math.pi / 2) % math.pi - math.pi / 2; ang = ang + dA * tw_ + tilt * np.where(k == K["BUSH"], .75, np.where(np.isin(k, (1, 17, 18)), .42, .10))
        if sk.any():
            dd = P[sk] - cam[:3]; az = np.arctan2(dd[:, 0], dd[:, 1]); el = np.arctan2(dd[:, 2], np.hypot(dd[:, 0], dd[:, 1])); uu = np.abs(q.skyu + (az - q.drift) * q.skys); vv = np.clip(q.skyv - el * q.skys * q.pw / q.ph, 0, 1); ang[sk] = th[np.clip(vv * th.shape[0], 0, th.shape[0] - 1).astype(int), np.clip(uu * th.shape[1], 0, th.shape[1] - 1).astype(int)] + tilt[sk] * .22
        ang[wt] = tilt[wt] * .018
        rgb, seen = np.empty((n, 3), F), np.empty(n, F); rad = np.clip(m[:, 11] * .35, 1, 14) * u; L.probe(W, H, P_(C), P_(Z), P_(Kd), n, *[P_(c_(a)) for a in (x, y, ds, k, rad)], P_(rgb), P_(seen))
        if wt.any():                                                             # a mark on the water shows the mirror a little higher or lower: broad near, fine far; it breathes on twos
            amp = (.004 + .012 * sstep(300, 60, d[wt])) if v.on("waterstrokes") else 0; w = .75 + .7 * l2[wt]; off = np.stack([.25 * amp * np.sin(tw * w * .7 + 9 * lot[wt]), amp * (.62 * np.sin(tw * w + 6.283 * l2[wt] + P[wt, 0] * .05) + .75 * jt[wt])], -1); o = np.empty((int(wt.sum()), 3), F); L.pool(len(o), P_(c_(P[wt])), P_(c_(off)), P_(cam), P_(R), RW, RH, P_(cam2), ctypes.byref(q), P_(o)); rgb[wt] = o
        hand = np.zeros((40, 7), F); [hand.__setitem__(a, b) for a, b in HAND.items()]; hand[0] = (0, 0, 0, 1, .12, .014, .05); hand[30] = (0, 0, 0, 0, .06, .012, .01); h = hand[k]; J = h[:, 5:6]; rgb = rgb + J * jt[:, None] + .5 * J * np.stack([j2, 0 * j2, -j2], -1); al = .92 * sstep(.12, .5, seen) * np.where(fine > 0, .92, 1.); al[sk] *= np.where(fine[sk] > 0, .85, .85 * 1 - sstep(.25, .6, detail()[np.clip(vv * th.shape[0], 0, th.shape[0] - 1).astype(int), np.clip(uu * th.shape[1], 0, th.shape[1] - 1).astype(int)])) if sk.any() else 1
        ln, wd = m[:, 10] * u * short, m[:, 11] * u * np.where(np.isin(k, (3, 14)), np.clip(1.5 * np.sin(np.pi * np.clip(m[:, 20], .03, .97)) ** .7, .30, 1), 1)
        if not v.on("waterstrokes"): al = np.where(wt, 0, al)
        spill = h[:, 3] * (1 if v.on("edges") else 0)
        arr = np.stack([x, y, ds, ang, ln, wd, *rgb.T, al, brush_of(lot, k, fine), l2 - .5, h[:, 6] * np.where(k == 15, 1.3, tilt) * np.where(np.isin(k, (0, 2)), 1, .6), spill, k, h[:, 4]], -1); L.strokes(W, H, P_(C), P_(Z), P_(Kd), n, P_(c_(arr)), P_(brushes()), 24)
    segs = lines["seg"].astype(np.float64); a, b = segs[:, :3] @ ship[:, :3].T + ship[:, 3], segs[:, 3:6] @ ship[:, :3].T + ship[:, 3]; L.strokes(W, H, P_(C), P_(Z), P_(Kd), len(segs) * 6, P_(c_(rope(cam, a, b, segs[:, 6], W, H, u, hexc(0x4a3048)))), P_(brushes()), 24)
    if v.on("waterstrokes"): lay(L, wake(cam, ship, tw, W, H, u, q), C, Z, Kd, W, H)
    L.glaze(W, H, P_(cam), ctypes.byref(q), P_(C), P_(Z), len(mist), P_(mist), 0)
    if v.on("waterstrokes"): lay(L, glints(cam, tw, W, H, u, q), C, Z, Kd, W, H)
    if v.on("life"): lay(L, birds(cam, t, tw, W, H, u, q), C, Z, Kd, W, H)
    C = np.clip(C, 0, 1)
    if v.spec.get("filter"): import shot5_filter; C = shot5_filter.kuwahara(C, max(2, int(5 * u)))
    lin = C ** 2.2; return np.clip(resize(lin, W1, H1), 0, 1) ** (1 / 2.2) if (W, H) != (W1, H1) else C
def lay(L, a, C, Z, Kd, W, H):
    if len(a): L.strokes(W, H, P_(C), P_(Z), P_(Kd), len(a), P_(np.ascontiguousarray(a, F)), P_(brushes()), 24)
def row(x, y, d, ang, ln, wd, rgb, al, br, flip=1, bend=0, spill=1, kind=31, rel=.1): n = len(x); f = lambda q: np.broadcast_to(A(q, float), (n,)); rgb = np.broadcast_to(A(rgb, float), (n, 3)); return np.stack([f(x), f(y), f(d), f(ang), f(ln), f(wd), *rgb.T, f(al), f(br), f(flip), f(bend), f(spill), f(kind), f(rel)], -1)

def rope(cam, a, b, w, W, H, u, col, k=6):
    "drawn lines: a hand's pressure along each, never thinner than a pen"
    out = []; r = np.random.default_rng(3); wob = r.normal(size=(len(a), 2)) * .05
    for i in range(k):
        s0, s1 = i / k, (i + 1) / k; sag = lambda s: A([0, 0, -1.]) * 0.10 * 4 * s * (1 - s); p, q = a + (b - a) * s0 + sag(s0), a + (b - a) * s1 + sag(s1); x0, y0, d0 = where(cam, p, W, H); x1, y1, d1 = where(cam, q, W, H); pr = .75 + .5 * math.sin(math.pi * (s0 + .1)); wd = np.maximum(w * cam[12] * W / np.maximum(d0, 1), 1.05 * u) * pr; out.append(row((x0 + x1) / 2, (y0 + y1) / 2, (d0 + d1) / 2 - .5, np.arctan2(y1 - y0, x1 - x0), np.hypot(x1 - x0, y1 - y0) + .8 * u, wd, col, .62 + .0 * wd, -1, kind=10))
    return np.concatenate(out)

def wake(cam, ship, t, W, H, u, q):
    "the ship's two long lines on still water and the light it breaks, all of it lying where the ship has been"
    r = np.random.default_rng(6); fw = -ship[:, 1]; fw = fw / np.linalg.norm(fw); sd = ship[:, 0]; c = ship[:, 3]; out = []; n = 150; a = r.uniform(0, 1, n) ** 1.3 * 95 - 13; s = np.where(r.uniform(size=n) < .5, -1, 1); off = np.where(a < 14, 3.6 * np.sqrt(np.clip(1 - np.clip(-(a - 2) / 15, 0, 1) ** 2, 0, 1)), 3.6 + .24 * (a - 14)) + r.normal(size=n) * .35; P = c + (-fw)[None] * a[:, None] + sd[None] * (s * off)[:, None]; P[:, 2] = 0.
    x, y, d = where(cam, P, W, H); x1, y1, _ = where(cam, P + (-fw * 1. + sd * (s * .24)[:, None]) * 2, W, H); blink = .5 + .5 * np.sin(t * (1.5 + r.uniform(size=n)) + r.uniform(0, 6.28, n)); al = (.75 * sstep(95, 5, a) * (.35 + .65 * blink)); col = hexc(0xffe6c4) * q.tw + hexc(0xd9c4e2) * (1 - q.tw); out.append(row(x, y, d - 1.5, np.arctan2(y1 - y, x1 - x) * .35, (8 + 26 * r.uniform(size=n)) * u, (1.6 + 2.0 * r.uniform(size=n)) * u, col, al, A(DRY)[r.integers(0, len(DRY), n)], kind=30))
    return np.concatenate(out)

def glints(cam, t, W, H, u, q):
    "gold laid on the water where the light comes through, below the sun: short level marks that open and close, each in its own time"
    r = np.random.default_rng(7); n = 620; y = 75 + 330 * r.uniform(size=n) ** 1.2; mid = 7 - .030 * (y - 75); x = mid + r.normal(size=n) * (7 + .085 * y); P = np.stack([x, y, 0 * x], -1); X, Y, d = where(cam, P, W, H); ph = t * (1.1 + 1.2 * r.uniform(size=n)) + r.uniform(0, 6.283, n); o = np.clip(np.sin(ph), 0, 1) ** 1.5; ok = (d > 1); near = np.clip(150 / d, .4, 2.2); al = .85 * sstep(.1, .5, o) * (1 if q.dawn >= 1 else sstep(0, .6, t - 3.2 - .036 * np.clip(x + 28, 0, 95))) * sstep(420, 330, y); col = hexc(0xffe9a8) * .6 + hexc(0xffc27e) * .4 + r.normal(size=(n, 1)) * .02
    return row(X, Y, d - 1.5, r.normal(size=n) * .01, (10 + 34 * r.uniform(size=n)) * near * (.35 + .65 * o) * u, (1.8 + 2.4 * r.uniform(size=n)) * near ** .8 * u, col, al, A(DRY + FULL)[r.integers(0, 16, n)], spill=0, kind=30)[ok]

def birds(cam, t, tw, W, H, u, q):
    "a flock with a leader: it rises out of the trees behind the village, goes out over the water to meet the ship and passes behind her masts; the others follow the leader's path late and beside it. Four marks a bird"
    r = np.random.default_rng(11); n = 34; keys = [(0.9, (-62, 234, 15)), (1.9, (-50, 222, 22)), (3.1, (-31, 206, 28)), (4.4, (-9, 192, 31)), (5.8, (13, 182, 35)), (7.4, (35, 180, 43)), (9.5, (70, 190, 58))]
    ks = A([k[0] for k in keys]); vs = A([k[1] for k in keys], float)
    def path(s): s = np.clip(s, ks[0], ks[-1]); i = np.clip(np.searchsorted(ks, s, side="right") - 1, 0, len(ks) - 2); h = (ks[i + 1] - ks[i]); e = ((s - ks[i]) / h)[:, None]; m = np.gradient(vs, ks, axis=0); m[0] *= .2; h = h[:, None]; return (2 * e ** 3 - 3 * e ** 2 + 1) * vs[i] + (e ** 3 - 2 * e ** 2 + e) * h * m[i] + (3 * e ** 2 - 2 * e ** 3) * vs[i + 1] + (e ** 3 - e ** 2) * h * m[i + 1]
    rank = np.arange(n); late = rank * .052 + np.abs(r.normal(size=n)) * .16; side = np.where(rank % 2, 1, -1) * (rank ** .75) * 1.25 + r.normal(size=n) * 2.0; late[0] = side[0] = 0; s = tw + .5 - late; P = path(s); Vv = path(s + .05) - P; Vv /= np.linalg.norm(Vv, axis=1)[:, None] + 1e-9; rt = np.cross(Vv, [0, 0, 1.]); rt /= np.linalg.norm(rt, axis=1)[:, None] + 1e-9; P = P + rt * side[:, None] + np.stack([0 * s, 0 * s, r.normal(size=n) * 2.6 + .6 * np.sin(tw * 1.3 + rank)], -1); on = s > ks[0] + .02
    rate = r.uniform(2.1, 2.9, n) * (1 + .5 * sstep(2.6, 1., s)); ph = 6.283 * (rate * tw + r.uniform(size=n)); glide = sstep(.2, .7, np.sin(tw * .9 + rank * 1.1)) * sstep(3., 4., s); fl = np.sin(ph) * (1 - .75 * glide) + .22 * glide; fo = np.sin(ph - 1.0) * (1 - .75 * glide) + .1 * glide; rt = cam[3:6] * .90 + rt * .35 + A([0, 0, 1.]) * (r.normal(size=n) * .16)[:, None]; rt /= np.linalg.norm(rt, axis=1)[:, None]; size = r.uniform(.80, 1.12, n); out = []; up = np.tile(A([0, 0, 1.]), (n, 1)); warm = q.tw * sstep(20, 40, P[:, 2]); lit = hexc(0xfff4df)[None] * warm[:, None] + hexc(0xd8d2ea)[None] * (1 - warm)[:, None]; dim = hexc(0xb9a6cf)[None] * .7 + hexc(0xe8b8a8)[None] * .3
    def seg(a, b, w, col, br):
        x0, y0, d0 = where(cam, a, W, H); x1, y1, d1 = where(cam, b, W, H); px = cam[12] * W / np.maximum(d0, 1); out.append(row((x0 + x1) / 2, (y0 + y1) / 2, d0 - 3, np.arctan2(y1 - y0, x1 - x0), np.hypot(x1 - x0, y1 - y0) * 1.15 + 1.5 * u, np.maximum(w * px, 1.3 * u), col, on * .97, br, rel=0)[on])
    for sd in (-1, 1): e = P + (rt * sd * np.cos(fl * .9)[:, None] + up * np.sin(fl * .9)[:, None] + Vv * .05) * size[:, None] * .95; tp = e + (rt * sd * np.cos(fo * 1.1 - .2)[:, None] + up * np.sin(fo * 1.1 - .2)[:, None] - Vv * .16 - up * .10) * size[:, None]; c = np.where((fl > -.1)[:, None], lit, dim * .5 + lit * .5); seg(P, e, .52, c, 13); seg(e, tp, .34, c, 5)
    seg(P - Vv * size[:, None] * .40, P + Vv * size[:, None] * .40, .34, lit, 13); return np.concatenate(out)
