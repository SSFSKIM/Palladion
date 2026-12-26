"""finish.py <exr dir> <png dir> [key=value ...] [--jobs N] [--mp4 out.mp4 --fps 24]: linear EXR to the finished picture, by C4's film.py.
Keys are film.py's (look exposure bloom from halation contrast pivot saturation shadows lights grain) and vignette=."""
import sys, os, math, subprocess, concurrent.futures as cf
import numpy as np, cv2, OpenEXR
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import film as film_; from film import Finish, film
def _fast(a, sigma):
    "film.py's Gaussian (dark outside the picture) by OpenCV, wide ones on a halved picture: the same to a small part of a code, ten times as fast"
    a = a.astype(np.float32); h, w = a.shape[:2]; k = 1
    while sigma / k > 7: k *= 2
    ins = []
    for n in (h, w): r = int(4.5 * sigma) + 1; g = np.exp(-.5 * (np.arange(-r, r + 1) / sigma) ** 2); c = np.concatenate([[0], np.cumsum(g / g.sum())]); i = np.arange(n); ins.append(c[np.minimum(r + i + 1, 2 * r + 1)] - c[np.maximum(r - (n - 1 - i), 0)])
    m = int(5 * sigma / k) + 2; p = [(-h) % k, (-w) % k]; b = cv2.copyMakeBorder(a, m * k, m * k + p[0], m * k, m * k + p[1], cv2.BORDER_CONSTANT, value=0)
    if k > 1: b = cv2.resize(b, (b.shape[1] // k, b.shape[0] // k), interpolation=cv2.INTER_AREA)
    s_ = math.sqrt(max((sigma / k) ** 2 - (1 / 12 + 1 / 6 if k > 1 else 0), .01)); b = cv2.GaussianBlur(b, (0, 0), s_, borderType=cv2.BORDER_CONSTANT)
    if k > 1: b = cv2.resize(b, (b.shape[1] * k, b.shape[0] * k), interpolation=cv2.INTER_LINEAR)
    b = b[m * k:m * k + h, m * k:m * k + w]; return (b if b.ndim == 3 else b[..., None]), np.outer(*ins)[..., None]
try:
    import numba as nb
    @nb.njit(fastmath=True)
    def _loop(a, A, T, C, peak, lo, st):
        out = np.empty(a.shape, np.float32); n = len(T) - 2
        for y in range(a.shape[0]):
            for x in range(a.shape[1]):
                r, g, b = a[y, x, 0], a[y, x, 1], a[y, x, 2]; c0 = c1 = c2 = 0.
                p = max(A[0, 0] * r + A[0, 1] * g + A[0, 2] * b, 0.); q = max(A[1, 0] * r + A[1, 1] * g + A[1, 2] * b, 0.); s = max(A[2, 0] * r + A[2, 1] * g + A[2, 2] * b, 0.)
                v = [0., 0., 0.]
                for k in range(3):
                    t = (math.log2(max(A[3 + k, 0] * p + A[3 + k, 1] * q + A[3 + k, 2] * s, 1e-10)) - lo) * st; i = min(max(int(t), 0), n); f = t - i; v[k] = T[i] + (T[i + 1] - T[i]) * f
                for k in range(3): u = max(C[k, 0] * v[0] + C[k, 1] * v[1] + C[k, 2] * v[2], 0.) ** 2.2; c0 += C[3, k] * u; c1 += C[4, k] * u; c2 += C[5, k] * u
                out[y, x, 0] = min(max(c0, 0.), peak); out[y, x, 1] = min(max(c1, 0.), peak); out[y, x, 2] = min(max(c2, 0.), peak)
        return out
    _slow, _tab = film_.shown, {}
    def _shown(light, look="film", peak=1.0):
        "film.py's look for film and soft, its curve read from a table of 2^17 steps"
        if look == "vivid": return _slow(light, look, peak)
        lo, hi = -34., 24.
        if (look, peak) not in _tab:
            x = 2. ** np.linspace(lo, hi, 2 ** 17 + 1); up = np.maximum(x, .18); L_, K = film_._long, film_._curve
            _tab[look, peak] = np.where(x > .18, L_(look, up, peak) * (K(look, up) / L_(look, up, 1.)) ** (1 / peak ** 2), K(look, x)) ** (1 / 2.2)
        F_ = film_.FILM if look == "film" else np.eye(3); return _loop(np.ascontiguousarray(light, np.float32), np.concatenate([film_.TO_2020, film_.INSET]), _tab[look, peak], np.concatenate([film_.OUTSET @ F_, np.linalg.inv(film_.TO_2020)]), peak, lo, 2 ** 17 / (hi - lo))
except ImportError: _shown = None
if not os.environ.get("EXACT"):
    film_._gauss = _fast
    if _shown: film_.shown = _shown
def load(src, names=("RGB", "RGBA", "Combined.RGB", "Combined.RGBA")):
    with OpenEXR.File(src) as e: c = e.channels(); k = next((n for n in names if n in c), None) or next(iter(c)); return np.array(c[k].pixels)[..., :3].astype(np.float32)
def one(src, dst, kw):
    cv2.setNumThreads(1); im = load(src); kw = dict(kw); f = int("".join(c for c in os.path.basename(src) if c.isdigit()) or 0); vg = kw.pop("vignette", 0.)
    if vg:
        h, w = im.shape[:2]; y, x = np.mgrid[0:h, 0:w]; r2 = ((x / w - .5) ** 2 + ((y / h - .5) * h / w) ** 2) / .33; im = im * (1 - vg * r2 ** 1.2)[..., None]
    look, ex = kw.pop("look", "film"), kw.pop("exposure", 0.); a = film(np.nan_to_num(im), Finish(**{{"from": "bloom_from"}.get(k, k): v for k, v in kw.items()}), look, ex, 1., f)
    cv2.imwrite(dst, (np.clip(a, 0, 1) * 255 + .5).astype(np.uint8)[:, :, ::-1]); return dst
def parse(args):
    kw = {}
    for a in args: k, v = a.split("=", 1); kw[k] = v if k == "look" else (tuple(map(float, v.split(","))) if "," in v else float(v))
    return kw
def ff():
    import shutil
    if shutil.which("ffmpeg"): return "ffmpeg"
    return os.path.expanduser("~/science/bin/ffmpeg")
def main(a):
    jobs, mp4, fps = 8, None, "24"; pos, kv = [], []
    while a:
        x = a.pop(0)
        if x == "--jobs": jobs = int(a.pop(0))
        elif x == "--mp4": mp4 = a.pop(0)
        elif x == "--fps": fps = a.pop(0)
        elif "=" in x: kv.append(x)
        else: pos.append(x)
    src, dst = pos; os.makedirs(dst, exist_ok=True); kw = parse(kv); fs = sorted(f for f in os.listdir(src) if f.endswith(".exr") and ".part" not in f)
    with cf.ProcessPoolExecutor(jobs) as ex: list(ex.map(one, [os.path.join(src, f) for f in fs], [os.path.join(dst, f[:-4] + ".png") for f in fs], [kw] * len(fs)))
    if mp4:
        os.makedirs(os.path.dirname(os.path.abspath(mp4)), exist_ok=True); subprocess.run([ff(), "-y", "-loglevel", "error", "-framerate", fps, "-pattern_type", "glob", "-i", os.path.join(dst, "*.png"), "-c:v", "libx264", "-crf", "12", "-preset", "slow", "-pix_fmt", "yuv420p", "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace", "bt709", "-vf", "scale=out_color_matrix=bt709:out_range=tv", "-movflags", "+faststart", mp4], check=True)
if __name__ == "__main__": main(sys.argv[1:])
