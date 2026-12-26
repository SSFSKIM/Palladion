"""Draws the scenes of the study by the exact light, the form and its rivals, and compares them. GLOW.md has the commands."""
import argparse, ctypes, os, subprocess, sys, time
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import uniform_filter
import scenes

HERE = Path(__file__).parent
OUT = Path(os.environ.get("GLOW_OUT", Path.home() / "3d-glow/out"))
_f = np.float32
P = lambda a: a.ctypes.data_as(ctypes.c_void_p)


def library():
    so, src = HERE / "libglow.so", HERE / "glow.cpp"
    dep = Path(os.environ.get("EMBREE", Path.home() / "3d-glow/dep"))
    if not so.exists() or so.stat().st_mtime < src.stat().st_mtime:
        subprocess.check_call(["clang++-20", "-std=c++20", "-O3", "-march=native", "-ffast-math", "-fno-finite-math-only", "-shared", "-fPIC", f"-I{dep}/include", str(src), "-o", str(so) + ".new", f"-L{dep}/lib", "-lembree4", f"-Wl,-rpath,{dep}/lib", "-pthread"])
        os.replace(str(so) + ".new", so)
    l = ctypes.CDLL(str(so))
    l.world_new.restype = ctypes.c_void_p
    l.body_info.restype = ctypes.c_size_t
    return l


L = library()
SPOT = np.dtype([("at", _f, 3), ("g", _f, 3), ("n", _f, 3), ("v", _f, 3), ("albedo", _f, 3), ("rough", _f), ("metal", _f), ("id", np.int32), ("through", _f)])


class Set(ctypes.Structure):
    _fields_ = [(n, t) for n, t in (("open", ctypes.c_float), ("soft", ctypes.c_float), ("corners", ctypes.c_float), ("finest", ctypes.c_int), ("rays", ctypes.c_int), ("own", ctypes.c_int), ("ratio", ctypes.c_int), ("reach", ctypes.c_float), ("least", ctypes.c_float), ("widest", ctypes.c_int), ("still", ctypes.c_int), ("frame", ctypes.c_uint32), ("filter", ctypes.c_int), ("colour", ctypes.c_int), ("groups", ctypes.c_int), ("classic", ctypes.c_int), ("settle", ctypes.c_int), ("few", ctypes.c_float), ("held", ctypes.c_int), ("sharp", ctypes.c_float), ("astride", ctypes.c_float), ("close", ctypes.c_float), ("even", ctypes.c_float), ("bend", ctypes.c_float), ("sure", ctypes.c_float), ("dense", ctypes.c_float), ("apart", ctypes.c_int), ("fair", ctypes.c_float), ("fairMost", ctypes.c_float), ("fairLeast", ctypes.c_float))]


DEFAULT = dict(open=.35, soft=0., corners=0., finest=0, rays=4, own=32, ratio=1, reach=.5, least=3., widest=8, still=1, frame=0, filter=1, colour=1, groups=1, classic=0, settle=1, few=24., held=1, sharp=1.2, astride=2.5, close=.16, even=.1, bend=0., sure=2., dense=0., apart=0, fair=0., fairMost=3., fairLeast=1.5)


COARSE = dict(rays=4, own=16, early=4, dense=20., bend=.1, sure=1., alike=.9, reach=.2, widest=24., closer=.15, alone=16, turned=.5, uneven=1e9)


class Coarse(ctypes.Structure):
    _fields_ = [(n, ctypes.c_int if type(v) is int else ctypes.c_float) for n, v in COARSE.items()]


class World:
    def __init__(self, scene, W=480, H=270, crop=(0, 0, 1, 1), order=1, block=64, gloss=None, framed=True):
        self.gloss, self.framed = gloss, framed
        self.scene, self.W, self.H, self.crop = scene, W, H, np.float32(crop)
        self.w, self.how = None, (order, block)
        self.moves = scene.rest.__code__.co_argcount > 1

    def at(self, t):
        self.t = t
        if self.w is None or self.moves:
            if self.w is not None:
                L.world_free(self.w)
            v, n, tr, m = (np.ascontiguousarray(a, d) for a, d in zip(self.scene.rest(t) if self.moves else self.scene.rest(), (_f, _f, np.uint32, _f)))
            self.rest_ = v, n, tr, m
            if self.gloss:  # roughness by colour, so that each thing has its own; every third is a metal
                m = m.copy()
                kinds, at = np.unique(m[:, :3], axis=0, return_inverse=True)
                m[:, 3] = np.array(self.gloss)[at.ravel() % len(self.gloss)]
                m[:, 4] = (at.ravel() % 3 == 2)
            self.w = ctypes.c_void_p(L.world_new(P(v), P(n), ctypes.c_size_t(len(v)), P(tr), ctypes.c_size_t(len(tr)), P(m)))
        f = np.float32(self.scene.frame(t) if hasattr(self.scene, "frame") and self.framed else [[0, 0, 0], [1, 0, 0], [0, 1, 0], [0, 0, 1]])
        L.frame(P(f))
        if hasattr(self.scene, "cells"):
            low, side, c, takes = self.scene.cells(t)
            self.cells = [np.ascontiguousarray(a, d) for a, d in ((low, _f), (c.shape[:3], np.int32), (c, _f), (takes, _f))]
            low, n, c, takes = self.cells
            L.body_cells(self.w, P(low), ctypes.c_float(side), P(n), P(c), P(takes), self.how[1])
            self.body = c
        else:
            self.body, self.light = (np.ascontiguousarray(x) for x in self.scene.body(t))
            self.hold()
        cam = self.scene.look(t, self.W, self.H)
        self.s, self.glow = np.zeros((self.H, self.W), SPOT), np.zeros((self.H, self.W, 3), _f)
        L.spots(self.w, P(cam), self.W, self.H, P(self.crop), P(self.s), P(self.glow))
        return self

    def hold(self, order=None, block=None):
        self.how = tuple(y if x is None else x for x, y in zip((order, block), self.how))
        L.body_set(self.w, P(self.body), P(self.light), ctypes.c_size_t(len(self.body)), *self.how)

    def zeros(self): return np.zeros((self.H, self.W, 3), _f)

    def exact(self, n=4096, seed=1, lobes=False):
        m, l = self.zeros(), self.zeros()
        L.exact(self.w, P(self.s), self.W, self.H, n, seed, P(m), P(l) if lobes else None)
        return (m, l) if lobes else m

    def thrown(self, n=256, steps=8, seed=1):
        m = self.zeros()
        L.thrown(self.w, P(self.s), self.W, self.H, n, steps, seed, P(m))
        return m

    def set(self, **k): return Set(**{**DEFAULT, **k})

    def unshadowed(self, **k):
        m, n = self.zeros(), np.zeros((self.H, self.W, 2), _f)
        L.unshadowed(self.w, P(self.s), self.W, self.H, ctypes.byref(self.set(**k)), P(m), None, P(n))
        return m, n

    def unshadowed_exact(self, step):
        s = np.ascontiguousarray(self.s[step // 2::step, step // 2::step])
        m = np.zeros(s.shape + (3,), _f)
        L.unshadowed_exact(self.w, P(s), s.size, P(m))
        return m

    def lit(self, lobes=False, **k):
        m, l, sh, st = self.zeros(), self.zeros(), np.zeros((self.H, self.W), _f), np.zeros(8)
        L.lit(self.w, P(self.s), self.W, self.H, ctypes.byref(self.set(**k)), P(m), P(l) if lobes else None, P(sh), P(st))
        self.stats = dict(zip(("rays", "steps", "looked", "own", "need", "lit", "pieces"), st))
        self.share = sh
        return (m, l) if lobes else m

    def cells_make(self, finest=0, maps=2, rays=16):
        n = L.cells_make(self.w, finest, maps, rays)
        assert n >= 0
        o = np.zeros(4)
        L.cells_info(P(o))
        self.cells_ = dict(zip(("cells", "maps", "finest", "own"), o.astype(int)))

    def places(self, finest=0, maps=2, maprays=16, lobes=False, **k):
        """The form by cells that stand still."""
        self.cells_make(finest, maps, maprays)
        m, l, sh, st = self.zeros(), self.zeros(), np.zeros((self.H, self.W), _f), np.zeros(8)
        L.lit_cells(self.w, P(self.s), self.W, self.H, ctypes.byref(self.set(**k)), P(m), P(l) if lobes else None, P(sh), P(st))
        self.stats = dict(zip(("rays", "steps", "looked", "own", "need", "lit", "pieces"), st))
        self.share = sh
        return (m, l) if lobes else m

    def coarse(self, finest=0, maps=1, maprays=16, how={}, **k):
        self.cells_make(finest, maps, maprays)
        m, st = self.zeros(), np.zeros(8)
        self.kind = np.zeros((self.H, self.W), np.uint8)
        L.lit_coarse(self.w, P(self.s), self.W, self.H, ctypes.byref(self.set(**k)), ctypes.byref(Coarse(**{**COARSE, **how})), P(m), P(self.kind), P(st))
        self.stats = dict(zip(("rays", "steps", "looked", "own", "need", "lit", "pieces"), st))
        return m

    def balls(self, count, n=64):
        m = self.zeros()
        L.balls(self.w, P(self.s), self.W, self.H, count, n, P(m))
        return m

    def picture(self, matte, lobe=None):
        c = self.s["albedo"] * (1 - self.s["metal"][..., None]) * (matte + getattr(self.scene, "sky", 0) * (self.s["id"] >= 0)[..., None])
        return (c if lobe is None else c + lobe) * self.s["through"][..., None] + self.glow


def shown(c, exposure=1.0):
    """From light to codes 0 to 1: straight in the dark, a soft shoulder to white."""
    c = 1 - np.exp(-np.maximum(c, 0) * exposure)
    return np.where(c <= .0031308, 12.92 * c, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - .055)


def oklab(srgb):
    c = np.where(srgb <= .04045, srgb / 12.92, ((srgb + .055) / 1.055) ** 2.4)
    m = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]])
    n = np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .7827717662, -.8086757660]])
    return np.cbrt(np.maximum(c @ m.T, 0)) @ n.T * 100


def error(a, b, wide=9):
    """OKLab x 100 between two shown pictures: means over `wide` pixels; its mean, its worst hundredth, its worst place."""
    d = oklab(a) - oklab(b)
    d = np.linalg.norm(np.stack([uniform_filter(d[..., k], wide) for k in range(3)], -1), axis=-1)
    return d


def told(d): return f"{d.mean():.3f} {np.percentile(d, 99):.2f} {d.max():.2f}"


def sheet(rows_, path, scale=1):
    """rows_: lists of (title, picture 0..1)."""
    h, w = rows_[0][0][1].shape[:2]
    n = max(len(r) for r in rows_)
    im = Image.new("RGB", (n * (w * scale + 4), len(rows_) * (h * scale + 18)), (24, 24, 24))
    d = ImageDraw.Draw(im)
    for j, r in enumerate(rows_):
        for i, (t, p) in enumerate(r):
            q = Image.fromarray((np.clip(p, 0, 1) * 255 + .5).astype(np.uint8))
            if scale != 1:
                q = q.resize((w * scale, h * scale), Image.NEAREST)
            im.paste(q, (i * (w * scale + 4), j * (h * scale + 18) + 14))
            d.text((i * (w * scale + 4) + 2, j * (h * scale + 18) + 1), t, fill=(230, 230, 230))
    path.parent.mkdir(parents=True, exist_ok=True)
    im.save(path)


def signed(a, b, k=8): return np.clip(.5 + (a - b) * k, 0, 1)


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("scene"), a.add_argument("--time", type=float), a.add_argument("--exact", type=int, default=1024)
    o = a.parse_args()
    s = scenes.SCENES[o.scene]()
    w = World(s)
    for t in [o.time] if o.time is not None else s.times:
        c = time.time()
        w.at(t)
        e = time.time()
        m = w.exact(o.exact)
        print(t, len(w.body), "triangles", f"{e - c:.2f} s built", f"{time.time() - e:.2f} s lit", flush=True)
        Image.fromarray((shown(w.picture(m), s.exposure) * 255).astype(np.uint8)).save(OUT / f"{o.scene}-{t}.png")
