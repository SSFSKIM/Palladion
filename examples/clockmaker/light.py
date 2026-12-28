"""One lamp and a moon in the clockmaker's room, worked out exactly on its plain drawings (day.py): each becomes a picture of itself in
that light, which the engine then lays into the world as it lays any drawing.

    python3 light.py PARTS OUT [--facing cos|wrap|round] [--lamp 1.7] [--moon 1.0] [--rest 1.0] [--apart] [--no-shadows] [--at T]
"""
import argparse
import ctypes as C
import json
import math
import subprocess
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
KIND = {"floor": 0, "side": 1, "card": 2}


class Pic(C.Structure):
    _fields_ = [("kind", C.c_int32), ("w", C.c_int32), ("h", C.c_int32), ("pad", C.c_int32), *((n, C.c_double) for n in ("a", "b", "c", "l", "r", "bot", "top")),
                ("alpha", C.POINTER(C.c_float))]


class Lamp(C.Structure):
    _fields_ = [("far", C.c_int32), ("samples", C.c_int32), *((n, C.c_double) for n in ("x", "y", "z", "radius", "mx", "my", "mz"))]


def picture(path):
    size = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "stream=width,height", "-of", "csv=p=0", str(path)], check=True, capture_output=True, text=True).stdout
    w, h = map(int, size.strip().strip(",").split(","))
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], check=True, capture_output=True).stdout
    return np.frombuffer(raw, np.uint8).reshape(h, w, 3).astype(np.float32) / 255


def save(path, rgba):
    h, w, _ = rgba.shape
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", f"{w}x{h}", "-i", "-", "-frames:v", "1", str(path)], input=rgba.tobytes(), check=True)


def decoded(c):
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def encoded(c):
    return np.where(c <= .0031308, c * 12.92, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - .055)


def hexa(s):
    return decoded(np.array([int(s[i:i + 2], 16) for i in (1, 3, 5)]) / 255)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("parts"), ap.add_argument("out")
    ap.add_argument("--facing", default="wrap"), ap.add_argument("--lamp", type=float, default=3.0), ap.add_argument("--moon", type=float, default=1.6)
    ap.add_argument("--rest", type=float, default=1.0), ap.add_argument("--apart", action="store_true"), ap.add_argument("--no-shadows", action="store_true")
    ap.add_argument("--at", type=float, default=4), ap.add_argument("--radius", type=float, default=.03), ap.add_argument("--samples", type=int, default=128)
    ap.add_argument("--halo", action="store_true"), ap.add_argument("--day", action="store_true")
    ap.add_argument("--directed", action="store_true"), ap.add_argument("--parts-of-lamp", type=int, default=1)
    ap.add_argument("--flame", type=float, default=0)  # above 0: light adds up as light, and this is how strong the lamp is at its brightest (C2's law)
    o = ap.parse_args()
    lib = Path(o.out) / "share.so"
    lib.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(["c++", "-O3", "-std=c++20", "-ffast-math", "-march=native", "-shared", "-fPIC", str(HERE / "share.cpp"), "-o", str(lib), "-lpthread"], check=True)
    lib = C.CDLL(str(lib))
    said = json.loads((Path(o.parts) / "parts.json").read_text())
    t = o.at
    turn = 2.6 * t + .8 * math.sin(1.7 * t)
    lamp_at = np.array((-.95, 1.24, 3.3))
    said["moth"] = dict(plane=["card", lamp_at[0] + .3 * math.cos(turn), lamp_at[1] + .16 + .1 * math.sin(1.3 * turn), lamp_at[2] + .2 * math.sin(turn)], box=[-.06, .06, -.04, .04])
    names, pics, colours, alphas = list(said), [], [], []
    for n in names:
        k, w = (picture(Path(o.parts) / f"{n}.{s}.png") for s in "kw")
        a = np.clip(1 - (w - k).mean(2), 0, 1).astype(np.float32)
        a[a < 2 / 255] = 0
        a[a > 253 / 255] = 1
        colours.append(decoded(np.clip(k / np.maximum(a, 1 / 255)[..., None], 0, 1)))
        a = np.ascontiguousarray(a)
        alphas.append(a)
        kind, *p = said[n]["plane"]
        p = (p + [0, 0, 0])[:3]
        l, r, b, top = said[n]["box"]
        pics.append(Pic(KIND[kind], a.shape[1], a.shape[0], 0, *p, l, r, b, top, a.ctypes.data_as(C.POINTER(C.c_float))))
    # What stands for a round thing that is drawn as a card: a lamp's belly, seen from its flame. Rays meet it, the camera doesn't.
    if o.directed:
        n = 256
        y, x = np.mgrid[0:n, 0:n] / (n - 1) * 2 - 1
        disc = np.ascontiguousarray(.7 * np.clip(2.5 * (1 - np.hypot(x, y)), 0, 1).astype(np.float32))
        alphas.append(disc)
        pics.append(Pic(0, n, n, 0, 1.02, 0, 0, lamp_at[0] - .1, lamp_at[0] + .1, lamp_at[2] - .1, lamp_at[2] + .1, disc.ctypes.data_as(C.POINTER(C.c_float))))
    array = (Pic * len(pics))(*pics)
    if o.directed:
        o.radius = max(o.radius, .045)
    near, to_moon = Lamp(0, o.samples, *lamp_at, o.radius), Lamp(1, o.samples, -.5, 1.0, 1.25, .006)
    warm, cool = np.array((1.0, .52, .20)), np.array((.24, .36, .82))
    lamps = [dict(name="lamp", at=near, colour=warm, strength=o.lamp), dict(name="moon", at=to_moon, colour=cool, strength=o.moon)]
    if o.directed:
        blue = np.array((.10, .25, 1.0))
        lamps = [dict(name="lamp", at=near, colour=warm, strength=o.lamp, exclude=["cat"]),
                 dict(name="lamp", at=near, colour=warm, strength=o.lamp, only=["cat", "bench front"], shadows=False),
                 dict(name="bounce", at=Lamp(1, 1, .3, .2, -1, 0), colour=warm, strength=.025 * o.lamp ** .5, only=["bench front"], shadows=False),
                 dict(name="glow", at=Lamp(0, 1, -1.5, 1.35, 5.9, 0), colour=warm, strength=.3 * o.lamp, only=["back", "left", "window"], shadows=False),
                 dict(name="moon", at=to_moon, colour=blue, strength=o.moon, sheen=.09),
                 dict(name="rim", at=Lamp(1, 1, -.35, 1.0, 1.5, 0), colour=np.array((.25, .5, 1.0)), strength=o.moon * 3.5, only=["cat"], shadows=False, sheen=.12)]
    rest = np.array((.020, .032, .085)) * o.rest
    out = {}
    for i, n in enumerate(names):
        if n == "moth":
            continue
        s, a = said[n], alphas[i]
        h, w = a.shape
        l, r, b, top = s["box"]
        u, v = np.meshgrid((l + (np.arange(w) + .5) / w * (r - l)).astype(np.float32), (top - (np.arange(h) + .5) / h * (top - b)).astype(np.float32))
        kind, *p = s["plane"]
        place = {"floor": lambda: (u, 0 * u + p[0], v), "side": lambda: (0 * u + p[0], v, u), "card": lambda: (p[0] + u, p[1] + v, 0 * u + p[2])}[kind]()
        place = np.stack(place, 2)
        normal = {"floor": (0, 1 if p[0] < 1.5 else -1, 0), "side": (1 if p[0] < 0 else -1, 0, 0), "card": (0, 0, -1)}[kind]
        body = kind == "card" and n not in ("back", "window", "bench front", "post")
        normal = np.broadcast_to(np.array(normal, np.float32), place.shape)
        form = o.facing == "round" or o.directed and n in ("cat", "cup", "case", "front", "pendulum", "shelf low", "shelf high", "bench front")
        if form and kind == "card" and n != "back":
            wide = np.ascontiguousarray(np.pad(a, 1))
            d = np.empty((h + 2, w + 2), np.float32)
            lib.inside(wide.ctypes.data_as(C.c_void_p), w + 2, h + 2, d.ctypes.data_as(C.c_void_p))
            d = d[1:-1, 1:-1]
            R = max(np.percentile(d[a > .5], 99), 2) if body else .06 * w / (r - l)  # a body is swelled whole, a board has its edges rounded
            slope = (.92 if body else .99) * np.clip(1 - d / R, 0, 1)
            gy, gx = np.gradient(d)
            long = np.maximum(np.hypot(gx, gy), 1e-6)
            normal = np.stack((-gx / long * slope, gy / long * slope, -np.sqrt(1 - slope ** 2)), 2).astype(np.float32)
        light, coat = np.broadcast_to(rest, place.shape).astype(np.float32), np.zeros(place.shape, np.float32)
        for lamp in lamps:
            if n in lamp.get("exclude", ()) or n not in lamp.get("only", (n,)):
                continue
            at, whole = lamp["at"], np.ones((h, w), np.float32)
            if lamp.get("shadows", True) and not o.no_shadows:
                kept = Path(o.parts) / f"share {n} {lamp['name']} {at.radius}{' directed' if o.directed else ''}{f' {o.parts_of_lamp}' if o.parts_of_lamp > 1 else ''}.npy"
                if kept.exists():
                    both = np.load(kept)
                else:
                    both = np.ones((2, h, w), np.float32)
                    lib.shares(array, len(pics), i, C.byref(at), w, h, both[0].ctypes.data_as(C.c_void_p), both[1].ctypes.data_as(C.c_void_p), o.parts_of_lamp)
                    np.save(kept, both)
                whole = both[1 if o.apart else 0]
            if at.far:
                way = np.array((at.x, at.y, at.z), np.float32) / np.linalg.norm((at.x, at.y, at.z))
                cos, fall = normal @ way, 1.0
            else:
                to = np.array((at.x, at.y, at.z), np.float32) - place
                d2 = (to ** 2).sum(2)
                cos, fall = (normal * to).sum(2) / np.sqrt(d2), 1 / d2
            face = np.maximum(cos, 0) if not body or o.facing == "cos" or at.far and not o.flame else np.maximum(.35 + .65 * cos, 0) if form else .5 + .5 * cos
            x = lamp["strength"] * face * fall  # near: the square of the distance at which it is half as strong
            held = x if at.far else x / (1 + x)
            if o.flame and not at.far:
                held = o.flame * face / (1 + 1 / (lamp["strength"] * fall))
            arrives = (lamp["colour"] * (held * whole)[..., None]).astype(np.float32)
            light += arrives
            coat += lamp.get("sheen", 0) * arrives
        if o.day:
            light = np.ones_like(light)
        shown = colours[i] * light + coat
        peak = max(1.0, float(np.percentile(shown[a > .5], 99.95)))
        px = np.clip(encoded(np.clip(shown / peak, 0, 1)) * 255 + np.random.default_rng(1).random((h, w, 1), np.float32), 0, 255).astype(np.uint8)
        file = n.replace(" ", "-") + ".png"
        save(Path(o.out) / file, np.dstack((px, (a * 255 + .5).astype(np.uint8))))
        out[n] = dict(file=file, brightness=peak, **s)
        print(n, a.shape, f"peak {peak:.2f} mean light {light.mean((0, 1)).round(3)}", flush=True)
    if o.halo:
        out["halo"] = {"strength": o.flame or 1}
    (Path(o.out) / "lit.json").write_text(json.dumps(out))


if __name__ == "__main__":
    main()
