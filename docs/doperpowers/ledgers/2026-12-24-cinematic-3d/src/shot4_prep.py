"""shot4_prep.py: what shot 4 wears, from what shot4_data.sh fetched. Run on the drawing machine: ~/cin3d/venv4/bin/python -I src/shot4_prep.py
Writes ~/cin3d/assets/s4/: ground.jpg, relief.png, coast.png, cloud_near.png, cloud_all.png (share of the sky hidden), cloud_top.npz (km), wind.npz, stars.npz, paths.npz"""
import os, re, sys, gzip, csv, io, numpy as np, cv2
from scipy import ndimage as nd
from numcodecs import Blosc
S = os.path.expanduser("~/cin3d/dl4/"); O = os.path.expanduser("~/cin3d/assets/s4/"); os.makedirs(O, exist_ok=True); cv2.setNumThreads(8); do = set(sys.argv[1:]); want = lambda k: not do or k in do
os.environ["OPENCV_IO_MAX_IMAGE_PIXELS"] = str(2 ** 40)
def era(name): return np.frombuffer(Blosc().decode(open(S + f"era5_{name}.blosc", "rb").read()), "<f4").reshape(721, 1440)   # rows from 90 N, columns from 0 E
def roll(a): return np.roll(a, a.shape[1] // 2, 1)                                                                             # columns from 180 W
def up(a, w, h, wrap=True):
    b = np.concatenate([a, a[:, :1]], 1) if wrap else a; y, x = np.mgrid[0:h, 0:w].astype(np.float32); return cv2.remap(b, (x + .5) / w * a.shape[1] - (0 if a.shape[0] % 2 else .5), (y + .5) / h * (a.shape[0] - a.shape[0] % 2) - (0 if a.shape[0] % 2 else .5), cv2.INTER_CUBIC, borderMode=cv2.BORDER_REPLICATE)
P = [(tuple(map(int, m[0].split(","))), (float(m[1]) + float(m[2])) / 2) for m in re.findall(r'rgb="([\d,]+)" transparent="false"[^>]*value="[\(\[]([\d.]+),([\d.]+)', open(S + "bt.xml").read())]; PC = np.array([p[0] for p in P], np.float32); PT = np.array([p[1] for p in P], np.float32)
_cube = None
def kelvin(im):
    "the palette's temperature for each pixel; 0 where there is nothing"
    global _cube
    if _cube is None:
        g = np.stack(np.meshgrid(*[np.arange(2, 256, 4)] * 3, indexing="ij"), -1).reshape(-1, 3).astype(np.float32); _cube = PT[np.array([np.argmin(((PC - c) ** 2).sum(1)) for c in g])].reshape(64, 64, 64)
    q = im[..., ::-1] // 4; T = _cube[q[..., 0], q[..., 1], q[..., 2]]; T[im[..., :3].max(-1) == 0] = 0; return T
def tiles(kind, pre, x0, y0, x1, y1, step, px, ext):
    n = 1 if kind == "tc" else 1; out = np.zeros(((y1 - y0) // step * px, (x1 - x0) // step * px, 3), np.uint8)
    for x in range(x0, x1, step):
        for y in range(y0, y1, step):
            im = cv2.imread(f"{S}gibs/{pre}{kind}_{x}_{y}.{ext}", cv2.IMREAD_COLOR)
            if im is None: print("missing", pre, kind, x, y); continue
            r = (y1 - y - step) // step * px; c = (x - x0) // step * px; out[r:r + px, c:c + px] = im
    return out
dec = lambda x: np.where(x <= .04045, x / 12.92, ((x + .055) / 1.055) ** 2.4)
enc = lambda x: np.where(x <= .0031308, 12.92 * x, 1.055 * np.maximum(x, 1e-9) ** (1 / 2.4) - .055)

if want("ground") or want("cloud"):
    bm = cv2.imread(S + "bm_topo_01.jpg"); print("blue marble", bm.shape)
if want("relief") or want("ground") or want("coast"):
    z = np.load(S + "relief.npy"); print("relief", z.shape, z.min(), z.max())
if want("ground"):
    # the sea is made anew: dark, with the shelf's blue-green from the depth; land is the January picture, a little deeper
    W, H = 16384, 8192; g = dec(cv2.resize(bm, (W, H), interpolation=cv2.INTER_AREA)[..., ::-1].astype(np.float32) / 255).astype(np.float32); e = cv2.resize(z, (W, H), interpolation=cv2.INTER_AREA)
    ice = np.clip((g.min(-1) - .35) / .2, 0, 1); land = np.clip((e + 4) / 12, 0, 1); land = np.maximum(land, ice); d = np.maximum(-e, 0)[..., None]
    sea = np.array([.0035, .0105, .026]) + np.array([.030, .125, .145]) * np.exp(-d / 13) + np.array([.004, .020, .030]) * np.exp(-d / 160) + np.array([0, .002, .005]) * np.exp(-d / 3000)
    L = g @ np.array([.2126, .7152, .0722], np.float32); land_c = np.maximum(L[..., None] + 1.12 * (g - L[..., None]), 0) * .92
    out = sea * (1 - land[..., None]) + land_c * land[..., None]; cv2.imwrite(O + "ground.jpg", (enc(out)[..., ::-1] * 255 + .5).clip(0, 255).astype(np.uint8), [cv2.IMWRITE_JPEG_QUALITY, 94]); del g, out, sea
    cv2.imwrite(O + "land.png", (cv2.resize(land, (8192, 4096), interpolation=cv2.INTER_AREA) * 255).astype(np.uint8))
if want("relief"):
    e = cv2.resize(z, (10800, 5400), interpolation=cv2.INTER_AREA); cv2.imwrite(O + "relief.png", (np.clip(e, 0, 8000) / 8000 * 65535).astype(np.uint16))
if want("coast"):
    # signed distance to the coast in degrees of arc, + on land, -4 to 4, measured on a map about the Pole; small islands and lakes left out
    n = 6144; y, x = np.mgrid[0:n, 0:n].astype(np.float32); x = (x + .5) / n * 2 - 1; y = 1 - (y + .5) / n * 2; c = np.hypot(x, y) * 104; lon = np.degrees(np.arctan2(y, x)); lat = 90 - c   # to the right 0 E, up 90 E
    m = cv2.remap(cv2.GaussianBlur((z > 0).astype(np.float32), (0, 0), 1.5), (lon + 180) * 30 % 10800, np.clip((90 - lat) * 30, 0, 5399), cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE); k = cv2.GaussianBlur(m, (0, 0), 2.2) > .5
    for v in (0, 1):
        lab, cnt = nd.label(k == v); size = np.bincount(lab.ravel()); size[0] = 10 ** 9; k[(size < (420 if v else 1500))[lab]] = 1 - v
    px = 208 / n; sd = (cv2.distanceTransform(k.astype(np.uint8), cv2.DIST_L2, 5) - cv2.distanceTransform((~k).astype(np.uint8), cv2.DIST_L2, 5)) * px; sd = cv2.GaussianBlur(sd.astype(np.float32), (0, 0), 2)
    W, H = 8192, 4096; lo, la = np.meshgrid((np.arange(W) + .5) / W * 360 - 180, 90 - (np.arange(H) + .5) / H * 180); r = (90 - la) / 104; X = (r * np.cos(np.radians(lo)) + 1) / 2 * n - .5; Y = (1 - r * np.sin(np.radians(lo))) / 2 * n - .5
    q = cv2.remap(sd, X.astype(np.float32), Y.astype(np.float32), cv2.INTER_CUBIC, borderMode=cv2.BORDER_CONSTANT, borderValue=-4); cv2.imwrite(O + "coast.png", (np.clip(q / 8 + .5, 0, 1) * 65535).astype(np.uint16))
if want("cloud"):
    t2 = roll(era("2m_temperature")) if os.path.exists(S + "era5_2m_temperature.blosc") else roll(np.frombuffer(Blosc().decode(open(S + "era5_2t.blosc", "rb").read()), "<f4").reshape(721, 1440)); tcc = roll(era("total_cloud_cover"))
    def make(pre, x0, y0, x1, y1, step, pt, pb, W, H):
        tc = tiles("tc", pre, x0, y0, x1, y1, step, pt, "jpg"); lo = np.clip(tc.min(-1).astype(np.float32) / 255, 0, 1); lo = cv2.resize(lo, (W, H), interpolation=cv2.INTER_AREA); none = cv2.resize((tc.max(-1) < 4).astype(np.float32), (W, H), interpolation=cv2.INTER_AREA); del tc
        q = W / (x1 - x0); none = cv2.resize((none > .2).astype(np.float32), (1800, 900)); r = 1800 / (x1 - x0); none = np.clip(cv2.GaussianBlur(cv2.dilate(none, np.ones((int(3 * r) | 1, int(3 * r) | 1))), (0, 0), 1.6 * r), 0, 1); none = cv2.resize(none, (W, H), interpolation=cv2.INTER_CUBIC).clip(0, 1)
        a, b = int((x0 + 180) * 60), int((90 - y1) * 60); base = cv2.resize(bm[b:b + (y1 - y0) * 60, a:a + (x1 - x0) * 60].min(-1).astype(np.float32) / 255, (W, H), interpolation=cv2.INTER_LINEAR); base = cv2.GaussianBlur(base, (0, 0), 3)
        base = np.maximum(base * .92, .13); hide = np.clip((lo - base - .03) / np.maximum(.93 - base, .12), 0, 1)
        T = [kelvin(tiles("bt" + d, pre, x0, y0, x1, y1, step, pb, "png")) for d in ("Day", "Night")]; T = [cv2.resize(t, (W, H), interpolation=cv2.INTER_LINEAR) for t in T]; T = np.where(T[0] > 150, T[0], T[1])
        bad = T < 150; T = np.where(bad, 260, T)
        k = lambda f: cv2.remap(np.concatenate([f, f[:, :1]], 1), ((np.arange(W) + .5) / W * (x1 - x0) + x0 + 180).astype(np.float32)[None].repeat(H, 0) * 4, (90 - (y1 - (np.arange(H) + .5) / H * (y1 - y0))).astype(np.float32)[:, None].repeat(W, 1) * 4, cv2.INTER_LINEAR)
        top = np.clip((k(t2) - 1.5 - T) / 6.2, 0, 14); cc = k(tcc)
        cold = np.clip((top - 1.6) / 5., 0, 1) * np.clip(cc * 1.5 - .2, 0, 1); hide = hide * (1 - none) + none * cold              # no daylight there: only the cold tells
        return hide, top
    def seams(t, r):
        "where one swath of the 4th meets the next, 25.4 degrees apart: read off the steps in the picture (Hough by eye, after a filter for steep upright lines had found them)"
        W_, H_ = 1792, 1152; w = np.zeros((H_, W_), np.float32)
        if r > 50:
            for k in range(-2, 4): cv2.line(w, (int(549 + 325 * k), 100), (int(549 + 325 * k + .324 * 640), 740), 1, 7)
        return np.clip(cv2.resize(cv2.GaussianBlur(w, (0, 0), 3), t.shape[::-1]) * 1.5, 0, 1)
    def even(t, deg, W, span):
        "the swaths were flown at different times: their steps become slopes, the fine relief stays"
        low = cv2.GaussianBlur(cv2.medianBlur(cv2.resize(t, None, fx=.25, fy=.25, interpolation=cv2.INTER_AREA).astype(np.float32), 5), (0, 0), deg * W / span / 4); low = cv2.resize(low, t.shape[::-1], interpolation=cv2.INTER_CUBIC); return low + np.clip(t - low, -.5, .5) * (1 - seams(t, W / span))
    h, t = make("", -110, -20, 30, 70, 10, 1024, 512, 14336, 9216); t = even(t, .7, 14336, 140); print("near", h.shape, h.mean(), t.mean())
    cv2.imwrite(O + "cloud_near.png", (h * 65535).astype(np.uint16)); cv2.imwrite(O + "look_hide.jpg", cv2.resize(h, (1792, 1152), interpolation=cv2.INTER_AREA) * 255); cv2.imwrite(O + "look_top.jpg", cv2.resize(t, (1792, 1152), interpolation=cv2.INTER_AREA) / 13 * 255); tn = cv2.resize(t, (7168, 4608), interpolation=cv2.INTER_AREA).astype(np.float16)
    h2, t2_ = make("g_", -180, -90, 180, 90, 45, 1024, 1024, 8192, 4096); t2_ = even(t2_, .7, 8192, 360); cv2.imwrite(O + "cloud_all.png", (h2 * 65535).astype(np.uint16)); cv2.imwrite(O + "look_all.jpg", cv2.resize(h2, (2048, 1024), interpolation=cv2.INTER_AREA) * 255); np.savez(O + "cloud_top.npz", near=tn, all=cv2.resize(t2_, (4096, 2048), interpolation=cv2.INTER_AREA).astype(np.float16), hide_near=cv2.resize(h, (7168, 4608), interpolation=cv2.INTER_AREA).astype(np.float16), hide_all=cv2.resize(h2, (4096, 2048), interpolation=cv2.INTER_AREA).astype(np.float16))
if want("stars"):
    raw = open(S + "hyg.csv.gz", "rb").read(); txt = gzip.decompress(raw).decode() if raw[:2] == b"\x1f\x8b" else raw.decode(); R = [r for r in csv.DictReader(io.StringIO(txt)) if r["mag"] and -2 < float(r["mag"]) < 5.2]; ra = np.radians([float(r["ra"]) * 15 for r in R]); de = np.radians([float(r["dec"]) for r in R])
    np.savez(O + "stars.npz", d=np.stack([np.cos(de) * np.cos(ra), np.cos(de) * np.sin(ra), np.sin(de)], 1), mag=np.array([float(r["mag"]) for r in R]), ci=np.array([float(r["ci"] or .6) for r in R])); print("stars", len(R))
if want("wind"):
    u, v = roll(era("10m_u_component_of_wind")), roll(era("10m_v_component_of_wind")); np.savez(O + "wind.npz", u=u, v=v); print("wind", np.hypot(u, v).max()); cv2.imwrite(O + "windspeed.png", (np.clip(np.hypot(u, v) / 30, 0, 1) * 255).astype(np.uint8))
