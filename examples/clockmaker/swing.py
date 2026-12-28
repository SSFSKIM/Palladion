"""The clockmaker's room with its lamp hung from a beam and swinging, its flame burning up: 6 s in which nothing moves but the light and what it moves. Each frame's light
is worked out exactly (share.cpp) and laid on the drawings; the engine draws the frame.

    python3 swing.py PARTS OUT FIRST END      the frames FIRST to END - 1 as OUT/0000.png and so on, or those of a list, 0,40,80"""
import ctypes as C
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from light import KIND, Lamp, Pic, decoded, encoded, picture, save  # noqa: E402

START, HOOK, LONG = 1.5, np.array((-.55, 2.7, 3.3)), 1.1  # the film's second at the clip's first


def angle(t):
    return .5 * math.exp(-t / 9) * math.cos(2 * math.pi * t / 2.4)


def flame(t):
    a = angle(t)
    return HOOK + LONG * np.array((math.sin(a), -math.cos(a), 0))


def strength(t):
    up = lambda a, b: (lambda x: x * x * (3 - 2 * x))(min(max((t - a) / (b - a), 0), 1))
    flicker = 1 + .06 * math.sin(9.3 * t) + .04 * math.sin(23 * t + 1)
    return (.03 + .97 * up(.5, 1.5) + 2.2 * up(4.2, 5.2)) * flicker


def small(a, by):
    h, w = a.shape[0] // by * by, a.shape[1] // by * by
    return a[:h, :w].reshape(h // by, by, w // by, by, *a.shape[2:]).mean((1, 3))


def larger(a, h, w):
    y, x = (np.arange(h) + .5) / h * a.shape[0] - .5, (np.arange(w) + .5) / w * a.shape[1] - .5
    y, x = np.clip(y, 0, a.shape[0] - 1.001), np.clip(x, 0, a.shape[1] - 1.001)
    i, j = y.astype(int), x.astype(int)
    f, g = (y - i)[:, None].astype(np.float32), (x - j)[None].astype(np.float32)
    r = a[i] * (1 - f) + a[i + 1] * f
    return r[:, j] * (1 - g) + r[:, j + 1] * g


def main():
    parts, out = Path(sys.argv[1]), Path(sys.argv[2])
    frames = [int(x) for x in sys.argv[3].split(",")] if len(sys.argv) < 5 else range(int(sys.argv[3]), int(sys.argv[4]))
    out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp())
    subprocess.run(["c++", "-O3", "-std=c++20", "-ffast-math", "-march=native", "-shared", "-fPIC", str(HERE / "share.cpp"), "-o", str(work / "share.so"), "-lpthread"], check=True)
    lib = C.CDLL(str(work / "share.so"))
    ptr = lambda a: a.ctypes.data_as(C.c_void_p)
    said = json.loads((parts / "parts.json").read_text())
    names = list(said)
    layers, pics, held = {}, [], []

    def add(kind, p, box, cover):
        cover = np.ascontiguousarray(cover.astype(np.float32))
        held.append(cover)
        pics.append(Pic(KIND[kind], cover.shape[1], cover.shape[0], 0, *p, *box, cover.ctypes.data_as(C.POINTER(C.c_float))))

    for n in names:
        k, w = (picture(parts / f"{n}.{s}.png") for s in "kw")
        if n in ("floor", "ceiling", "left", "right", "back"):  # they lie out of focus or far: a cell for two
            k, w = (encoded(small(decoded(x), 2 if n != "floor" else 1)) for x in (k, w))
        a = np.clip(1 - (w - k).mean(2), 0, 1).astype(np.float32)
        a[a < 2 / 255], a[a > 253 / 255] = 0, 1
        h, wide = a.shape
        kind, *p = said[n]["plane"]
        p = (p + [0, 0, 0])[:3]
        l, r, b, top = said[n]["box"]
        add(kind, p, (l, r, b, top), a)
        u, v = np.meshgrid((l + (np.arange(wide) + .5) / wide * (r - l)).astype(np.float32), (top - (np.arange(h) + .5) / h * (top - b)).astype(np.float32))
        place = np.stack({"floor": (u, 0 * u + p[0], v), "side": (0 * u + p[0], v, u), "card": (p[0] + u, p[1] + v, 0 * u + p[2])}[kind], 2)
        body = n in ("cat", "cup", "case", "front", "pendulum", "shelf low", "shelf high")
        normal = np.broadcast_to(np.array({"floor": (0, 1 if p[0] < 1.5 else -1, 0), "side": (1 if p[0] < 0 else -1, 0, 0), "card": (0, 0, -1)}[kind], np.float32), place.shape)
        if body or n == "bench front":
            ring = np.ascontiguousarray(np.pad(a, 1))
            d = np.empty(ring.shape, np.float32)
            lib.inside(ptr(ring), wide + 2, h + 2, ptr(d))
            d = d[1:-1, 1:-1]
            R = max(np.percentile(d[a > .5], 99), 2) if body else .06 * wide / (r - l)
            slope = (.92 if body else .99) * np.clip(1 - d / R, 0, 1)
            gy, gx = np.gradient(d)
            long = np.maximum(np.hypot(gx, gy), 1e-6)
            normal = np.stack((-gx / long * slope, gy / long * slope, -np.sqrt(1 - slope ** 2)), 2).astype(np.float32)
        layers[n] = dict(colour=decoded(np.clip(k / np.maximum(a, 1 / 255)[..., None], 0, 1)).astype(np.float32), alpha=(a * 255 + .5).astype(np.uint8), place=place, normal=normal, body=body)
    y, x = np.mgrid[0:256, 0:256] / 255 * 2 - 1
    add("floor", (0, 0, 0), (0, 1, 0, 1), .8 * np.clip(2 * (1 - np.hypot(x, y)), 0, 1))
    belly = len(pics) - 1
    mk, mw = (picture(parts / f"moth.{s}.png") for s in "kw")
    add("card", (0, 0, 0), (-.06, .06, -.04, .04), np.clip(1 - (mw - mk).mean(2), 0, 1))
    moth = len(pics) - 1
    warm, blue = np.array((1.0, .52, .20), np.float32), np.array((.10, .25, 1.0), np.float32)
    rest = np.array((.020, .032, .085), np.float32)
    array = (Pic * len(pics))(*pics)

    def share(i, lamp):
        a = layers[names[i]]["alpha"]
        h, w = a.shape[0] // 2, a.shape[1] // 2
        whole, apart = np.empty((h, w), np.float32), np.empty((h, w), np.float32)
        lib.shares(array, len(pics), i, C.byref(lamp), w, h, ptr(whole), ptr(apart), 1)
        return larger(whole, *a.shape)

    def face(L, at):
        if at.far:
            way = np.array((at.x, at.y, at.z), np.float32)
            return L["normal"] @ (way / np.linalg.norm(way)), 1.0
        to = np.array((at.x, at.y, at.z), np.float32) - L["place"]
        d2 = (to ** 2).sum(2)
        return (L["normal"] * to).sum(2) / np.sqrt(d2), 1 / d2

    # What stands still: the fill, and the moon with its rim on the cat.
    array[moth].alpha, array[belly].alpha = None, None
    for i, n in enumerate(names):
        L = layers[n]
        to_moon = Lamp(1, 96, -.5, 1.0, 1.25, .006, 0, 0, 0)
        got = (np.maximum(face(L, to_moon)[0], 0) * 1.6 * share(i, to_moon))[..., None] * blue
        L["still"], L["coat"] = rest + got, .09 * got
        if n == "cat":
            rim = (np.maximum(face(L, Lamp(1, 1, -.35, 1.0, 1.5, 0, 0, 0, 0))[0], 0) * 5.6)[..., None] * np.array((.25, .5, 1.0), np.float32)
            L["still"], L["coat"] = L["still"] + rim, L["coat"] + .12 * rim
        if n == "bench front":
            L["still"] = L["still"] + .04 * warm
    array[moth].alpha, array[belly].alpha = (held[i].ctypes.data_as(C.POINTER(C.c_float)) for i in (moth, belly))
    drawing = []
    for k in frames:
        begun = time.time()
        t = (k + .25) / 24  # the middle of the shutter
        at, s, way = flame(t), 3 * strength(t), flame(t + 1 / 96) - flame(t - 1 / 96)
        film = START + t
        turn = 2.6 * film + .8 * math.sin(1.7 * film)
        array[moth].a, array[moth].b, array[moth].c = at[0] + .3 * math.cos(turn), at[1] + .16 + .1 * math.sin(1.3 * turn), at[2] + .2 * math.sin(turn)
        beat = .35 + .65 * abs(math.sin(26 * film))
        array[moth].l, array[moth].r = -.06 * beat, .06 * beat
        array[belly].a, array[belly].l, array[belly].r, array[belly].bot, array[belly].top = at[1] - .21, at[0] - .11, at[0] + .11, at[2] - .11, at[2] + .11
        d = work / f"{k:04d}"
        d.mkdir()
        told = {"halo": {}, "swing": t}
        for i, n in enumerate(names):
            L = layers[n]
            lamp = Lamp(0, 64, *at, .045, *way)
            f, fall = face(L, lamp)
            x_ = s * fall * np.maximum(.35 + .65 * f if L["body"] else f, 0)
            much = x_ / (1 + x_)
            if n != "bench front":
                much = much * share(i, lamp)
            if n in ("back", "left", "window"):
                f, fall = face(L, Lamp(0, 1, at[0] - .55, 1.35, 5.9, 0, 0, 0, 0))
                g = .3 * s * fall * np.maximum(f, 0)
                much = much + g / (1 + g)
            shown = L["colour"] * (L["still"] + much[..., None] * warm) + L["coat"]
            peak = max(1.0, float(np.percentile(shown[::3, ::3], 99.95)))
            px = np.clip(encoded(np.clip(shown / peak, 0, 1)) * 255 + np.random.default_rng(k).random((*shown.shape[:2], 1), np.float32), 0, 255).astype(np.uint8)
            file = n.replace(" ", "-") + ".png"
            save(d / file, np.dstack((px, L["alpha"])))
            told[n] = dict(file=file, brightness=peak, **said[n])
        told["strength"] = s / 3
        (d / "lit.json").write_text(json.dumps(told))
        worked = time.time() - begun

        def draw(k=k, d=d):
            subprocess.run([sys.executable, str(HERE / "day.py"), "--lit", str(d), "--at", str(round(START + (k + .1) / 24, 4)), "--shutter-angle", "180", "--size", "1920x1080", "--out", str(d / "o")],
                           stdout=(d / "log").open("w"), stderr=subprocess.STDOUT)
            if not list((d / "o").glob("*.frame.png")):
                return print((d / "log").read_text()[-1500:], flush=True)
            shutil.move(next((d / "o").glob("*.frame.png")), out / f"{k:04d}.png")
            shutil.rmtree(d)
        import threading
        while sum(x.is_alive() for x in drawing) >= int(os.environ.get("AT_ONCE", "3")):
            time.sleep(.2)
        drawing.append(threading.Thread(target=draw))
        drawing[-1].start()
        print(f"frame {k}: light in {worked:.1f} s", flush=True)
    for x in drawing:
        x.join()
    shutil.rmtree(work)


main()
