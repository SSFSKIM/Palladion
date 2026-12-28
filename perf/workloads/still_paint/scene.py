"""A relief and 60 rocks that stand still under a camera and a sun that stand still; only the number `shift` of what they
wear changes. ARM=held: it is what it was as the shutter opened; ARM=moves: it follows every instant. FILL=1: also the light
from all round. pld-frame-stages times it (perf/workloads/debris/stages.cpp): plain steps against a film's two views."""
import math, os, sys
from pathlib import Path

import numpy as np
import palladion as P
from palladion import expr as X

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "debris"))
from scene import ball, rock  # noqa: E402  (debris)


def build():
    s = P.Scene(fps=int(os.environ.get("FPS", "24")), background="#0b0d12", fill_light=float(os.environ.get("FILL", "0")))
    shift = 2.5 * X.time()
    if os.environ["ARM"] == "held":
        shift = P.at_opening(shift)
    look = P.ShaderMaterial(HERE / "drift.slang", "Drift", low="#7a3b22", high="#e9d9b0", shift=shift)
    n = 700  # 980,000 triangles
    u, v = np.meshgrid(np.linspace(-9, 9, n + 1), np.linspace(-4, 14, n + 1), indexing="ij")
    z = .22 * np.sin(1.7 * u + .6 * np.sin(1.1 * v)) + .13 * np.sin(2.9 * v + 1.3 * u) + .03 * np.sin(11 * u) * np.sin(9 * v)
    i, j = (a.ravel() for a in np.meshgrid(np.arange(n), np.arange(n), indexing="ij"))
    a, b, c, d = (i * (n + 1) + j, (i + 1) * (n + 1) + j, (i + 1) * (n + 1) + j + 1, i * (n + 1) + j + 1)
    faces = np.concatenate((np.stack((a, b, c), 1), np.stack((a, c, d), 1)))
    s.add(P.Mesh(np.stack((u, v, z), -1).reshape(-1, 3), faces, material=look))
    points, triangles = ball(32)  # 20,480 triangles each
    r = np.random.default_rng(3)
    for k in range(60):
        size = r.uniform(.18, .6)
        at = np.array([r.uniform(-5.5, 5.5), r.uniform(-2.5, 9), .1 + .5 * size + (r.uniform(.4, 2.2) if k % 3 == 0 else 0)])
        s.add(P.Mesh(size * rock(points, k) + at, triangles, material=look))
    s.add(P.Lamp(direction=(-.7, -.35, .62)))
    s.camera.set(look_at=(0, 1.2, .3), distance=9, azimuth=-90 * P.DEGREES, elevation=30 * P.DEGREES, fov=38 * P.DEGREES)
    s.wait(3)
    return s


if __name__ == "__main__":
    P.run(build())
