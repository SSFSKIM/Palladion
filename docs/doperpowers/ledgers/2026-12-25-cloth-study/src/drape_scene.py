"""The study's linen on its table in our own engine: points and mean speeds from look.py (RUN=...npz)."""
import math, os
import numpy as np
import palladion as P
from palladion.core import Light
import mesh

z = np.load(os.environ["RUN"]); fps = int(os.environ.get("FPS", 60)); x, v, F, uv = z["x"], z["v"], z["F"], z["P"]
sky = os.environ.get("HDR"); scene = P.Scene(fps=fps, background="#b9c2cc", camera=P.Camera(near=.05, far=500.), sky=P.SkyPicture(sky, strength=float(os.environ.get("SKY", .5)), turn=float(os.environ.get("TURN", 0)) * P.DEGREES) if sky else None)
W = 2048; X, Y = np.meshgrid((np.arange(W) + .5) / W, (np.arange(W) + .5) / W); g = np.random.default_rng(2)
base = np.array((.74, .69, .58)); thread = 1 + .05 * (np.repeat(g.normal(size=(1, W)), W, 0) + np.repeat(g.normal(size=(W, 1)), W, 1)); band = np.minimum.reduce([X, 1 - X, Y, 1 - Y]) * 1.8
line = np.clip(1.5 - np.abs(band - .11) / .004, 0, 1) + np.clip(1.5 - np.abs(band - .135) / .010, 0, 1); paint = base * thread[..., None]; paint = paint * (1 - .8 * line.clip(0, 1)[..., None]) + np.array((.10, .17, .30)) * .8 * line.clip(0, 1)[..., None]
picture = (255 * np.where(paint <= .0031308, 12.92 * paint, 1.055 * np.maximum(paint, 1e-9)**(1 / 2.4) - .055)).clip(0, 255).astype(np.uint8)
cloth = P.Mesh.from_samples(fps, dict(place=x, velocity=v), F, uvs=uv / 1.8, color=P.ImagePaint(picture), roughness=.85, double_sided=True)
wood = dict(color="#6b4226", roughness=.45); T = mesh.table(.5, .04, .02, .75)
scene.add(cloth, P.Mesh(T[0], T[1], **wood), P.Cylinder(radius=.05, height=.70, **wood).move_to((0, 0, .36)), P.Cylinder(radius=.24, height=.03, **wood).move_to((0, 0, .015)))
scene.add(P.Mesh(np.array([(-30, -30, 0), (30, -30, 0), (30, 30, 0), (-30, 30, 0)], float), np.array([(0, 1, 2), (0, 2, 3)]), color="#8d8378", roughness=.8))
if not sky:
    sun = Light(kind="directional", color=(1., .90, .74), angular_size=math.radians(2), casts_shadows=True); sun.translation = (-40., -22., 34.); sun.aim((0, 0, 0)); sun.illuminance = 4.2
    dome = Light(kind="sky", color=(.36, .44, .56), horizon=(.60, .62, .64), ground=(.16, .14, .12), casts_shadows=True); dome.illuminance = 1.3; scene.add(P.Mobject(sun), P.Mobject(dome))
scene.camera.set(look_at=(0, 0, .42), distance=3.5, azimuth=-58 * P.DEGREES, elevation=17 * P.DEGREES, fov=28 * P.DEGREES)
scene.wait(len(x) / fps)
P.run(scene)
