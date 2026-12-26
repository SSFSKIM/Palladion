"""A coat by hand: hairs on what the camera sees of a mesh, their way and colour read from the redrawn picture."""
import os
from pathlib import Path

import numpy as np

from glbs import normals_of, thing

HERE = Path(__file__).parent


def strand(points=7, sides=3, bend=.55, thin=.018):
    """A hair along z from 0 to 1 that bends towards x, thick below and pointed above: points, triangles."""
    t = np.linspace(0, 1, points)
    line = np.stack([bend * t ** 2, 0 * t, t * (1 - .18 * bend * t)], 1)
    r = thin * np.maximum(1 - t ** 1.6, .06)
    a = np.arange(sides) * 2 * np.pi / sides
    ring = line[:, None] + r[:, None, None] * np.stack([np.cos(a), np.sin(a), 0 * a], -1)[None]
    F = []
    for k in range(points - 1):
        for j in range(sides):
            i, n = (j + 1) % sides, sides
            F += [(k * n + j, k * n + i, k * n + n + i), (k * n + j, k * n + n + i, k * n + n + j)]
    return ring.reshape(-1, 3), np.array(F)


def ways(luma, sigma=3.0):
    """Which way lines run at each pixel of a picture, as an angle without a sign, and how surely: its structure tensor."""
    from scipy.ndimage import gaussian_filter as g
    gx, gy = g(luma, 1.0, order=(0, 1)), g(luma, 1.0, order=(1, 0))
    xx, yy, xy = g(gx * gx, sigma), g(gy * gy, sigma), g(gx * gy, sigma)
    angle = .5 * np.arctan2(2 * xy, xx - yy) + np.pi / 2
    sure = np.hypot(xx - yy, 2 * xy) / (xx + yy + 1e-9)
    return angle, sure


def picked(picture, uv):
    h, w = picture.shape[:2]
    x, y = np.clip((uv[:, 0] * w).astype(int), 0, w - 1), np.clip(((1 - uv[:, 1]) * h).astype(int), 0, h - 1)
    return picture[y, x]


def hairs(points, faces, count, eye, right, over, ahead, wide, name, nose, short, long, seed=1):
    """Table of hairs: place, turn, size, colour, normal. `nose`: the place that hair runs away from; `short`, `long`: lengths near it and far."""
    rng = np.random.default_rng(seed)
    n = normals_of(points, faces)
    a, b, c = (points[faces[:, k]] for k in range(3))
    mid = (a + b + c) / 3

    def spot(p):
        d = p - eye
        z = d @ ahead
        return np.stack([d @ right, d @ over], -1) / (z * wide)[:, None] * [1, 16 / 9] + .5

    fn = np.cross(b - a, c - a)
    area = np.linalg.norm(fn, axis=1)
    fn /= np.maximum(area, 1e-20)[:, None]
    s = spot(mid)
    seen = (np.abs(s - .5).max(1) < .56) & ((fn * (eye - mid)).sum(1) / np.linalg.norm(eye - mid, axis=1) > -.45)
    share = np.where(seen, area, 0)
    f = rng.choice(len(faces), count, p=share / share.sum())
    u, v = rng.random(count), rng.random(count)
    over_ = u + v > 1
    u[over_], v[over_] = 1 - u[over_], 1 - v[over_]
    w = np.stack([1 - u - v, u, v], 1)
    place = (w[:, :, None] * points[faces[f]]).sum(1)
    normal = (w[:, :, None] * n[faces[f]]).sum(1)
    normal /= np.linalg.norm(normal, axis=1, keepdims=True)
    uv = spot(place)
    from PIL import Image
    colour = np.asarray(Image.open(HERE / f"apart/{name}-filled{os.environ.get("TAG", "")}.png").convert("RGB")) / 255.
    luma = np.asarray(Image.open(HERE / f"apart/{name}-redrawn-even-1_00001_.png").convert("L")) / 255.
    angle, sure = ways(luma)
    q, k = picked(angle, uv), picked(sure, uv)
    line = np.cos(q)[:, None] * right - np.sin(q)[:, None] * over  # picture's y goes down
    away = place - nose
    away -= (away * normal).sum(1, keepdims=True) * normal
    far = np.linalg.norm(away, axis=1)
    away /= np.maximum(far, 1e-9)[:, None]
    line *= np.sign((line * away).sum(1, keepdims=True) + 1e-9)
    comb = away * .55 + line * k[:, None] + .28 * rng.normal(size=(count, 3))
    comb -= (comb * normal).sum(1, keepdims=True) * normal
    comb /= np.maximum(np.linalg.norm(comb, axis=1), 1e-9)[:, None]
    lift = rng.uniform(.25, .75, (count, 1))
    z = normal * lift + comb * (1 - .4 * lift)
    z /= np.linalg.norm(z, axis=1, keepdims=True)
    x = comb - normal * .6
    x -= (x * z).sum(1, keepdims=True) * z
    x /= np.linalg.norm(x, axis=1, keepdims=True)
    y = np.cross(z, x)
    R = np.stack([x, y, z], -1)
    w4 = .5 * np.sqrt(np.maximum(1 + R[:, 0, 0] + R[:, 1, 1] + R[:, 2, 2], 1e-8))
    turn = np.stack([(R[:, 2, 1] - R[:, 1, 2]) / (4 * w4), (R[:, 0, 2] - R[:, 2, 0]) / (4 * w4), (R[:, 1, 0] - R[:, 0, 1]) / (4 * w4), w4], 1)
    turn /= np.linalg.norm(turn, axis=1, keepdims=True)
    size = (short + (long - short) * np.clip(far / .55, 0, 1) ** 1.2) * rng.uniform(.6, 1.25, count)
    tint = picked(colour, uv) * rng.uniform(.8, 1.12, (count, 1))
    return dict(place=place - .0015 * normal, turn=turn, size=size, tint=tint.clip(0, 1), skin=normal, far=far, uv=uv)


def ray(points, faces, eye, way):
    a, b, c = (points[faces[:, k]] for k in range(3))
    n = np.cross(b - a, c - a)
    t = ((a - eye) * n).sum(1) / np.where(np.abs(n @ way) < 1e-15, 1e-15, n @ way)
    p = eye + t[:, None] * way
    inside = np.all([(np.cross(v - u, p - u) * n).sum(1) >= 0 for u, v in ((a, b), (b, c), (c, a))], 0) & (t > 0)
    k = np.flatnonzero(inside)[t[inside].argmin()]
    return p[k], n[k] / np.linalg.norm(n[k])


def filled(name, source):
    """The picture's colours with the ground taken away: every place outside the thing gets the nearest colour of it."""
    from PIL import Image
    from scipy import ndimage as I
    c = np.asarray(Image.open(HERE / f"apart/{source}.png").convert("RGB").resize((1024, 576))).astype(float)
    edge = np.concatenate([c[:12].reshape(-1, 3), c[:, :12].reshape(-1, 3), c[:, -12:].reshape(-1, 3)])
    ground = np.median(edge, 0)
    like = np.abs(c - ground).max(2) < 14
    parts, _ = I.label(like)
    rim = np.unique(np.r_[parts[0], parts[:, 0], parts[:, -1]])
    out = I.binary_dilation(np.isin(parts, rim[rim > 0]), iterations=5)
    _, (y, x) = I.distance_transform_edt(out, return_indices=True)
    Image.fromarray(c[y, x].astype(np.uint8)).save(HERE / f"apart/{name}-filled{os.environ.get("TAG", "")}.png")


def view(E):
    """The eye and its three ways, as `near.film` has them."""
    import math
    wide, up, side = float(E("WIDE")), float(E("UP", "6")), float(E("SIDE", "0"))
    look = np.array([float(v) for v in E("LOOK").split(",")])
    half = math.tan(math.radians(7)) * 16 / 9
    az, el = math.radians(-90 + side), math.radians(up)
    back = np.array([math.cos(el) * math.cos(az), math.cos(el) * math.sin(az), math.sin(el)])
    right = np.cross((0, 0, 1.0), back)
    right /= np.linalg.norm(right)
    return look + back * wide / 2 / half, right, np.cross(back, right), back, half


if __name__ == "__main__":  # python3 coat.py out.npz, by a Python that has PIL and scipy; the rest from the environment
    import sys
    E = os.environ.get
    eye, right, over, back, half = view(E)
    points, faces, normals = thing(HERE / "glb" / f"{E('N')}.glb", smooth=int(E("SMOOTH", "0")))
    way = lambda s: -back + 2 * half * ((s[0] - .5) * right + (.5 - s[1]) * over * 9 / 16)  # noqa: E731
    filled(E("N"), E("COLOURS", E("N") + "-redrawn-even-1-albedo"))
    out = dict(points=points, faces=faces, normals=normals)
    if E("NOSE") and int(E("HAIRS", "0")):
        nose, _ = ray(points, faces, eye, way([float(v) for v in E("NOSE").split(",")]))
        t = hairs(points, faces, int(E("HAIRS")), eye, right, over, -back, 2 * half, E("N"), nose, float(E("SHORT", ".008")), float(E("LONG", ".04")))
        keep = np.linalg.norm(t["place"] - nose, axis=1) > float(E("BARE", ".018"))
        if E("EYE"):
            at, n = ray(points, faces, eye, way([float(v) for v in E("EYE").split(",")]))
            r = float(E("EYESIZE", ".045"))
            out["ball"], out["radius"] = at - (back * .8 + n * .2) * r * .72, r
            keep &= np.linalg.norm(t["place"] - out["ball"], axis=1) > r * 1.12
        out |= {k: v[keep] for k, v in t.items()}
    np.savez(sys.argv[1], **out)
