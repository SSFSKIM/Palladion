"""The study's shirt on Rain's figure in our own engine: the shirt from look.py (RUN=...npz), the figure from the same poses that the cloth met."""
import math, os
import numpy as np
import palladion as P
from palladion.core import Light
from figure import Figure

z = np.load(os.environ["RUN"]); fps = 60; x, v, F, uv, t = z["x"], z["v"], z["F"], z["P"], z["t"]; g = Figure(); e = 1e-3
scene = P.Scene(fps=fps, background="#c9c2b8", camera=P.Camera(near=.05, far=200.))
W = 1024; X, Y = np.meshgrid(np.arange(W) / W, np.arange(W) / W); lo, hi = uv.min(0), uv.max(0); size = hi - lo
paint = np.broadcast_to(np.array((.50, .56, .60)), (W, W, 3)).copy(); stripe = (np.abs(((X * size[0]) % .024) - .012) < .0011)[..., None]; paint = np.where(stripe, np.array((.10, .16, .30)), paint)
picture = (255 * np.where(paint <= .0031308, 12.92 * paint, 1.055 * np.maximum(paint, 1e-9)**(1 / 2.4) - .055)).clip(0, 255).astype(np.uint8)
scene.add(P.Mesh.from_samples(fps, dict(place=x, velocity=v), F, uvs=((uv - lo) / size)[: x.shape[1]] if len(uv) == x.shape[1] else None, color=P.ImagePaint(picture) if len(uv) == x.shape[1] else "#8fa3b5", roughness=.85, double_sided=True))
for k, (q, f) in enumerate(g.parts):
    pose = g.pose(k); low = q[0][:, 2] < .93; skin = np.where((low & (q[0][:, 2] > .07) & (np.abs(q[0][:, 0]) < .3))[:, None], np.array((.16, .19, .27)), np.array((.725, .52, .40)))      # trousers, by where a point stood at first
    scene.add(P.Mesh.from_samples(fps, (dict(place=np.asarray(pose(s), np.float32), velocity=np.asarray((pose(s + e) - pose(s - e)) / (2 * e), np.float32)) for s in t), f, vertex_colors=skin, roughness=.6))
scene.add(P.Mesh(np.array([(-30, -30, 0), (30, -30, 0), (30, 30, 0), (-30, 30, 0)], float), np.array([(0, 1, 2), (0, 2, 3)]), color="#9a9288", roughness=.8))
sun = Light(kind="directional", color=(1., .92, .80), angular_size=math.radians(3), casts_shadows=True); sun.translation = (30., -36., 40.); sun.aim((0, 0, 0)); sun.illuminance = 3.6
dome = Light(kind="sky", color=(.50, .56, .64), horizon=(.62, .62, .62), ground=(.20, .18, .16), casts_shadows=True); dome.illuminance = 1.5; scene.add(P.Mobject(sun), P.Mobject(dome))
scene.camera.set(look_at=(.0, -.08, .93), distance=2.75, azimuth=-63 * P.DEGREES, elevation=6 * P.DEGREES, fov=28 * P.DEGREES)
scene.wait(len(x) / fps)
P.run(scene)
