"""Shot 3 through the camera and finish, or with any of the four left out.
  shot.py OUT [--art DIR] [--frames A:B] [--size WxH] [--version all|plain|no-depth|no-lens|no-blur|no-hdr|no-finish] [--hdr] [--jobs N]
Writes OUT/%04d.npy? no: 16-bit PNG frames, sRGB for a screen, or PQ over BT.2020 with --hdr."""
import argparse, json, math, os, sys, time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import numpy as np
from lens import *
from well import Well

FPS = 24
def ease(x): x = min(max(x, 0), 1); return x*x*x*(x*(6*x - 15) + 10)
def key(t, *ks):
    if t <= ks[0][0]: return ks[0][1]
    for (a, u), (b, v) in zip(ks, ks[1:]):
        if t <= b: return u + (v - u)*ease((t - a)/(b - a))
    return ks[-1][1]

LENGTH = 7.0
WELL = Well()
def camera_fixed(t):
    z = key(t, (0.0, 0.0), (5.4, 9.0))
    f = key(t, (0.7, 2.6), (2.4, 14.0 - z))                 # the near palm, then the well, wherever the camera is
    return Cam(x=key(t, (0.0, -1.3), (4.8, 0.0)), y=key(t, (0.6, 1.62), (5.2, 2.6)), z=z, rise=key(t, (0.8, 0.02), (5.2, 0.37)), focal=0.035, stop=1.2, focus=max(f, 0.8))

# ---- a stand-in for the art ---------------------------------------------------------------------------------------------
def standins():
    rng = np.random.default_rng(3)
    from scipy.ndimage import gaussian_filter
    def tex(h, w, s, lo, hi):
        n = sum(gaussian_filter(rng.standard_normal((h, w)), s/2**k)*(s/2**k)*0.5**k for k in range(4)); n = (n - n.min())/(n.max() - n.min())
        return (lo + (hi - lo)*n)[..., None]
    L = []
    def add(name, depth, mpp, axis, rgb, alpha, motion=None):
        a = np.clip(alpha, 0, 1)[..., None].astype(np.float32)
        L.append(Layer(name, depth, mpp, axis, mips(np.concatenate([rgb*a, a], -1).astype(np.float32)), motion=motion))
    h, w = 1100, 2400
    y = np.linspace(1, 0, h)[:, None]
    sky = np.array([.30, .55, 1.0])*(0.5 + 0.35*y[..., None]) + np.array([1.0, .85, .6])*(1 - y[..., None])**2*0.8
    add("sky", 4000, 3.6, (w/2, h*0.80), np.broadcast_to(sky, (h, w, 3)), np.ones((h, w)))
    def ridge(name, depth, col, base, amp, seed):
        r = np.random.default_rng(seed); x = np.linspace(0, 1, 2400)
        line = base + amp*sum(np.sin(2*np.pi*(f*x + r.random()))*0.6**i for i, f in enumerate((1.3, 3.1, 7.7, 17)))
        mpp = depth*2.4/2400; yy = (900 - np.arange(1200))[:, None]*mpp
        a = np.clip((line*depth/100 - yy)/mpp, 0, 1)
        add(name, depth, mpp, (1200, 900), np.array(col)*tex(1200, 2400, 40, .75, 1.15), a)
    ridge("hills", 700, (.72, .62, .60), 7, 1.6, 1); ridge("town", 60, (.86, .66, .42), 4.2, .5, 2)
    n = 2600; g = np.array([.93, .74, .47])*tex(n, n, 60, .7, 1.2)*tex(n, n, 5, .8, 1.15)
    L.append(Layer("ground", 0.0, 0.025, (n/2, n - 1), mips(np.concatenate([g, np.ones((n, n, 1))], -1).astype(np.float32)), ground=0.0))
    def people(name, depth, xs, col, seed):
        r = np.random.default_rng(seed); mpp = depth/1600; W, H = 3000, 1400; a = np.zeros((H, W)); Y, X = np.mgrid[0:H, 0:W]; X = (X - W/2)*mpp; Y = (H*0.93 - Y)*mpp
        for x in xs:
            t = 1.55 + .2*r.random(); a = np.maximum(a, np.clip((0.115 - np.hypot(X - x, (Y - t)*0.85))/mpp, 0, 1))
            a = np.maximum(a, np.clip((0.30*np.clip((t - Y)/1.2, .25, 1)**.6 - abs(X - x - .03*np.sin(3*Y)))/mpp, 0, 1)*(Y < t - .10)*(Y > 0))
        L.append(None); L.pop(); add(name, depth, mpp, (W/2, H*0.93), np.array(col)*tex(H, W, 30, .6, 1.3), a, motion=lambda t, s=.12*(1 + seed % 3)*(-1)**seed: (s*t, .015*math.sin(7*t)))
    people("crowd_far", 20, (-5, -3.6, -2.5, 2.4, 3.7, 5.2), (.75, .5, .36), 4)
    people("crowd_mid", 9.0, (-2.9, -2.0, 1.9, 2.9), (.92, .86, .76), 5)
    people("crowd_near", 5.4, (-2.1, 1.0, 1.75), (.45, .20, .13), 6)
    # a palm close to the lens: leaves with the sun on their ribs
    mpp = 0.0012; W, H = 3200, 2200; a = np.zeros((H, W), np.float32); g = np.zeros((H, W), np.float32)
    yy, xx = np.mgrid[0:H, 0:W]
    for i in range(7):
        x0, y0, th, ln = 350 + 40*i, 150 + 60*i, .15 + .21*i, 1500
        for k in np.linspace(0.05, 1, 46):
            cx, cy = x0 + ln*k*math.cos(th + .35*k), y0 + ln*k*math.sin(th + .35*k)
            for side in (-1, 1):
                phi = th + .35*k + side*(1.0 - .35*k); L_ = 420*(1 - .7*k)*(.5 + k if k < .5 else 1)
                X0, X1, Y0, Y1 = [int(v) for v in (max(cx - L_, 0), min(cx + L_, W), max(cy - L_, 0), min(cy + L_, H))]
                if X1 <= X0 or Y1 <= Y0: continue
                u = (xx[Y0:Y1, X0:X1] - cx)*math.cos(phi) + (yy[Y0:Y1, X0:X1] - cy)*math.sin(phi); v = -(xx[Y0:Y1, X0:X1] - cx)*math.sin(phi) + (yy[Y0:Y1, X0:X1] - cy)*math.cos(phi)
                q = np.clip(u/L_, 0, 1); half = 16*np.sqrt(q)*(1 - q)*2.4
                m = np.clip(half - abs(v) + .5, 0, 1)*(u > 0)*(u < L_)
                a[Y0:Y1, X0:X1] = np.maximum(a[Y0:Y1, X0:X1], m); g[Y0:Y1, X0:X1] = np.maximum(g[Y0:Y1, X0:X1], m*np.clip(1.6 - abs(v - half*.3), 0, 1)*(q > .2)*(q < .8)*((i*7 + int(k*46)) % 5 == 0))
    rgb = np.array([.05, .13, .035])*tex(H, W, 60, .5, 1.6) + g[..., None]*np.array([9., 8.4, 5.5])
    add("palm_near", 2.6, mpp, (1700, 900 + int(1.62/mpp) - 900), rgb, a, motion=lambda t: (.012*math.sin(1.9*t), .02*math.sin(1.3*t)))
    # a swift bird: what motion blur is for
    m2 = .004; b = np.zeros((160, 360)); Y, X = np.mgrid[0:160, 0:360]
    b = np.clip(6 - abs((Y - 70) - 34*np.sin((X - 180)/120*1.4)**2) + 1 - abs(X - 180)/40, 0, 1)*(abs(X - 180) < 170)
    add("bird", 7.0, m2, (180, 80), np.full((160, 360, 3), .035), b, motion=lambda t: (-9 + 7.5*(t - 1.2), 2.6 + .5*math.sin(5*t)))
    return L

def art(folder):
    J = json.loads((folder/"layers.json").read_text()); out = []
    for d in J["layers"]:
        files = sorted((folder/d["name"]).glob("*.npy")); cache = {}
        def load(n, files=files, cache=cache):
            i = min(n, len(files) - 1)
            if i not in cache: cache.clear(); cache[i] = mips(np.load(files[i]).astype(np.float32))
            return cache[i]
        out.append(Layer(d["name"], d["depth"], d["mpp"], tuple(d["axis"]), frame=load, blend=d.get("blend", "over"), figure=d.get("figure", False), ground=d.get("ground")))
    return out

def ray(t, w):
    """The drawn sunray that falls on the water: a layer in the well's plane."""
    grow = ease((t - 4.2)/0.9); H, W = 2600, 60; mpp = 0.0025
    y = np.arange(H)[:, None]; a = np.clip(3.4 - abs(np.arange(W)[None] - W/2 + .5), 0, 1)*(y < H*grow)
    a = np.repeat(a, 1, 0)*1.0
    a = np.broadcast_to(a, (H, W)).astype(np.float32)[..., None]
    return Layer("ray", WELL.z - 1e-4, mpp, (W/2, H + WELL.water/mpp), mips(np.concatenate([a*np.array([1.0, .80, .12], np.float32), a], -1)))

def glass(img, t, encoded):
    """What is on the glass: a caption, laid on after the lens and the finish in its authored colours."""
    from PIL import Image, ImageDraw, ImageFont
    k = ease((t - 5.2)/.6)
    if k <= 0: return img
    h, w = img.shape[:2]; S = 3; m = Image.new("L", (w*S, h*S), 0); d = ImageDraw.Draw(m)
    f = ImageFont.load_default(size=int(46*S*h/1080))
    d.text((w*S*.5 + 60*S*h/1080, h*S*.60), "Syene, noon:  0°", fill=255, font=f)
    a = np.asarray(m.resize((w, h), Image.BOX), np.float32)[..., None]/255*k
    return dec(a*1.0 + (1 - a)*enc(img)).astype(np.float32)

def frame(args):
    n, w, h, version, hdr, folder = args
    layers = LAYERS; t = n/FPS; t0, t1 = t, t + .5/FPS
    plain = version == "plain"
    depth, lens, blur, high, fin = (not plain and version != v for v in ("no-depth", "no-lens", "no-blur", "no-hdr", "no-finish"))
    real = camera_fixed
    back, front = WELL.draw(real, t0, t1, w, h, lens=lens, blur=blur, spp=96 if h >= 1080 else 64)
    light = np.zeros((h, w, 3), np.float32); notes = []
    def lay(p, last, blend='over'):
        if not high or plain: p = np.concatenate([np.minimum(p[..., :3], np.maximum(p[..., 3:4], 0)), p[..., 3:4]], -1)
        if not plain: return over(p, last, blend)
        a = p[..., 3:4]; c = p[..., :3]/np.maximum(a, 1e-6)      # mixed as displayed values, as today
        return dec(enc(np.minimum(c, 1))*a + (1 - a)*enc(last)).astype(np.float32)
    floors = [l for l in layers if l.ground is not None]
    todo = sorted(layers + [ray(t, w)], key=lambda l: -(l.depth if l.ground is None else 59)); done = False
    for l in todo:
        if l.depth < WELL.z - 1e-6 and not done and l.name != "ray": light = lay(front, light); done = True
        if l.name == "ray": light = lay(back, light)
        if depth: at, use = real, l
        else:                                                    # one flat picture, zoomed and shifted about the well's plane
            c0 = real(0)
            def at(tt, c0=c0):
                c = real(tt); D = WELL.z - c0.z; k = D/(WELL.z - c.z); f = c0.focal*k/SENSOR/D
                return replace(c0, focal=c0.focal*k, side=(c0.x - c.x)*f, rise=c.rise + (c.y - c0.y)*f*w/h*-1 + (WELL.top - c.y)*0*f, focus=c.focus)
            use = l
        p, note = draw_layer(use, at, n, t0, t1, w, h, lens=lens, steps=None if blur else (8 if plain else 1))
        if p is not None: light = lay(p, light, l.blend); notes.append(note)
        if p is not None and lens and l.ground is None and floors:      # a soft floor before it spreads over its feet
            c = at((t0 + t1)/2); d = l.depth - c.z
            if d < 60 and max(c.coc(d*.8, w), c.coc(max(d*.5, .3), w)) > 1.0:
                q, _ = draw_floor(floors[0], at, n, t0, t1, w, h, lens, None if blur else 1, until=d)
                light = lay(q, light)
    f = Finish(bloom=.09, halation=.10, grain=.02, exposure=0.0, contrast=1.06, saturation=1.05, shadows=(.004, .0, .016), lights=(.012, .004, -.012), peak=1000/203 if hdr else 1.0)
    if fin: out = finish(light, f, n)
    else: out = screen(light, f.peak) if high and not plain else np.clip(light, 0, 1)
    return glass(out.astype(np.float32), t, True), notes

def pq(light):
    M = np.array([[.627404, .329283, .043313], [.069097, .919540, .011362], [.016391, .088013, .895595]], np.float32)
    y = np.clip(np.maximum(light, 0) @ M.T*203/10000, 0, 1)**.1593017578125
    return ((.8359375 + 18.8515625*y)/(1 + 18.6875*y))**78.84375

def save(args):
    out, a = Path(args[0]), args[1]; n, w, h, version, hdr, _ = a
    img, notes = frame(a); e = pq(img) if hdr else np.clip(enc(img), 0, 1)
    np.ascontiguousarray((e*65535 + .5).astype("<u2")).tofile(out/f"{n:04d}.rgb48")
    if not hdr:
        from PIL import Image
        Image.fromarray((e*255 + .5).astype(np.uint8)).save(out/f"{n:04d}.png")
    return n, notes

if __name__ == "__main__":
    p = argparse.ArgumentParser(); p.add_argument("out"); p.add_argument("--art"); p.add_argument("--frames", default=f"0:{int(LENGTH*FPS)}"); p.add_argument("--size", default="1920x1080")
    p.add_argument("--version", default="all"); p.add_argument("--shutter", choices=("all", "scenery"), default="all"); p.add_argument("--hdr", action="store_true"); p.add_argument("--jobs", type=int, default=20); p.add_argument("--notes", action="store_true")
    a = p.parse_args(); w, h = map(int, a.size.split("x")); Path(a.out).mkdir(parents=True, exist_ok=True)
    LAYERS = art(Path(a.art)) if a.art else standins()
    for l in LAYERS: l.shutter = not (a.shutter == "scenery" and (l.figure or "crowd" in l.name))
    ns = [int(x) for x in a.frames.split(",")] if ":" not in a.frames else list(range(*[int(x) for x in a.frames.split(":")]))
    t = time.time(); draw_layer(LAYERS[0], camera_fixed, 0, 0, .01, 64, 36); WELL.draw(camera_fixed, 0, .01, 64, 36, spp=2)
    with ProcessPoolExecutor(a.jobs) as ex:      # forked: the layers are shared
        for n, notes in ex.map(save, [(a.out, (n, w, h, a.version, a.hdr, a.art)) for n in ns]):
            if a.notes: print(n, *(f"{q['name']}:r{q['radius']},m{q['move']},x{q['steps']}" for q in notes))
    print(len(ns), "frames", round(time.time() - t, 1), "s")
