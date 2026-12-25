"""The study's flag in our own engine: points and mean speeds from look.py (RUN=...npz), as P.Mesh.from_samples takes them."""
import math, os
import numpy as np
import palladion as P
from palladion.core import Light

z = np.load(os.environ["RUN"]); fps = int(os.environ.get("FPS", 60)); x, v, F, uv = z["x"], z["v"], z["F"], z["P"]
W, H = 1536, 1024; X, Y = np.meshgrid((np.arange(W) + .5) / W * 3, 2 - (np.arange(H) + .5) / H * 2)
field, cream, blue = (np.array(c) for c in ((.60, .055, .035), (.88, .80, .64), (.035, .09, .19)))
edge = lambda d: np.clip(.5 - d / .004, 0, 1)[..., None]
r, a = np.hypot(X - 1.5, Y - 1), np.arctan2(Y - 1, X - 1.5); paint = np.broadcast_to(field, (H, W, 3)).copy()
paint = paint * (1 - edge(r - .50)) + cream * edge(r - .50); star = .20 + .085 * np.cos(8 * a); paint = paint * (1 - edge(r - star)) + blue * edge(r - star)
hem = np.minimum.reduce([X, 3 - X, Y, 2 - Y]); paint *= (1 - .10 * (hem < .035))[..., None] * (1 - .35 * (np.abs(hem - .035) < .0025))[..., None]; paint[X < .06] = cream
picture = (255 * np.where(paint <= .0031308, 12.92 * paint, 1.055 * np.maximum(paint, 1e-9)**(1 / 2.4) - .055)).clip(0, 255).astype(np.uint8)

sky = os.environ.get("HDR"); scene = P.Scene(fps=fps, background="#86a9cf", camera=P.Camera(near=.05, far=500.), sky=P.SkyPicture(sky, strength=float(os.environ.get("SKY", .6)), turn=float(os.environ.get("TURN", 0)) * P.DEGREES) if sky else None)
flag = P.Mesh.from_samples(fps, dict(place=x, velocity=v), F, uvs=uv / (3, 2), color=P.ImagePaint(picture), roughness=.72, double_sided=True)
steel = dict(color="#c9ccd0", metalness=.9, roughness=.35)
pole = P.Cylinder(radius=.032, height=6.2, **steel).move_to((-.045, 0, 2.05)); knob = P.Sphere(radius=.07, color="#d8a840", metalness=1., roughness=.25).move_to((-.045, 0, 5.2))
scene.add(flag, pole, knob)
if not sky:
    sun = Light(kind="directional", color=(1., .93, .80), angular_size=math.radians(1), casts_shadows=True); sun.translation = (-40., -45., 60.); sun.aim((0, 0, 0)); sun.illuminance = 3.2
    dome = Light(kind="sky", color=(.30, .42, .62), horizon=(.62, .68, .74), ground=(.12, .11, .09), casts_shadows=True); dome.illuminance = 2.; scene.add(P.Mobject(sun), P.Mobject(dome))
scene.camera.set(look_at=(1.30, 0, 3.80), distance=8.0, azimuth=float(os.environ.get("AZ", -62)) * P.DEGREES, elevation=-11 * P.DEGREES, fov=30 * P.DEGREES)
scene.wait(len(x) / fps)
P.run(scene)
