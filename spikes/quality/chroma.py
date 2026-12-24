# Luma that allows for 4:2:0 (shaders/loop/samples10.slang), on frames with a colour a pixel made from a cut: the error in
# brightness, in 10-bit codes, of today's luma, of ours in squares of 16 px, and with every neighbour. luma2.py DIR SHOT...
import subprocess, sys, os
os.environ["OMP_NUM_THREADS"] = os.environ["VECLIB_MAXIMUM_THREADS"] = "1"
import numpy as np
W, H = 1920, 1080
KR, KB = .2126, .0722; KG = 1 - KR - KB
W3 = np.array([KR, KG, KB], "f4")
dec = lambda v: np.where(v <= .04045, v / 12.92, ((np.maximum(v, 0) + .055) / 1.055) ** 2.4)
enc = lambda x: np.where(x <= .0031308, 12.92 * x, 1.055 * np.maximum(x, 1e-9) ** (1 / 2.4) - .055)
slope = lambda v: np.where(v <= .04045, 1 / 12.92, 2.4 / 1.055 * ((np.maximum(v, 0) + .055) / 1.055) ** 1.4)
def rgb(y, cb, cr):
    r, b = y + 2 * (1 - KR) * cr, y + 2 * (1 - KB) * cb
    return np.stack([r, (y - KR * r - KB * b) / KG, b], -1)
def up(c, tile=0):  # bilinear, centre-sited; with tile: no block past the tile's edge is known
    h, w = c.shape
    out = np.zeros((2 * h, 2 * w), "f4")
    iy, ix = np.arange(2 * h), np.arange(2 * w)
    by, bx = iy // 2, ix // 2
    ny, nx = by + np.where(iy % 2, 1, -1), bx + np.where(ix % 2, 1, -1)
    ny, nx = np.where((ny < 0) | (ny >= h), by, ny), np.where((nx < 0) | (nx >= w), bx, nx)
    if tile:
        tw, th = (x // 2 for x in tile)
        ny, nx = np.where(ny // th != by // th, by, ny), np.where(nx // tw != bx // tw, bx, nx)
    g = lambda a, b: c[np.ix_(a, b)]
    return (9 * g(by, bx) + 3 * g(ny, bx) + 3 * g(by, nx) + g(ny, nx)) / 16
near = lambda c: c.repeat(2, 0).repeat(2, 1)
qy = lambda y: np.clip(np.round(64 + 876 * y), 64, 940) / 876 - 64 / 876
qc = lambda c: np.clip(np.round(512 + 896 * c), 64, 960) / 896 - 512 / 896
def lum(v): return dec(np.clip(v, 0, 1)) @ W3
def step(y, cbh, crh, want):
    v = rgb(y, cbh, crh); c = np.clip(v, 0, 1)
    s = (slope(c) * W3).sum(-1)
    return y + (want - lum(v)) / np.maximum(s, 1e-3)

def spread(c, own_px, squares):  # what a pixel is given of its neighbours' colour; past a square's edge a guess
    h, w = c.shape; H2, W2 = 2 * h, 2 * w
    iy, ix = np.arange(H2)[:, None], np.arange(W2)[None]; by, bx = iy // 2, ix // 2
    dy, dx = np.where(iy % 2, 1, -1), np.where(ix % 2, 1, -1)
    at = lambda j, i: c[np.clip(j, 0, h - 1), np.clip(i, 0, w - 1)]
    own = at(by, bx) + 0 * own_px
    lesser = lambda a, b: np.where(a > 0, np.maximum(np.minimum(a, b), 0), np.minimum(np.maximum(a, b), 0))
    def change(j, i, n, before, other):
        real = at(by + j, bx + i) - own
        if not squares: return real
        picture = (0 <= by + j) & (by + j < h) & (0 <= bx + i) & (bx + i < w)
        known = ((by + j) // 8 == by // 8) & ((bx + i) // 8 == bx // 8)
        guess = lesser(2 * (own_px - other), own - at(by - j, bx - i))
        return np.where(picture, np.where(known, real, guess), 0)
    o = own_px.reshape(h, 2, w, 2)
    side = change(0 * iy, dx, None, None, o[:, :, :, ::-1].reshape(H2, W2)); above = change(dy, 0 * ix, None, None, o[:, ::-1].reshape(H2, W2))
    both = at(by + dy, bx + dx) - own
    if squares:
        known = ((by + dy) // 8 == by // 8) & ((bx + dx) // 8 == bx // 8) & (0 <= by + dy) & (by + dy < h) & (0 <= bx + dx) & (bx + dx < w)
        both = np.where(known, both, side + above)
    return own + (side * 3 + above * 3 + both) / 16
border = np.zeros((16, 16), bool); border[[0, -1]] = True; border[:, [0, -1]] = True
d = sys.argv[1]
for shot in sys.argv[2:]:
    raw = subprocess.run(["ffmpeg", "-v", "error", "-ss", "0.5", "-i", f"{d}/{shot}.10.mkv", "-frames:v", "1", "-pix_fmt", "yuv420p10le", "-f", "rawvideo", "-"], capture_output=True).stdout
    f = np.frombuffer(raw, "<u2").astype("f4")
    y = (f[:W * H].reshape(H, W) - 64) / 876; c = (f[W * H:].reshape(2, H // 2, W // 2) - 512) / 896
    lin = dec(np.clip(rgb(y.reshape(H // 2, 2, W // 2, 2).mean((1, 3)), c[0], c[1]), 0, 1))
    v = enc(lin); h, w = v.shape[0] // 2 * 2, v.shape[1] // 2 * 2; v = v[:h, :w]
    Y = v @ W3; m = v.reshape(h // 2, 2, w // 2, 2, 3).mean((1, 3)); my = m @ W3
    raw_c = [(m[..., 2] - my) / (2 * (1 - KB)), (m[..., 0] - my) / (2 * (1 - KR))]
    px = [(v[..., 2] - Y) / (2 * (1 - KB)), (v[..., 0] - Y) / (2 * (1 - KR))]
    seen = [up(qc(k)) for k in raw_c]; want = enc(lum(v))
    ring = np.tile(border, (h // 16 + 1, w // 16 + 1))[:h, :w]
    say = []
    from pathlib import Path
    out = Path("enc"); out.mkdir(exist_ok=True)
    P = lambda x: x * (x * (x * .446091011 + .514395401) + .0514991772)
    s = [spread(k, p, True) for k, p in zip(raw_c, px)]
    luma = Y + enc(P(np.clip(v, 0, 1)) @ W3) - enc(P(np.clip(rgb(Y, *s), 0, 1)) @ W3)
    H2, W2 = h // 16 * 16, w // 16 * 16
    down = lambda x: x.reshape(h // 2, 2, w // 2, 2).mean((1, 3))
    def sharp(n, by):
        o = []
        for k, p in zip(raw_c, px):
            c1 = k
            for _ in range(n): c1 = c1 + by * down(p - up(c1))
            o.append(c1)
        return o
    base_c = raw_c
    def left(c):  # bilinear by a player that puts chroma at the left, between the rows
        x = c.repeat(2, 1).astype("f4"); n = np.concatenate([c[:, 1:], c[:, -1:]], 1); x[:, 1::2] = (c + n) / 2
        r = x.repeat(2, 0); a = np.concatenate([x[:1], x[:-1]]); b = np.concatenate([x[1:], x[-1:]]); r[::2] = .75 * x + .25 * a; r[1::2] = .75 * x + .25 * b
        return r
    def cubic(c):  # Catmull-Rom, centre
        for ax in (0, 1):
            g = lambda d: np.take(c, np.clip(np.arange(c.shape[ax]) + d, 0, c.shape[ax] - 1), ax)
            w = lambda t: (-.5 * t + t * t - .5 * t**3, 1 - 2.5 * t * t + 1.5 * t**3, .5 * t + 2 * t * t - 1.5 * t**3, -.5 * t * t + .5 * t**3)
            q = lambda t, o: sum(k * g(i + o) for k, i in zip(w(t), (-1, 0, 1, 2)))
            c = np.stack([q(.75, -1), q(.25, 0)], ax + 1).reshape([n * 2 if i == ax else n for i, n in enumerate(c.shape)])
        return c
    players = {"bilinear": up, "left": left, "repeat": near, "cubic": cubic}
    def planes(y1): return np.clip(np.round(64 + 876 * y1), 64, 940)[:H2, :W2], [np.clip(np.round(512 + 896 * k), 64, 960)[:H2 // 2, :W2 // 2] for k in raw_c]
    def judge(p, c):
        k = [(x - 512) / 896 for x in c]
        shown = rgb((p - 64) / 876, *[up(x.astype("f4")) for x in k])
        e = 876 * (enc(lum(shown)) - want[:H2, :W2]); return e, np.clip(shown, 0, 1)
    pics = {}
    M = np.array([[.4124564, .3575761, .1804375], [.2126729, .7151522, .0721750], [.0193339, .1191920, .9503041]])
    def lab(q):
        t = dec(q) @ M.T / np.array([.95047, 1, 1.08883]); f = np.where(t > 216 / 24389, np.cbrt(t), (24389 / 27 * t + 16) / 116)
        return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)
    def de00(p, q):
        L1, a1, b1 = np.moveaxis(p, -1, 0); L2, a2, b2 = np.moveaxis(q, -1, 0)
        c = (np.hypot(a1, b1) + np.hypot(a2, b2)) / 2; G = .5 * (1 - np.sqrt(c**7 / (c**7 + 25.**7)))
        a1, a2 = a1 * (1 + G), a2 * (1 + G); C1, C2 = np.hypot(a1, b1), np.hypot(a2, b2)
        h1, h2 = np.degrees(np.arctan2(b1, a1)) % 360, np.degrees(np.arctan2(b2, a2)) % 360
        dh = (h2 - h1 + 180) % 360 - 180; dh = np.where(C1 * C2 == 0, 0, dh); dH = 2 * np.sqrt(C1 * C2) * np.sin(np.radians(dh / 2))
        Lm, Cm = (L1 + L2) / 2, (C1 + C2) / 2; hm = (h1 + dh / 2) % 360; r = np.radians
        T = 1 - .17 * np.cos(r(hm - 30)) + .24 * np.cos(r(2 * hm)) + .32 * np.cos(r(3 * hm + 6)) - .2 * np.cos(r(4 * hm - 63))
        SL = 1 + .015 * (Lm - 50) ** 2 / np.sqrt(20 + (Lm - 50) ** 2); SC, SH = 1 + .045 * Cm, 1 + .015 * Cm * T
        RT = -2 * np.sqrt(Cm**7 / (Cm**7 + 25.**7)) * np.sin(r(60 * np.exp(-(((hm - 275) / 25) ** 2))))
        l, c_, h_ = (L2 - L1) / SL, (C2 - C1) / SC, dH / SH
        return np.sqrt(np.maximum(l * l + c_ * c_ + h_ * h_ + RT * c_ * h_, 0))
    truth = lab(np.clip(v[:H2, :W2], 0, 1)); box = lambda x: sum(np.roll(x, (i, j), (0, 1)) for i in (-1, 0, 1) for j in (-1, 0, 1)) / 9
    def luma_of(cs):
        s = [up(k) for k in cs]
        return Y + enc(P(np.clip(v, 0, 1)) @ W3) - enc(P(np.clip(rgb(Y, *s), 0, 1)) @ W3)
    def five(by, squares, n=1):
        o = []
        for k in raw_c:
            t = 0
            for ax in (0, 1):
                m = k.shape[ax]; at = np.arange(m); g = lambda d: np.take(k, np.clip(at + d, 0, m - 1), ax)
                l = g(-1) + g(1) - 2 * k
                if squares == 2:
                    p = px[len(o)].reshape(h // 2, 2, w // 2, 2); rise = (p[:, 1].mean(2) - p[:, 0].mean(2)) if ax == 0 else (p[..., 1].mean(1) - p[..., 0].mean(1))
                    les = lambda a, b: np.where(a > 0, np.maximum(np.minimum(a, b), 0), np.minimum(np.maximum(a, b), 0))
                    sh = (lambda q: q[:, None]) if ax == 0 else (lambda q: q[None])
                    lo, hi = g(-1) - k, g(1) - k
                    last, first = sh(at % 8 == 7), sh(at % 8 == 0)
                    l = np.where(last, les(2 * rise, -lo) + lo, np.where(first, hi - les(2 * rise, hi), lo + hi))
                elif squares:
                    hole = (at % 8 == 0) | (at % 8 == 7); l = np.where(hole[:, None] if ax == 0 else hole[None], 0, l)
                t = t + l
            o.append(k - by / 8 * t)
        return o
    for name, cs, off in (("before", base_c, -6), ("five", five(1, False), -6), ("five, zero", five(1, True), -6), ("five, guess", five(1, 2), -6)) if 1 else (("before", base_c, -6), ("before, chroma QP -9", base_c, -9), ("step 1", sharp(1, 1.), -6), ("step 1.5", sharp(1, 1.5), -6), ("step 1, chroma QP -4", sharp(1, 1.), -4), ("three", sharp(3, 1.), -6)):
        raw_c = cs
        p, c = planes(Y)
        (out / "a.yuv").write_bytes(b"".join(x.astype("<u2").tobytes() for x in (p, *c)))
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "-s", f"{W2}x{H2}", "-i", str(out / "a.yuv"), "-c:v", "libx265", "-preset", "veryfast", "-x265-params", f"log-level=none:qp=21:cbqpoffs={off}:crqpoffs={off}:keyint=1", str(out / "a.hevc")], check=True)
        raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(out / "a.hevc"), "-f", "rawvideo", "-pix_fmt", "yuv420p10le", "-"], capture_output=True).stdout
        g = np.frombuffer(raw, "<u2").astype("f4"); n = H2 * W2; r = f"{name:22}{(out / 'a.hevc').stat().st_size:7} B"
        for pn, f_ in players.items():
            k = [(x - 512) / 896 for x in g[n:].reshape(2, H2 // 2, W2 // 2)]
            got = np.clip(rgb((g[:n].reshape(H2, W2) - 64) / 876, *[f_(x) for x in k]), 0, 1)
            d = de00(truth, lab(got)); d3 = de00(lab(enc(box(dec(np.clip(v[:H2, :W2], 0, 1))))), lab(enc(box(dec(got)))))
            r += f" | {pn} {d.mean():.3f} rms {np.sqrt((d**2).mean()):.2f} far {d3.mean():.3f} >2 {(d3 > 2).mean() * 100:.2f}%"
        say.append(r)
    raw_c = base_c; print(shot, *say, sep="\n   ", flush=True)
    row = None
