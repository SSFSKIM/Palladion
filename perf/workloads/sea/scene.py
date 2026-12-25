"""A sea whose points are given anew for each frame, and beside it the same sea as a formula. python3 sea.py --out DIR --build; FORM=table|formula, W, H, N frames, WAVES"""
import math, os
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light
E = os.environ.get
W, H, N, FPS, FORM = int(E("W", "1500")), int(E("H", "1270")), int(E("N", "4")), int(E("FPS", "24")), E("FORM", "table")
rng = np.random.default_rng(5); K = int(E("WAVES", "24" if FORM == "table" else "6"))
length = 60 * (.8 ** (np.arange(K) * 23 / max(K - 1, 1))); way = rng.normal(0, .5, K); k = 2 * math.pi / length
steep = .11 * np.ones(K) * (24 / K) ** .5; amp = steep / k; omega = np.sqrt(9.81 * k); phase = rng.uniform(0, 6.28, K); dx, dy = np.cos(way), np.sin(way)
S = (160., 130.)
def points(t):
    y, x = np.mgrid[0:H, 0:W]; x = (x / (W - 1) - .5) * S[0]; y = (y / (H - 1)) * S[1] - 10
    P_ = np.stack([x, y, 0 * x], -1); V = np.zeros_like(P_)
    for a, kk, o, p, cx, cy in zip(amp, k, omega, phase, dx, dy):
        q = kk * (cx * x + cy * y) - o * t + p; s, c = np.sin(q), np.cos(q)
        P_ += np.stack([-cx * a * s, -cy * a * s, a * c], -1); V += np.stack([cx * a * o * c, cy * a * o * c, a * o * s], -1)
    return P_, V
scene = P.Scene(fps=FPS, background="#203040", camera=P.Camera(near=.2, far=2000.)); t = X.time() + float(E("LATE", "0"))
scene.camera.set(look_at=(0, 40, 0), distance=52, elevation=math.radians(11), azimuth=math.radians(-90), fov=math.radians(38))
sun = Light(kind="directional", color=(1., .9, .75), angular_size=math.radians(2), casts_shadows=True); sun.translation = (60, 100, 45); sun.aim((0, 0, 0)); sun.illuminance = 3.; scene.add(P.Mobject(sun))
sky = Light(kind="sky", color=(.3, .4, .5), horizon=(.4, .45, .5), ground=(.05, .07, .08), casts_shadows=True); sky.illuminance = 1.; scene.add(P.Mobject(sky))
look = dict(color="#1d4d5c", roughness=.3)
if FORM == "formula":
    def f(u, v):
        x, y = (u - .5) * S[0], v * S[1] - 10; r = [x, y, 0]
        for a, kk, o, p, cx, cy in zip(*(z.tolist() for z in (amp, k, omega, phase, dx, dy))):
            q = kk * (cx * x + cy * y) - o * t + p; s = X.sin(q); r = [r[0] - cx * a * s, r[1] - cy * a * s, r[2] + a * X.cos(q)]
        return tuple(r)
    scene.add(P.ParametricSurface(f, u_range=(0, 1), v_range=(0, 1), resolution=(W - 1, H - 1), **look))
else:
    for i in range(N):
        A, V = points(i / FPS); tb = X.SampledTable(0, H * W - 1, np.concatenate([A, V], -1).reshape(-1, 6)); past = t - i / FPS
        def f(u, v, tb=tb, past=past):
            x, y = u * (W - 1), v * (H - 1); r = X.minimum(X.maximum(X.floor(y + 2e-3), 0), H - 2); q = y - r; one = lambda j, m: X.sampled(tb, r * W + x + m * W, j)
            return tuple(sum((one(j, m) + one(j + 3, m) * past) * (1 - q if m == 0 else q) for m in (0, 1)) for j in range(3))
        s = P.ParametricSurface(f, u_range=(0, 1), v_range=(0, 1), resolution=(W - 1, H - 1), **look)
        s.node.visible = X.where(X.logical_and(t * FPS >= i - .5 if i else X.lift(True), t * FPS < i + .5 if i < N - 1 else X.lift(True)), 1., 0.); scene.add(s)
scene.wait(N / FPS)
P.run(scene)
