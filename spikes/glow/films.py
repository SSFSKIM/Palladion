"""The study's scenes as films of the engine, a moment each.

    films.py SCENE TIME [--dark] [--frames N] [the runner's flags]

--frames N, so many of 30 a second from TIME: of the neon sign, whose car drives on, the car and the sign as one group that moves and all
else at rest; and of the screen, whose picture runs on, all else at rest.
--stir: what shines drifts by 3 cm a second, and the camera by 10, so that nothing of a frame can be taken from the one before: for times.
--dark: every paint a twentieth as light and the exposure twenty times as long. Then what the scene sends on of the light is below
1 % of what the glow sends it, and `--light all`, which follows every way to its end, is the exact form of the first arrival alone.
Without it the scene has a measured fill as well. The fire is left out: it is a density and no surface.
"""
import math
import os
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE)]
import palladion  # noqa: E402
from palladion import Mobject, Scene, Wait  # noqa: E402
from palladion.core import Camera, Group, Light, Surface  # noqa: E402
from palladion.core.nodes import ImagePaint, PaintUse, SurfaceMap  # noqa: E402
from palladion.expr import floor, time  # noqa: E402
import scenes  # noqa: E402

LEVELS = 40


def turned(r):
    """A rotation as x, y, z, w."""
    w = math.sqrt(max(0, 1 + r[0, 0] + r[1, 1] + r[2, 2])) / 2
    x = math.copysign(math.sqrt(max(0, 1 + r[0, 0] - r[1, 1] - r[2, 2])) / 2, r[2, 1] - r[1, 2])
    y = math.copysign(math.sqrt(max(0, 1 - r[0, 0] + r[1, 1] - r[2, 2])) / 2, r[0, 2] - r[2, 0])
    z = math.copysign(math.sqrt(max(0, 1 - r[0, 0] - r[1, 1] + r[2, 2])) / 2, r[1, 0] - r[0, 1])
    return x, y, z, w


def eye(look, exposure):
    at, right, up, ahead = np.float64(look).reshape(4, 3)
    c = Camera(key="camera")
    c.vertical_fov = 2 * math.atan(np.linalg.norm(up))
    c.translation = tuple(at)
    c.rotation = turned(np.stack([right / np.linalg.norm(right), up / np.linalg.norm(up), -ahead], 1))
    c.near, c.far = .05, 60
    c.exposure = -math.log2(exposure)
    return c


def resting(s, t, dark): return surfaces(s.rest(t) if s.rest.__code__.co_argcount > 1 else s.rest(), dark)


def surfaces(mesh, dark):
    v, n, tr, m = mesh
    out = []
    kinds, of = np.unique(m, axis=0, return_inverse=True)
    for k, (r, g, b, rough, metal) in enumerate(kinds):
        q = tr[of.reshape(-1) == k]
        used, q = np.unique(q, return_inverse=True)
        a = n[used] / np.maximum(np.linalg.norm(n[used], axis=1, keepdims=True), 1e-9)
        a[np.linalg.norm(a, axis=1) < .5] = (0, 0, 1)
        x = Surface(positions=v[used], indices=q.reshape(-1, 3), normals=a, double_sided=True, key=f"rest{k}")
        x.base_color = tuple(float(c) * (.05 if dark else 1) for c in (r, g, b))
        x.roughness, x.metalness, x.specular = 1.0, 0.0, 0.0
        out.append(x)
    return out


def shining(s, t, frames=1):
    f, light = s.body(t)
    f = np.float64(f).reshape(-1, 3, 3)
    # Nothing is left of a triangle without an area.
    keep = np.linalg.norm(np.cross(f[:, 1] - f[:, 0], f[:, 2] - f[:, 0]), axis=1) > 1e-12
    f, light = f[keep], np.float64(light)[keep]
    out = []
    if s.name == "screen":  # its film as an image on it, which is what an author has
        at, x, u, z = s.place(t)
        w, h = 640, 360
        a, b = np.meshgrid((np.arange(w) + .5) / w, 1 - (np.arange(h) + .5) / h)
        c = np.concatenate([s.film(a.ravel(), b.ravel(), t + k / 30).reshape(h, w, 3) for k in range(frames)])
        most = c.max()
        e = c / most
        e = np.where(e > .0031308, 1.055 * np.maximum(e, 1e-9) ** (1 / 2.4) - .055, 12.92 * e)
        paint = ImagePaint(np.dstack([np.uint8(np.round(e * 255)), np.full((h * frames, w), 255, np.uint8)]), key="film")
        if frames > 1:  # one below another, and the strip runs up by one a frame
            paint.translation = (0, floor(time() * 30 + .5) / frames, 0)
        uv = np.stack([.5 - (f - at) @ u / s.w, 1 - (.5 - (f - at) @ z / s.h) / frames], -1)
        q = Surface(None, paint, positions=f.reshape(-1, 3), indices=np.arange(len(f) * 3).reshape(-1, 3), uvs=uv.reshape(-1, 2), key="screen")
        q.maps = (SurfaceMap("emission", PaintUse(paint)),)
        q.emission = (most,) * 3
        out.append(q)
    else:
        # Colours of a triangle each, dealt to so many paints: by how hot they are, or, where they are few, each its own.
        c, of = np.unique(np.round(light, 3), axis=0, return_inverse=True)
        of = of.reshape(-1)
        if len(c) > LEVELS:
            order = np.argsort(light.sum(1))
            of = np.empty(len(light), int)
            of[order] = np.arange(len(light)) * LEVELS // len(light)
        for k in range(of.max() + 1):
            p = f[of == k]
            if len(p):
                q = Surface(positions=p.reshape(-1, 3), indices=np.arange(len(p) * 3).reshape(-1, 3), key=f"glow{k}")
                q.emission = tuple(light[of == k].mean(0))
                out.append(q)
    for q in out:
        q.base_color, q.roughness, q.specular = (0, 0, 0), 1.0, 0.0
        q.lights_others = float(os.environ.get("GLOW_THROWS", 1))
    return out


def driving(s, t, frames, dark):
    """The car, the sign on it and what rests, as an author has them: what moves is a group's place."""
    (v, n, tr, m), later = s.rest(t), s.rest(t + 1)[0]
    goes = np.linalg.norm(later - v, axis=1) > 1e-3
    out, car = [], []
    for name, on, to in (("rest", ~goes, out), ("car", goes, car)):
        mine = (v, n, tr[on[tr[:, 0]]], m[on[tr[:, 0]]])
        for x in surfaces(mine, dark):
            x.key = f"{name}.{x.key}"
            to.append(x)
    group = Group(*car, *shining(s, t), key="car")
    group.translation = ((s.x(t + 1) - s.x(t)) * time(), 0, 0)
    return [*out, group]


def film(name, t, dark, frames=1, stir=False):
    s = scenes.SCENES[name]()
    scene = Scene(fps=30, background="#000000", default_lights=False)
    nodes = [*(driving(s, t, frames, dark) if frames > 1 and s.name == "neon" else [*resting(s, t, dark), *shining(s, t, frames)]), eye(s.look(t, 1920, 1080), s.exposure * (20 if dark else 1))]
    if stir:
        glow, at = Group(*[n for n in nodes if n.key.startswith("glow") or n.key == "screen"], key="stirred"), nodes[-1].translation
        nodes = [n for n in nodes[:-1] if not (n.key.startswith("glow") or n.key == "screen")] + [glow, nodes[-1]]
        glow.translation, nodes[-1].translation = (.03 * time(), 0, 0), (at[0] + .1 * time(), at[1], at[2])
    if not dark:
        nodes.append(Light(kind="fill", key="fill"))
        if getattr(s, "sky", 0):
            nodes.append(Light(kind="environment", key="sky", color=(1, 1, 1), illuminance=math.pi * s.sky))
    scene.add(*(Mobject(n) for n in nodes))
    scene.timeline = Wait(frames / 30, key="moment")
    return scene


if __name__ == "__main__":
    dark = "--dark" in sys.argv
    name, t = sys.argv[1], float(sys.argv[2])
    rest, frames = [a for a in sys.argv[3:] if a != "--dark"], 1
    if "--frames" in rest:
        k = rest.index("--frames")
        frames = int(rest[k + 1])
        del rest[k:k + 2]
    stir = "--stir" in rest
    sys.argv = [sys.argv[0], *(a for a in rest if a != "--stir")]
    palladion.run(film(name, t, dark, frames, stir))
