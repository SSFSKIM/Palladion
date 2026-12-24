"""Shot 3, "noon in Syene", through the camera and finish, or with any part left out.
  syene.py OUT --art DIR [--frames A:B|a,b,c] [--size WxH] [--version V] [--shutter all|scenery] [--mix light|encoded] [--hdr] [--jobs N]
V: all, plain (layers moved and scaled to match the camera, nothing else), no-depth, no-lens, no-blur, no-hdr, no-finish.
Writes 16-bit frames (.rgb48; PQ over BT.2020 with --hdr) and, for an ordinary screen, PNG."""
import argparse, json, math, time
from concurrent.futures import ProcessPoolExecutor
from dataclasses import replace
from pathlib import Path
import numpy as np
from lens import *
from shot import ease, key, pq
from stones import Stones

FPS, N = 24, 192
def spline(P, u):
    u = min(max(u, 0.0), len(P) - 1.0); i = min(int(u), len(P) - 2); f = u - i
    a, b, c, d = P[max(i - 1, 0)], P[i], P[i + 1], P[min(i + 2, len(P) - 1)]
    return b + .5*f*(c - a + f*(2*a - 5*b + 4*c - d + f*(3*(b - c) + d - a)))

class Shot:
    def __init__(self, folder):
        self.folder = folder; J = json.loads((folder/"layers.json").read_text()); self.J = J
        self.path = np.array(J["camera"], np.float64); self.paper = np.load(folder/"paper.npy").astype(np.float32); self.stones = Stones(folder/"well")
        if self.paper.ndim == 2: self.paper = self.paper[..., None]
        kid = next(l for l in J["layers"] if l["name"] == "kid"); to = np.array([t[0] for t in kid["track"]])
        d = to - self.path[:, 2]                                              # the focus stays with the child, then goes on to what he looks at
        for n in range(N): d[n] += (7.2 - d[n])*ease((n - 128)/34)
        k = np.exp(-.5*(np.arange(-9, 10)/3.5)**2); k /= k.sum(); self.focus = np.convolve(np.pad(d, 9, mode="edge"), k, "valid")
        self.still, self.cache = {}, {}
        for l in J["layers"]:
            if len(set(l["frames"])) == 1: self.still[l["name"]] = self.load(l["name"], l["frames"][0])
        self.moves = self.motion()

    def load(self, name, file): return mips(np.load(self.folder/name/file).astype(np.float32))

    def picture(self, name, file):
        if name in self.still: return self.still[name]
        if self.cache.get(name, (None,))[0] != file: self.cache[name] = (file, self.load(name, file))
        return self.cache[name][1]

    def motion(self):
        """How fast each layer goes, in metres a second: from where the middle of what is drawn stands in the world."""
        keep = Path("moves.json")
        if keep.exists(): return json.loads(keep.read_text())
        out = {}
        for l in self.J["layers"]:
            if "track" not in l: continue
            mid, P = {}, []
            for n in range(N):
                f, k = l["frames"][n], l["track"][n]
                if f is None or k is None: P.append(None); continue
                if f not in mid:
                    a = np.load(self.folder/l["name"]/f, mmap_mode="r")[::4, ::4, 3].astype(np.float32); s = max(a.sum(), 1e-6)
                    mid[f] = ((a.sum(0)*np.arange(a.shape[1])).sum()/s*4, (a.sum(1)*np.arange(a.shape[0])).sum()/s*4)
                P.append(((mid[f][0] - k[2])*k[1], (k[3] - mid[f][1])*k[1], k[0]))
            r = 1 if l["name"] == "kid" else 3; V = []
            for n in range(N):
                if P[n] is None: V.append([0, 0, 0]); continue
                i, j = n, n
                while i > max(n - r, 0) and P[i - 1] is not None: i -= 1
                while j < min(n + r, N - 1) and P[j + 1] is not None: j += 1
                v = [(P[j][q] - P[i][q])*FPS/(j - i) if j > i else 0.0 for q in range(3)]
                V.append([float(q) for q in v] if math.hypot(v[0], v[1]) > .25 or abs(v[2]) > .1 else [0, 0, 0])
            out[l["name"]] = V
        if "child" in self.J:
            c = np.array(self.J["child"]); g = np.gradient(c, axis=0)*FPS; out["kid"] = [[float(q) for q in v] for v in g]
        keep.write_text(json.dumps(out)); return out

    def camera(self, t):
        u = t*FPS; x, y, z, hz = spline(self.path, u)
        return Cam(x=x, y=y, z=z, focal=.03375, stop=STOP*key(u, (48, 1.0), (92, 1.7)), focus=float(max(spline(self.focus, u), .8)), rise=.5 - hz/1080)

    def layers(self, n, shutter):
        out = []
        for l in self.J["layers"]:
            f = l["frames"][n]
            if f is None: continue
            depth, mpp, ax, ay = l["track"][n] if "track" in l else (l["depth"], l["mpp"], *l["axis"])
            v = self.moves[l["name"]][n] if l["name"] in self.moves else (0, 0, 0)
            out.append(Layer(l["name"], depth, mpp, (ax - .5, ay - .5), levels=self.picture(l["name"], f), figure=l.get("figure", False), ground=l.get("ground"),
                             shutter=not (shutter == "scenery" and l.get("figure")), drift=(*v, n/FPS)))
        return out

STOP = 1.2
def frame(a):
    n, w, h, version, shutter, mix, hdr = a; S = SHOT; t = n/FPS; t0, t1 = t - .25/FPS, t + .25/FPS
    plain = version == "plain"
    depth = version != "no-depth"; lens, blur, high, fin = (not plain and version != v for v in ("no-lens", "no-blur", "no-hdr", "no-finish"))
    if depth: at = S.camera
    else:                                      # the place drawn once from where the shot begins, enlarged about the well
        c0 = S.camera(0); W = S.stones
        def at(tt):
            c = S.camera(tt); k = (W.z - c0.z)/(W.z - c.z); f0, f = c0.focal/SENSOR/(W.z - c0.z), c.focal/SENSOR/(W.z - c.z)
            side = (W.x - c.x)*f - (W.x - c0.x)*f0*k; rise = c.rise + ((W.rim - c.y)*f - (W.rim - c0.y)*f0*k)*w/h
            return replace(c0, focal=c0.focal*k, stop=c.stop*k, side=side, rise=rise, focus=c.focus + c.z - c0.z)
    light = np.zeros((h, w, 3), np.float32); notes = []
    def lay(p, xy=(0, 0)):
        x, y = xy; ph = min(p.shape[0], h - y); pw = min(p.shape[1], w - x); p = p[:ph, :pw]; under = light[y:y + ph, x:x + pw]
        if not high: p = np.concatenate([np.minimum(p[..., :3], np.maximum(p[..., 3:4], 0)), p[..., 3:4]], -1)
        if mix == "light" and not plain: under[...] = over(p, under); return
        e = np.clip(p[..., 3:4], 0, 1); c = p[..., :3]/np.maximum(e, 1e-6)
        under[...] = dec(enc(c)*e + (1 - e)*enc(under))
    todo = sorted(S.layers(n, shutter), key=lambda l: -l.depth if l.ground is None else -99 + l.depth); well = False
    for l in todo + [None]:
        if not well and (l is None or (l.ground is None and l.depth < 18.5)):
            m = 16 if blur else 1; back, front = S.stones.draw([at(t0 + (t1 - t0)*(k + .5)/m) if blur else at(t) for k in range(m)], n, w, h, lens=lens, spp=288 if lens else 96)
            lay(back + front); well = True
        if l is None: break
        p, note = draw_layer(l, at, n, t0, t1, w, h, lens=lens, steps=None if blur else 1)
        if p is None: continue
        lay(p, note.get("at", (0, 0))); notes.append(note)
    # directed over the shot: cool and a little closed in the palm's shade, then open, warm and full of contrast; only what is really bright glows
    shade = 1 - key(n, (20, 0.0), (54, 1.0)); q = key(n, (130, 0.0), (165, 1.0))
    f = replace(LOOK, peak=1000/203 if hdr else 1.0, exposure=.03 - .20*shade, shadows=tuple(np.array([-.004, .002, .022])*shade), lights=tuple(np.array([.003, .000, -.005])*(1 - shade)), bloom=.28 + .12*q)
    if fin: out = finish(light, f, n)
    elif high: out = screen(light, f.peak)
    else: out = np.clip(light, 0, 1)
    paper = S.paper
    if paper.shape[:2] != (h, w):
        from PIL import Image
        paper = np.asarray(Image.fromarray(S.paper[..., 0]).resize((w, h), Image.BOX))[..., None]
    out = dec(enc(np.maximum(out, 0))*paper*np.array([1.0, .994, .975], np.float32)).astype(np.float32)
    return out, notes

LOOK = Finish(bloom=.28, bloom_from=1.35, halation=.16, grain=.007, contrast=1.22, pivot=.92, saturation=1.05)

def save(args):
    out, a = Path(args[0]), args[1]; n, w, h, *_, hdr = a
    img, notes = frame(a); e = pq(img) if hdr else np.clip(enc(img), 0, 1)
    if hdr: np.ascontiguousarray((e*65535 + .5).astype("<u2")).tofile(out/f"{n:04d}.rgb48")
    else:
        from PIL import Image
        r = np.random.default_rng(n).random(e.shape[:2] + (1,), np.float32)
        Image.fromarray(np.clip(e*255 + r, 0, 255).astype(np.uint8)).save(out/f"{n:04d}.png", compress_level=1)
    return n, notes

if __name__ == "__main__":
    p = argparse.ArgumentParser(); p.add_argument("out"); p.add_argument("--art", required=True); p.add_argument("--frames", default=f"0:{N}"); p.add_argument("--size", default="1920x1080")
    p.add_argument("--version", default="all"); p.add_argument("--shutter", choices=("all", "scenery"), default="scenery"); p.add_argument("--mix", choices=("light", "encoded"), default="light")
    p.add_argument("--hdr", action="store_true"); p.add_argument("--jobs", type=int, default=16); p.add_argument("--notes", action="store_true"); p.add_argument("--stop", type=float, default=STOP)
    a = p.parse_args(); w, h = map(int, a.size.split("x")); Path(a.out).mkdir(parents=True, exist_ok=True); STOP = a.stop
    ns = [int(x) for x in a.frames.split(",")] if ":" not in a.frames else list(range(*[int(x) for x in a.frames.split(":")]))
    t = time.time(); SHOT = Shot(Path(a.art)); frame((0, 64, 36, "all", "all", "light", False)); SHOT.cache.clear(); print("ready", round(time.time() - t, 1), "s", flush=True); t = time.time()
    with ProcessPoolExecutor(a.jobs) as ex:      # forked: the standing layers are shared
        for n, notes in ex.map(save, [(a.out, (n, w, h, a.version, a.shutter, a.mix, a.hdr)) for n in ns], chunksize=max(len(ns)//a.jobs//2, 1)):
            if a.notes: print(n, *(f"{q['name']}:r{q['radius']},m{q['move']},x{q['steps']}" for q in notes))
    print(len(ns), "frames", round(time.time() - t, 1), "s")
