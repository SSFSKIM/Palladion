"""Drives layers.slang through probe.cpp: builds the kernels, the layers and their lists, times them and draws pictures.

    tools/env python3 spikes/round-layers/probe.py warm
    tools/measure --quiet-gpu --hold-clocks tools/env python3 spikes/round-layers/probe.py times [REGEX]
    tools/env python3 spikes/round-layers/probe.py check       closed forms on the GPU against the marched picture
    tools/env python3 spikes/round-layers/probe.py among       a haze, a pane, a glass ball half in a cloud, a solid behind:
                                                               the GPU's picture against small steps on the processor

Everything is written under $ROUND (default ~/.local/share/palladion-round-layers).
"""
import json
import os
import re
import struct
import subprocess
import sys
import threading
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
OUT = Path(os.environ.get("ROUND", Path.home() / ".local/share/palladion-round-layers"))
OUT.mkdir(parents=True, exist_ok=True)
BALL, TUBE, CONE, SOFT, HALO, BEAM, SPOT, HAZE, SHAFT, PANE = range(10)
NAMES = ["ball, two shells", "tube, two shells", "cone, two shells", "soft ball", "lamp's halo", "beam", "cone of light", "height haze", "window's shaft", "pane"]
DENSITIES = (SOFT, HALO, BEAM, SPOT, HAZE, SHAFT)


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


# ---------------------------------------------------------------- kernels
def kernel(**defines):
    """The path of the variant's file; `build_all` makes the missing ones."""
    name = "k" + "".join(f"_{k}{v}" for k, v in sorted(defines.items())) + ".spv"
    WANTED[name] = defines
    return str(OUT / name)


WANTED = {}


def build_all():
    src = HERE / "layers.slang"

    def one(item):
        name, defines = item
        to = OUT / name
        if to.exists() and to.stat().st_mtime > src.stat().st_mtime:
            return
        subprocess.run(["slangc", str(src), "-target", "spirv", "-entry", "main", "-stage", "compute", "-fvk-use-scalar-layout", "-O3",
                        "-warnings-disable", "41024,30081,41035", *[f"-D{k}={v}" for k, v in defines.items()], "-o", str(to)], check=True)

    with ThreadPoolExecutor(12) as pool:
        list(pool.map(one, list(WANTED.items())))
    exe = OUT / "probe"
    if not exe.exists() or exe.stat().st_mtime < (HERE / "probe.cpp").stat().st_mtime:
        sdk = os.environ["VULKAN_SDK"]
        subprocess.run(["g++", "-O2", "-std=c++20", f"-I{sdk}/include", str(HERE / "probe.cpp"), "-o", str(exe), f"-L{sdk}/lib",
                        f"-L{sdk}/lib/VulkanLoader/lib", "-lvulkan"], check=True)


# ---------------------------------------------------------------- the camera and the layers
class Camera:
    def __init__(self, eye, look, fov=40., aspect=16 / 9, up=(0, 0, 1)):
        self.eye = np.asarray(eye, float)
        self.f = unit(np.asarray(look, float) - self.eye)
        self.r = unit(np.cross(self.f, up))
        self.u = np.cross(self.r, self.f)
        self.hy = np.tan(np.radians(fov) / 2)
        self.hx = self.hy * aspect

    def rays(self, w, h, dx=.5, dy=.5):
        """Directions with one unit of depth along the view, one a pixel."""
        x, y = (np.arange(w) + dx) / w * 2 - 1, 1 - (np.arange(h) + dy) / h * 2
        return self.f + x[None, :, None] * self.hx * self.r + y[:, None, None] * self.hy * self.u


class Layer:
    """colour: linear light. thick: optical depth a world unit where the density is 1; a flat thing's opacity.
    tint: how much of it each colour feels."""

    def __init__(self, kind, A, c, colour, thick, a=0., b=0., mask=(.1, .1), reach=None, tint=(1, 1, 1)):
        self.kind, self.A, self.c = kind, np.asarray(A, float), np.asarray(c, float)
        self.colour, self.thick, self.a, self.b, self.mask, self.tint = colour, thick, a, b, mask, tint
        self.reach = reach  # a ball that holds it: middle, radius; None for one that is everywhere


def frame_of(axis):
    w = unit(axis)
    x = unit(np.cross(w, (0, 0, 1) if abs(w[2]) < .9 else (1, 0, 0)))
    return x, np.cross(w, x), w


def ball(c, r, colour, opacity, rough=.35, axes=None):
    """r a radius, or three along `axes` (rows)."""
    r = np.broadcast_to(np.asarray(r, float), 3)
    A = (np.eye(3) if axes is None else np.asarray(axes, float)) / r[:, None]
    return Layer(BALL, A, c, colour, opacity, rough, reach=(np.asarray(c, float), r.max()))


def soft(c, r, colour, opacity, axes=None):
    """`opacity` through the middle, along the mean of its radii."""
    l = ball(c, r, colour, 0, axes=axes)
    l.kind, l.thick = SOFT, -np.log(1 - opacity) / (np.mean(np.broadcast_to(r, 3)) * 16 / 15)
    return l


def halo(c, r, colour, opacity, core=.08):
    """`opacity` at a tenth of its radius from the lamp."""
    l = ball(c, r, colour, 0)
    p, h = np.sqrt(.01 + core**2), np.sqrt(.99)
    l.kind, l.a, l.thick = HALO, core, -np.log(1 - opacity) / (r * 2 * (np.arctan(h / p) / p - h / (1 + core**2)))
    return l


def tube(a, b, r, colour, opacity, kind=TUBE, near=0., rough=.35):
    """From a to b. A cone's point is a and r its radius at b."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    x, y, w = frame_of(b - a)
    n = np.linalg.norm(b - a)
    return Layer(kind, np.stack([x / r, y / r, w / n]), a, colour, opacity, near if kind == SPOT else rough, reach=((a + b) / 2, np.hypot(n / 2, r)))


def beam(a, b, r, colour, opacity):
    """`opacity` straight across at its beginning."""
    return tube(a, b, r, colour, -np.log(1 - opacity) / (r * 16 / 15), BEAM)


def spot(a, b, r, colour, opacity, near=.03):
    """`opacity` straight across half way."""
    return tube(a, b, r, colour, -np.log(1 - opacity) / (r * .5 * 16 / 15) / (4 * .5625), SPOT, near)


def haze(z0, scale, colour, per_unit):
    A = np.zeros((3, 3))
    A[2, 2] = 1 / scale
    return Layer(HAZE, A, (0, 0, z0), colour, per_unit)


def shaft(c, u, v, along, colour, per_unit, soft_=(.2, .2)):
    """A window with half sides u and v round c, its light going along."""
    A = np.linalg.inv(np.stack([np.asarray(x, float) for x in (u, v, along)], 1))
    mid = np.asarray(c, float) + np.asarray(along, float) / 2
    return Layer(SHAFT, A, c, colour, per_unit, mask=soft_, reach=(mid, np.linalg.norm(along) / 2 + 1.2 * (np.linalg.norm(u) + np.linalg.norm(v))))


def pane(c, u, v, colour, opacity, disc=False, tint=(1, 1, 1), rough=.2):
    u, v = np.asarray(u, float), np.asarray(v, float)
    A = np.linalg.inv(np.stack([u, v, unit(np.cross(u, v))], 1))
    return Layer(PANE, A, c, colour, opacity, rough, float(disc), reach=(np.asarray(c, float), np.hypot(np.linalg.norm(u), np.linalg.norm(v))), tint=tint)


ROW = np.dtype([("p", "f4", 3), ("at", "f4"), ("px", "f4", 3), ("inv", "f4"), ("py", "f4", 3), ("pad0", "f4"), ("d", "f4", 3), ("pad1", "f4")])
REC = np.dtype([("colour", "f4", 3), ("thick", "f4"), ("kind", "u4"), ("flags", "u4"), ("a", "f4"), ("b", "f4"), ("normal", "f4", (3, 4)), ("mask", "f4", 2), ("pad", "f4", 2)])


def row(l, cam, move=0., dt=0.):
    c = l.c + np.asarray(move, float) * dt
    at = max(float((c - cam.eye) @ cam.f), .05) if l.reach else 1.
    out = np.zeros((), ROW)
    out["p"], out["at"], out["inv"] = l.A @ (cam.eye + at * cam.f - c), at, 1 / at
    out["px"], out["py"], out["d"] = l.A @ (at * cam.hx * cam.r), l.A @ (at * cam.hy * cam.u), l.A @ cam.f
    return out


def pack(layers, cam, moments=1, moves=None):
    rec, rows = np.zeros(len(layers), REC), np.zeros((len(layers), moments), ROW)
    for i, l in enumerate(layers):
        rec[i]["colour"], rec[i]["thick"], rec[i]["kind"], rec[i]["a"], rec[i]["b"], rec[i]["mask"] = l.colour, l.thick, l.kind, l.a, l.b, l.mask
        rec[i]["normal"][:, :3], rec[i]["normal"][:, 3] = l.A, l.tint
        for m in range(moments):
            rows[i, m] = row(l, cam, 0. if moves is None else moves[i], (m + .5) / moments - .5 if moments > 1 else 0.)
    return rec, rows


def nearest_first(layers, cam):
    """By the eye's power towards each ball, its distance squared less the radius squared: of two balls that don't touch,
    the one with less lies in front on every ray, so one order serves the whole picture."""
    return sorted(range(len(layers)), key=lambda i: -1e9 if layers[i].reach is None else ((layers[i].reach[0] - cam.eye)**2).sum() - layers[i].reach[1]**2)


def tile_lists(layers, cam, w, h, moves=None):
    """By the ball that holds each layer: tiles whose rays may pass it, nearest layer first."""
    tw, th = (w + 15) // 16, (h + 15) // 16
    d = cam.f + ((np.arange(tw) * 16 + 8) / w * 2 - 1)[None, :, None] * cam.hx * cam.r + (1 - (np.arange(th) * 16 + 8) / h * 2)[:, None, None] * cam.hy * cam.u
    d /= np.linalg.norm(d, axis=-1, keepdims=True)
    wide = 8 * np.sqrt(2) * 2 * cam.hy / h
    hit = np.zeros((len(layers), th, tw), bool)
    for i, l in enumerate(layers):
        if l.reach is None:
            hit[i] = True
            continue
        c, r = l.reach[0] - cam.eye, l.reach[1]
        if moves is not None:
            r = r + np.linalg.norm(np.broadcast_to(moves[i], 3)) / 2
        along = np.maximum(d @ c, 0)
        off = np.linalg.norm(c - along[..., None] * d, axis=-1)
        hit[i] = off <= r + wide * (along + r)
    order = nearest_first(layers, cam)
    counts = hit.sum(0)
    first = np.concatenate([[0], np.cumsum(counts.ravel())])[:-1].reshape(th, tw)
    o = np.array(order, int)
    lists = np.nonzero(hit[o].transpose(1, 2, 0).reshape(-1, len(o)))[1] if len(o) else o
    return (first | np.minimum(counts, 255) << 24).astype("u4"), o[lists].astype("u4"), counts


def pack_light(c):
    c = np.clip(np.asarray(c, float), 0, 65408)
    most = c.max(-1)
    e = np.maximum(-16, np.floor(np.log2(np.maximum(most, 1e-30)))).astype(int) + 16
    step = np.exp2(e - 24.)
    up = np.floor(most / step + .5) == 512
    step, e = np.where(up, 2 * step, step), np.where(up, e + 1, e)
    m = np.floor(c / step[..., None] + .5).astype("u4")
    return m[..., 0] | m[..., 1] << 9 | m[..., 2] << 18 | e.astype("u4") << 27


def solids(depth, colour):
    out = np.zeros((*depth.shape, 2), "u4")
    out[..., 0] = depth.astype("f4").view("u4")
    out[..., 1] = pack_light(colour)
    return out


SKY, LAMP = (.35, .4, .5), (2.6, 2.5, 2.3)
DIRS = [unit((-.5, -.6, .8)), unit((.8, -.2, .3)), unit((0, .9, .4))]


class Batch:
    """Jobs for the probe; files are kept by name."""

    def __init__(self, tag):
        self.dir = OUT / tag
        self.dir.mkdir(exist_ok=True)
        self.lines, self.files = [], {}

    def keep(self, name, array):
        path = self.dir / name
        if name not in self.files:
            np.asarray(array).tofile(path)
            self.files[name] = path
        return str(path)

    def add(self, name, spv, w, h, moments, files, cam, times=1, out="-", shift=(0, 0), far=1e3, steps=512, background=(.0, .0, .0),
            sky=SKY, lamp=LAMP, dirs=DIRS):
        nums = [cam.hx, cam.hy, *shift, *background, far, *sky, *lamp, *np.concatenate(dirs), *cam.r, cam.eye[0], *cam.u, cam.eye[1], *cam.f, cam.eye[2]]
        self.lines.append(" ".join([name, spv, str(w), str(h), str(moments), str(steps), str(times), *files, str(out), *(f"{v:.8g}" for v in nums)]))

    def run(self):
        r = subprocess.run([str(OUT / "probe")], input="\n".join(self.lines) + "\n", capture_output=True, text=True)
        if r.returncode:
            raise SystemExit(r.stderr)
        return {(p := line.split())[0]: (float(p[1]), float(p[2])) for line in r.stdout.splitlines()}


def picture(path, w, h):
    v = np.fromfile(path, "u4").reshape(h, w)
    return np.stack([v & 1023, v >> 10 & 1023, v >> 20 & 1023], -1) / 1023


def png(path, rgb):
    a = np.clip(np.asarray(rgb) * 255 + .5, 0, 255).astype("u1")
    raw = np.concatenate([np.zeros((a.shape[0], 1), "u1"), a.reshape(a.shape[0], -1)], 1).tobytes()
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", a.shape[1], a.shape[0], 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def encode(x):
    x = np.asarray(x)
    return np.where(x <= .0031308, 12.92 * x, 1.055 * np.maximum(x, .0031308)**(1 / 2.4) - .055)


def look(c):
    """The kernel's AgX."""
    to = np.array([[.8424790622, .0784335999, .0792237451], [.0423282422, .8784686364, .0791661274], [.0423756549, .0784336, .8791429737]])
    back = np.array([[1.1968790051, -.0980208811, -.099029744], [-.0528968517, 1.1519031299, -.0989611768], [-.0529716355, -.0980434501, 1.1510736726]])
    c = np.clip((np.log2(np.maximum(c @ to.T, 1e-10)) + 12.47393) / 16.5, 0, 1)
    c = 15.5 * c**6 - 40.14 * c**5 + 31.96 * c**4 - 6.868 * c**3 + .4298 * c**2 + .1191 * c - .00232
    return np.clip(np.maximum(c, 0)**1.35 @ back.T, 0, 1)**2.2


# ---------------------------------------------------------------- times
SIZES = {"1080p": (1920, 1080), "4k": (3840, 2160)}


def everywhere(kind, i, cam):
    """Layer i of a kind, laid so that every pixel's ray passes through it."""
    rng = np.random.default_rng(100 + i)
    c = np.array([rng.uniform(-.4, .4), 10 + rng.uniform(-2, 2), rng.uniform(-.4, .4)])
    col = rng.uniform(.2, 1, 3)
    if kind == BALL:
        return ball(c, 9, col, .14)
    if kind == SOFT:
        return soft(c, 9, col, .3)
    if kind == HALO:
        return halo(c, 9, col, .3)
    if kind in (TUBE, CONE, BEAM, SPOT):
        a, b = c + (-30, 0, 3), c + (30, 0, -3)
        r = 8.5
        if kind in (CONE, SPOT):
            a, r = c + (-60, 0, 0), 22
        return {TUBE: lambda: tube(a, b, r, col, .14), CONE: lambda: tube(a, b, r, col, .14, CONE), BEAM: lambda: beam(a, b, r, col, .3), SPOT: lambda: spot(a, b, r, col, .3)}[kind]()
    if kind == HAZE:
        return haze(rng.uniform(-1, 1), rng.uniform(1, 3), col, .02)
    if kind == PANE:
        return pane(c, (9, 2, 0), (0, 1, 9), col, .14)
    return shaft(c, (9, 0, 0), (0, 2, 9), (3, 14, -5), col, .03)


MIXED, INLIST, ASK1, ASK2 = dict(FOLD=0), dict(FOLD=1), dict(FOLD=2, PLACES=1), dict(FOLD=2, PLACES=2)
FOLDS = {"mixed": MIXED, "listed": INLIST, "asked1": ASK1, "asked2": ASK2}


def job_list():
    """(name, defines, kinds, layers, size, moments)"""
    out = []
    none = 0
    for size in SIZES:
        for moments in (1, 8):
            tag = f"{size}|{moments}"

            def nothing():
                """What a pixel costs before any layer, again and again, since the clock follows the load."""
                nonlocal none
                none += 1
                out.append((f"none|{none}|0|{tag}", dict(KIND=SOFT, MOST=1, **MIXED), [SOFT], 0, size, moments))

            for kind in range(10):
                nothing()
                flat = kind not in DENSITIES
                for n in (1, 2, 4, 8, 16):
                    out.append((f"kind{kind}|listed|{n}|{tag}", dict(KIND=kind, MOST=16, **INLIST), [kind], n, size, moments))
                for n in (2, 4, 8) if flat else (2, 4):
                    out.append((f"kind{kind}|{'sorted' if flat else 'asked2'}|{n}|{tag}", dict(KIND=kind, MOST=n, **ASK2), [kind], n, size, moments))
            nothing()
            for n in (2, 4):
                out.append((f"kind{SOFT}|asked1|{n}|{tag}", dict(KIND=SOFT, MOST=n, **ASK1), [SOFT], n, size, moments))
            for n in (1, 4, 16):
                out.append((f"kind{SOFT}|mixed|{n}|{tag}", dict(KIND=SOFT, MOST=16, **MIXED), [SOFT], n, size, moments))
            for n in (4, 8, 16):                             # any kind in one kernel
                out.append((f"any|listed|{n}|{tag}", dict(KIND=-1, MOST=16, **INLIST), [SOFT, BALL, HAZE, PANE, SHAFT, TUBE, SPOT, BALL], n, size, moments))
            nothing()
            out.append((f"any_densities|asked2|4|{tag}", dict(KIND=-1, MOST=4, **ASK2), [SOFT, HAZE, SHAFT, SPOT], 4, size, moments))
            out.append((f"any|asked2|4|{tag}", dict(KIND=-1, MOST=4, DENSE=4, **ASK2), [SOFT, BALL, HAZE, PANE], 4, size, moments))
            out.append((f"any|asked2|8|{tag}", dict(KIND=-1, MOST=8, DENSE=4, **ASK2), [SOFT, BALL, HAZE, PANE, PANE, SOFT, PANE, BALL], 8, size, moments))
            nothing()
            for lamps in (1, 3):
                for once in (0, 1):
                    for n in (1, 4):
                        out.append((f"ball_lamps{lamps}_once{once}|listed|{n}|{tag}", dict(KIND=BALL, MOST=4, LAMPS=lamps, ONCE=once, **INLIST), [BALL], n, size, moments))
            for places in (1, 2, 3):
                for n in (1, 4):
                    out.append((f"cloud_lit{places}|listed|{n}|{tag}", dict(KIND=SOFT, MOST=4, SCATTER=places, **INLIST), [SOFT], n, size, moments))
            for n in (1, 4):
                out.append((f"tinted3|listed|{n}|{tag}", dict(KIND=SOFT, MOST=4, CH=3, **INLIST), [SOFT], n, size, moments))
            nothing()
    return out


def balls_times(ms="60"):
    """The drifting balls of triangles.py as layers: lit by one lamp, sharp and with eight moments. Tiles where two of the
    listed balls touch are drawn by the kernel that sorts, the others by the one that takes them as they come."""
    from triangles import cloud
    cam = Camera((0, 0, 0), (0, 1, 0))
    batch = Batch("balls")
    said = {}
    for size, (w, h) in SIZES.items():
        sol = batch.keep(f"solids.{size}", plain(w, h))
        for n in (20, 100, 400):
            c, r, drift, colour = cloud(n)
            c = c + drift * 80 / 60
            layers = [ball(*x, .14) for x in zip(c, r, colour)]
            moves = drift / 120                              # half of a sixtieth of a second
            tiles, lists, counts = tile_lists(layers, cam, w, h, moves)
            touch = np.linalg.norm(c[:, None] - c[None], axis=2) < r[:, None] + r[None] + .02
            np.fill_diagonal(touch, False)
            first, count = tiles.ravel() & 0xffffff, tiles.ravel() >> 24
            mixed = np.array([touch[np.ix_(lists[f:f + k], lists[f:f + k])].any() for f, k in zip(first, count)])
            said[f"{n}|{size}"] = dict(a_tile=float(count.mean()), most=int(count.max()), touching=float(mixed.mean()), empty=float((count == 0).mean()))
            order = nearest_first(layers, cam)
            view = np.array([[*(np.stack([cam.r, cam.u, cam.f]) @ (c[i] - cam.eye)), r[i]] for i in order], "f4")
            for moments in (1, 8):
                rec, rws = pack(layers, cam, moments, moves)
                files = [batch.keep(f"l.{n}.{moments}", rec), batch.keep(f"r.{n}.{moments}", rws), None, batch.keep(f"i.{n}.{size}", lists), sol]
                for what, spv, t in (("none", dict(KIND=BALL, MOST=16, LAMPS=1, **INLIST), 0 * tiles.ravel()), ("apart", dict(KIND=BALL, MOST=24, LAMPS=1, **INLIST), np.where(mixed, 0, tiles.ravel())),
                                     ("touching", dict(KIND=BALL, MOST=24, SLOTS=12, LAMPS=1, **ASK2), np.where(mixed, tiles.ravel(), 0)), ("listed", dict(KIND=BALL, MOST=24, LAMPS=1, **INLIST), tiles.ravel())):
                    files[2] = batch.keep(f"t.{what}.{n}.{size}", t.astype("u4"))
                    batch.add(f"cloud:{n}|{what}|{size}|{moments}", kernel(**spv), w, h, moments, files, cam, times=int(ms), shift=(5, 3) if moments > 1 else (0, 0), far=60.)
            files = [files[0], batch.keep(f"b.{n}", view), files[2], files[3], sol]
            batch.add(f"cloud:{n}|lists|{size}|1", str(OUT / "bins.spv"), w, h, n, files, cam, times=int(ms))
    build_all()
    subprocess.run(["slangc", str(HERE / "bins.slang"), "-target", "spirv", "-entry", "main", "-stage", "compute", "-fvk-use-scalar-layout", "-O3", "-o", str(OUT / "bins.spv")], check=True)
    with Meter() as meter:
        got = batch.run()
    (OUT / "balls.json").write_text(json.dumps(dict(meter=meter.text, tiles=said, ms=got), indent=0))
    print(meter.text)


def cloud_parts():
    """The cloud of pictures.py: 34 soft balls of one colour."""
    rng = np.random.default_rng(4)
    parts = []
    for i in range(34):
        x = rng.normal() * 1.75
        r = rng.uniform(.65, 1.25) * (1.1 - .16 * abs(x))
        parts.append(soft((x, rng.normal() * .7, 1.55 + rng.uniform(-.25, .95) * (1.2 - .25 * abs(x))), r, (1., 1., 1.), .62))
    return parts


def cloud_times(ms="60"):
    """That cloud: as a glow, lit by its own balls one by one, lit through all of them, and with its outline eaten."""
    cam = Camera((0, -9.5, 1.7), (0, 0, 1.55), fov=36)
    batch, parts, tiles_ = Batch("cloud"), cloud_parts(), {}
    for l in parts:
        l.b = 1.7
    soft_ = dict(KIND=SOFT, MOST=40)
    ways = {"none": dict(soft_, **MIXED), "glow": dict(soft_, **MIXED), "lit1": dict(soft_, SCATTER=1, **INLIST), "lit3": dict(soft_, SCATTER=3, **INLIST), "through1": dict(soft_, SCATTER=1, GROUP=1, **INLIST),
            "through3": dict(soft_, SCATTER=3, GROUP=1, **INLIST), "eaten4": dict(soft_, DETAIL=4, **MIXED), "eaten4_lit3": dict(soft_, DETAIL=4, SCATTER=3, **INLIST)}
    for size, (w, h) in SIZES.items():
        sol = batch.keep(f"solids.{size}", plain(w, h))
        for moments in (1, 8):
            moves = [(.05, 0, 0)] * len(parts)
            rec, rws = pack(parts, cam, moments, moves)
            tiles, lists, counts = tile_lists(parts, cam, w, h, moves)
            tiles_[size] = dict(a_tile=float(counts.mean()), most=int(counts.max()), empty=float((counts == 0).mean()))
            for way, defines in ways.items():
                files = [batch.keep(f"l.{moments}", rec), batch.keep(f"r.{moments}", rws), batch.keep(f"t.{size}.{way == 'none'}", (tiles * (way != "none")).astype("u4")), batch.keep(f"i.{size}", lists), sol]
                batch.add(f"{way}|{size}|{moments}", kernel(**defines), w, h, moments, files, cam, times=int(ms), shift=(5, 3) if moments > 1 else (0, 0), far=60.)
    build_all()
    with Meter() as meter:
        got = batch.run()
    (OUT / "cloud.json").write_text(json.dumps(dict(meter=meter.text, tiles=tiles_, ms=got), indent=0))
    print(meter.text)


def plain(w, h):
    d = np.full((h, w), 60., "f4")
    return solids(d, np.stack(np.broadcast_arrays(np.linspace(.05, .3, w)[None], np.linspace(.1, .4, h)[:, None], .2), -1))


class Meter:
    """The GPU's clocks and power while something runs."""

    def __enter__(self):
        self.p = subprocess.Popen(["nvidia-smi", "--query-gpu=clocks.sm,clocks.mem,power.draw,utilization.gpu", "--format=csv,noheader,nounits", "-lms", "100"], stdout=subprocess.PIPE, text=True)
        self.rows = []
        self.t = threading.Thread(target=lambda: self.rows.extend(line for line in self.p.stdout))
        self.t.start()
        return self

    def __exit__(self, *_):
        self.p.terminate()
        self.t.join()
        v = np.array([[float(x) for x in r.split(",")] for r in self.rows if r.count(",") == 3 and "N/A" not in r])
        busy = v[v[:, 3] > 50] if len(v) else v
        self.text = "" if not len(busy) else f"core {busy[:, 0].min():.0f} to {busy[:, 0].max():.0f} MHz, memory {busy[:, 1].min():.0f} MHz, {np.median(busy[:, 2]):.0f} W, at most {busy[:, 2].max():.0f}; {len(busy)} samples"


def warm(only="."):
    """Every kernel's pipeline made once, so that a timed run finds them in the driver's cache."""
    times(only, reps=0)


def times(only=".", reps=None):
    cam = Camera((0, 0, 0), (0, 1, 0))
    batch = Batch("times")
    for name, defines, kinds, n, size, moments in job_list():
        if not re.search(only, name) and not name.startswith("none"):
            continue
        w, h = SIZES[size]
        layers = [everywhere(kinds[i % len(kinds)], i, cam) for i in range(max(n, 1))]
        tag = f"{'-'.join(map(str, kinds))}.{n}.{moments}"
        rec, rws = pack(layers, cam, moments, [(.4, .2, .1)] * max(n, 1))
        files = [batch.keep(f"layers.{tag}", rec), batch.keep(f"rows.{tag}", rws), batch.keep(f"tiles.{n}.{size}", np.full(((h + 15) // 16) * ((w + 15) // 16), n << 24, "u4")),
                 batch.keep("lists", np.arange(64, dtype="u4")), str(batch.dir / f"solids.{size}")]
        if f"solids.{size}" not in batch.files:
            batch.keep(f"solids.{size}", plain(w, h))
        batch.add(name, kernel(**defines), w, h, moments, files, cam, times=reps if reps is not None else 60, shift=(5, 3) if moments > 1 else (0, 0), far=60.)
    build_all()
    with Meter() as meter:
        got = batch.run()
    if reps == 0:
        return
    path = OUT / "times.json"
    all_ = json.loads(path.read_text()) if path.exists() else {}
    all_.update({k: [*v, meter.text] for k, v in got.items()})
    path.write_text(json.dumps(all_, indent=0))
    print(meter.text, len(got), "rows")


# ---------------------------------------------------------------- the GPU's forms against pictures made in small steps
FULL = dict(KIND=-1, MOST=64, DENSE=8, SLOTS=8)


def check():
    w, h = 480, 270
    batch, todo = Batch("check"), []
    rng = np.random.default_rng(5)
    cam = Camera((0, -9, 1.5), (0, 0, 0))
    y = np.linspace(-1, 1, w)
    depth = np.where(np.abs(y)[None] < .5, 60., 9.2 + 2 * y[None]) * np.ones((h, 1))
    sol = batch.keep("solids", solids(depth, np.full((h, w, 3), .18)))
    sets = {}
    for kind in DENSITIES:
        c = lambda: rng.uniform((-3, -2, -1.5), (3, 2, 1.5))
        col = lambda: rng.uniform(.1, 1.5, 3)
        make = {SOFT: lambda: soft(c(), rng.uniform(.8, 2, 3), col(), .8, axes=np.linalg.qr(rng.normal(size=(3, 3)))[0]), HALO: lambda: halo(c(), 2, col(), .7),
                BEAM: lambda: beam(c(), c(), 1, col(), .7), SPOT: lambda: spot(c(), c() * 1.5, 1.5, col(), .6), HAZE: lambda: haze(-1.5, .8, col(), .1),
                SHAFT: lambda: shaft(c(), (.9, 0, 0), (0, .3, 1), (1.5, 2, -3), col(), .5)}[kind]
        sets[NAMES[kind]] = [make()]
        sets[NAMES[kind] + ", four"] = [make() for _ in range(4)]
    sets["one of each"] = [sets[NAMES[k]][0] for k in DENSITIES]
    sets["camera within"] = [soft((0, -9, 1), 4, (1, .5, .2), .7), beam((-3, -9, 1), (4, -8, 2), 2, (.2, .6, 1), .6), haze(0, 2, (.4, .5, .6), .06)]
    hows = {"asked at 2 places": dict(FULL, **ASK2), "asked at 1": dict(FULL, **ASK1), "listed": dict(FULL, **INLIST), "marched": dict(KIND=-1, MOST=64, FOLD=3)}
    for i, (name, layers) in enumerate(sets.items()):
        rec, rws = pack(layers, cam)
        tiles, lists, _ = tile_lists(layers, cam, w, h)
        files = [batch.keep(f"l{i}", rec), batch.keep(f"r{i}", rws), batch.keep(f"t{i}", tiles), batch.keep(f"i{i}", lists), sol]
        for k, defines in enumerate(hows.values()):
            batch.add(f"{i}.{k}", kernel(**defines), w, h, 1, files, cam, out=batch.dir / f"{i}.{k}.raw", far=16., steps=8000 if k == 3 else 1, background=(.02, .02, .03))
        todo.append((name, i))
    build_all()
    batch.run()
    print("| picture | " + " | ".join(list(hows)[:3]) + " |\n|---|---|---|---|")
    for name, i in todo:
        p = [255 * picture(batch.dir / f"{i}.{k}.raw", w, h) for k in range(4)]
        cell = lambda e: f"{np.sqrt((e**2).mean()):.2f} / {np.percentile(e, 99):.1f} / {e.max():.1f}"
        print(f"| {name} | " + " | ".join(cell(np.abs(q - p[3]).max(-1)) for q in p[:3]) + " |")
        png(batch.dir / f"{i}.png", np.concatenate([p[0], p[3], np.minimum(10 * np.abs(p[0] - p[3]), 255)], 1) / 255)


def small_steps(layers, eye, d, end, steps=300):
    """Light and what is let through along rays d (a unit of depth long along the view), flat things met where they lie."""
    n = len(d)
    length = np.linalg.norm(d, axis=1)
    cuts, flats = [], []
    for l in layers:
        o, v = (eye - l.c) @ l.A.T, d @ l.A.T
        if l.kind == BALL:
            a, b, c = (v * v).sum(1), (v * o).sum(1), (o * o).sum() - 1
            D = b * b - a * c
            root = np.sqrt(np.maximum(D, 0))
            for s in ((-b - root) / a, (-b + root) / a):
                cuts.append(np.where((D > 0) & (s > 0) & (s < end), s, np.inf)), flats.append(l)
        elif l.kind == PANE:
            s = -o[2] / v[:, 2]
            p = np.abs(o + s[:, None] * v)[:, :2]
            inside = (np.hypot(*p.T) < 1) if l.b else (p < 1).all(1)
            cuts.append(np.where(inside & (s > 0) & (s < end), s, np.inf)), flats.append(l)
    cuts = np.stack(cuts, 1) if cuts else np.zeros((n, 0))
    order = np.argsort(cuts, 1)
    light, T = np.zeros((n, 3)), np.ones((n, 3))
    dens = [l for l in layers if l.kind in DENSITIES]
    from_ = np.full(n, .02)
    for k in range(cuts.shape[1] + 1):
        to = np.minimum(np.take_along_axis(cuts, order[:, k:k + 1], 1)[:, 0], end) if k < cuts.shape[1] else end
        to = np.maximum(to, from_)
        ds = (to - from_) / steps
        if dens and (ds > 0).any():
            for i in range(steps):
                s = from_ + (i + .5) * ds
                rho, add = np.zeros((n, 3)), np.zeros((n, 3))
                for l in dens:
                    p = (eye + s[:, None] * d - l.c) @ l.A.T
                    if l.kind == SOFT:
                        q = np.maximum(1 - (p * p).sum(1), 0)**2
                    elif l.kind == HAZE:
                        q = np.exp(-p[:, 2])
                    elif l.kind == HALO:
                        r2 = (p * p).sum(1)
                        q = np.where(r2 < 1, 1 / (r2 + l.a**2) - 1 / (1 + l.a**2), 0)
                    else:
                        raise ValueError(l.kind)
                    q = (l.thick * q * length * ds)[:, None] * np.asarray(l.tint)
                    rho, add = rho + q, add + q * np.asarray(l.colour)
                t = np.exp(-rho)
                light += T * np.where(rho > 1e-12, (1 - t) * add / np.maximum(rho, 1e-12), 0)
                T *= t
        if k < cuts.shape[1]:
            met = np.isfinite(np.take_along_axis(cuts, order[:, k:k + 1], 1)[:, 0])
            for j, l in enumerate(flats):
                here = met & (order[:, k] == j)
                a = l.thick * np.asarray(l.tint)
                light[here] += T[here] * a * np.asarray(l.colour)
                T[here] *= 1 - a
        from_ = to
    return light, T


def among():
    """A haze over the whole view, a pane inside it, a glass ball half in a small cloud, a solid behind."""
    w, h = 480, 270
    cam = Camera((0, -9, 1.6), (0, 0, .9), fov=36)
    layers = [haze(0, 1.1, (.55, .62, .75), .11), soft((1.35, -.6, .75), (1.25, 1.0, .75), (1.1, 1.0, .95), .85),
              ball((.55, -.75, 1.0), .72, (.25, .75, .95), .3), pane((-1.5, -1.2, 1.0), (.75, .55, 0), (0, 0, .85), (.95, .45, .15), .45, tint=(.25, .8, 1.)),
              soft((-1.0, -.2, .5), (.9, .7, .5), (1.2, .55, .3), .7)]
    d = cam.rays(w, h).reshape(-1, 3)

    def scene(d):
        """A floor and a striped ball of matte colour behind it all."""
        t = np.where(d[:, 2] < -1e-6, -cam.eye[2] / np.minimum(d[:, 2], -1e-6), np.inf)
        p = cam.eye + np.where(np.isfinite(t), t, 0)[:, None] * d
        c = np.where(((np.floor(p[:, 0]) + np.floor(p[:, 1])) % 2 == 0)[:, None], (.42, .40, .36), (.20, .20, .22))
        o = cam.eye - np.array([-.2, 2.2, 1.0])
        a, b, q = (d * d).sum(1), d @ o, o @ o - 1
        D = b * b - a * q
        s = np.where(D > 0, (-b - np.sqrt(np.maximum(D, 0))) / a, np.inf)
        n = o + np.where(np.isfinite(s), s, 0)[:, None] * d
        lit = np.maximum(n @ DIRS[0], 0) * .8 + .15
        near = s < t
        far = np.where(near, s, t)
        c = np.where(near[:, None], lit[:, None] * np.where((np.floor(n[:, 2] * 5) % 2 == 0)[:, None], (.9, .3, .2), (.9, .85, .8)), c)
        return np.where(np.isfinite(far), far, 1e9), c

    batch = Batch("among")
    depth, colour = scene(d)
    back = (.02, .025, .05)
    far = 40.
    rec, rws = pack(layers, cam)
    tiles, lists, _ = tile_lists(layers, cam, w, h)
    files = [batch.keep("l", rec), batch.keep("r", rws), batch.keep("t", tiles), batch.keep("i", lists), batch.keep("s", solids(depth.reshape(h, w), colour.reshape(h, w, 3)))]
    hows = {"cut, asked at 2 places": dict(FULL, CH=3, **ASK2), "cut, asked at 1": dict(FULL, CH=3, **ASK1), "listed": dict(FULL, CH=3, **INLIST)}
    for k, defines in enumerate(hows.values()):
        batch.add(str(k), kernel(**defines), w, h, 1, files, cam, out=batch.dir / f"{k}.raw", far=far, background=back)
    build_all()
    batch.run()
    end = np.minimum(depth, far)
    # outlines by 16 places a pixel; the solid stays the pixel's own, as the kernel has it
    S, W, O = 0, 0, 0
    grid = [((i + .5) / 16, (int(f"{i:04b}"[::-1], 2) + .5) / 16) for i in range(16)]
    middle = small_steps(layers, cam.eye, d, end)
    edge = np.zeros(len(d), bool)
    flats = lambda dd: np.stack([np.isfinite(x) for x in flat_hits(layers, cam.eye, dd, end)], 1)
    at = [cam.rays(w, h, *g).reshape(-1, 3) for g in grid]
    hits = [flats(dd) for dd in at]
    edge = np.any([(x != hits[0]).any(1) for x in hits], 0)
    light, T = middle[0].copy(), middle[1].copy()
    many = [small_steps(layers, cam.eye, dd[edge], end[edge]) for dd in at]
    light[edge], T[edge] = np.mean([m[0] for m in many], 0), np.mean([m[1] for m in many], 0)
    solid = (depth < 1e8)[:, None]
    mean = T.mean(1, keepdims=True)
    S = light + np.where(solid, T * colour, 0)
    W = 1 - mean + np.where(solid, mean, 0)
    true = 255 * np.clip(encode(np.where(solid, 0, T * back) + W * look(S / np.maximum(W, 1e-9))), 0, 1).reshape(h, w, 3)
    print("| fold | RMS / 99% / 99.9% / worst, codes of 255 | off the outlines |\n|---|---|---|")
    for k, name in enumerate(hows):
        e = np.abs(255 * picture(batch.dir / f"{k}.raw", w, h) - true).max(-1)
        cell = lambda e: f"{np.sqrt((e**2).mean()):.2f} / {np.percentile(e, 99):.1f} / {np.percentile(e, 99.9):.1f} / {e.max():.1f}"
        print(f"| {name} | {cell(e)} | {cell(e.ravel()[~edge])} |")
        png(batch.dir / f"among.{k}.png", np.concatenate([255 * picture(batch.dir / f"{k}.raw", w, h), true, np.repeat(np.minimum(10 * e, 255)[..., None], 3, -1)], 1) / 255)


def outlines():
    """How much of each pixel an outline covers: the kernel's own answer against 256 rays a pixel, and what 4, 8 and 16 of them give."""
    w, h, fine = 160, 90, 16
    cam = Camera((0, -10, 0), (0, 0, 0), fov=20)
    px = 2 * 10 * cam.hy / h                                 # a pixel, in the plane through the middle
    turn = np.linalg.qr(np.random.default_rng(2).normal(size=(3, 3)))[0]
    A = 1 - 1e-6
    white = (1., 1., 1.)
    things = {"ball, 30 px": ball((.3 * px, 0, .2 * px), 30 * px, white, A), "ball, 3 px": ball((.3 * px, 0, .2 * px), 3 * px, white, A), "ball, 1 px": ball((.3 * px, 0, .2 * px), px, white, A),
              "ball, 0.5 px": ball((.3 * px, 0, .2 * px), .5 * px, white, A), "ellipsoid, turned": ball((0, 0, 0), np.array([36, 14, 8]) * px, white, A, axes=turn),
              "tube, its ends seen": tube((-25 * px, -.6, -12 * px), (22 * px, 1.0, 14 * px), 12 * px, white, A), "tube, 1.5 px thick": tube((-40 * px, 0, -21 * px), (43 * px, 0, 17 * px), .75 * px, white, A),
              "cone, its end seen": tube((-28 * px, .5, 14 * px), (20 * px, -.8, -9 * px), 16 * px, white, A, CONE), "pane, turned": pane((0, 0, 0), (24 * px, 1.2, 6 * px), (-4 * px, .9, 22 * px), white, A),
              "disc, turned": pane((0, 0, 0), (26 * px, 1.6, 5 * px), (-4 * px, .9, 24 * px), white, A, disc=True)}
    batch = Batch("outlines")
    spv = kernel(KIND=-1, MOST=4, DENSE=1, SLOTS=2, FOLD=2, RAW=1)
    for i, l in enumerate(things.values()):
        for size, k in (("one", 1), ("fine", fine)):
            W, H = w * k, h * k
            rec, rws = pack([l], cam)
            tiles, lists, _ = tile_lists([l], cam, W, H)
            files = [batch.keep(f"l{i}", rec), batch.keep(f"r{i}", rws), batch.keep(f"t{i}{size}", tiles), batch.keep(f"i{i}{size}", lists if len(lists) else np.zeros(1, "u4")),
                     batch.keep(f"s{size}", solids(np.full((H, W), 1e9), np.zeros((H, W, 3))))]
            batch.add(f"{i}.{size}", spv, W, H, 1, files, cam, out=batch.dir / f"{i}.{size}.raw", background=(1, 1, 1))
    build_all()
    batch.run()
    grids = {4: [(6, 2), (14, 6), (2, 10), (10, 14)], 8: [(2 * i + 1, 2 * int(f"{i:03b}"[::-1], 2) + 1) for i in range(8)], 16: [(i, int(f"{i:04b}"[::-1], 2)) for i in range(16)]}
    print("| outline | the layer's own | 4 samples | 8 | 16 | its area, share of the true one |\n|---|---|---|---|---|---|")
    for i, name in enumerate(things):
        one = np.fromfile(batch.dir / f"{i}.one.raw", "u4").reshape(h, w) / 1048575
        f = (np.fromfile(batch.dir / f"{i}.fine.raw", "u4").reshape(h * fine, w * fine) / 1048575).reshape(h, fine, w, fine)
        true = f.mean((1, 3))
        edge = (true > .002) & (true < .998)
        rms = lambda c: f"{np.sqrt(((c - true)[edge]**2).mean()):.3f}"
        some = [rms(np.mean([(f[:, y, :, x] > .5) for x, y in g], 0)) for g in grids.values()]
        print(f"| {name} | {rms(one)} | " + " | ".join(some) + f" | {one.sum() / true.sum():.3f} |")


def flat_hits(layers, eye, d, end):
    for l in layers:
        o, v = (eye - l.c) @ l.A.T, d @ l.A.T
        if l.kind == BALL:
            a, b, c = (v * v).sum(1), (v * o).sum(1), (o * o).sum() - 1
            yield np.where(b * b - a * c > 0, 1, np.inf)
        elif l.kind == PANE:
            s = -o[2] / v[:, 2]
            p = np.abs(o + s[:, None] * v)[:, :2]
            yield np.where(((np.hypot(*p.T) < 1) if l.b else (p < 1).all(1)) & (s > 0) & (s < end), 1, np.inf)


if __name__ == "__main__":
    globals()[sys.argv[1]](*sys.argv[2:])
