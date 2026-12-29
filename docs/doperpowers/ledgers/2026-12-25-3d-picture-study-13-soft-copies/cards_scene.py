"""N cards that fall and turn, lit, over a floor, for times: KIND (card: opaque, soft: a leaf's picture), N, SIZE (the metres of a side), DRIFT (m/s of the camera, so that no frame is kept).
   KIND=card N=1000 SIZE=.05 DRIFT=.02 python cards_scene.py --build --out o"""
import os, numpy as np, palladion as P
from palladion import expr as X
kind, n, size, drift = os.environ.get("KIND", "card"), int(os.environ.get("N", 1000)), float(os.environ.get("SIZE", .05)), float(os.environ.get("DRIFT", .02))
r = np.random.default_rng(4); fps = int(os.environ.get("FPS", 24))
scene = P.Scene(fps=fps, look="film", camera=P.Camera(near=.05, far=200.)); cam = scene.camera
cam.set(look_at=(0, 6, 2), distance=6, azimuth=-P.PI / 2, elevation=0, fov=.75); cam.node.translation = (drift * X.time(), 0, 2)
scene.add(P.Mesh([(-12, -2, 0), (12, -2, 0), (12, 22, 0), (-12, 22, 0)], [(0, 1, 2), (0, 2, 3)], color="#506070"))
scene.add(P.Cube().scale(.6).move_to((.8, 7, .6)))
y = r.uniform(3, 14, n); place = np.stack([r.uniform(-1, 1, n) * y * .75, y, r.uniform(0, 5, n)], 1)
axis = r.normal(size=(n, 3)); axis /= np.linalg.norm(axis, axis=1, keepdims=True)
rows = P.Rows(at=place, axis=axis, falls=r.uniform(.6, 1.6, n), spin=r.uniform(-6, 6, n), size=r.uniform(.6, 1.4, n) * size, tint=r.uniform(.15, .95, (n, 3)),
              place=lambda c: (c.at[0] + .1 * X.sin(2 * X.time() + c.number), c.at[1], 5. - ((5. - c.at[2] + c.falls * X.time()) - 5. * X.floor((5. - c.at[2] + c.falls * X.time()) / 5.))),
              turn=lambda c: P.quaternion(c.spin * X.time() + c.number, (c.axis[0], c.axis[1], c.axis[2])))
corners, faces, uv = [(-.5, -.5, 0), (.5, -.5, 0), (.5, .5, 0), (-.5, .5, 0)], [(0, 1, 2), (0, 2, 3)], [(0, 0), (1, 0), (1, 1), (0, 1)]
if kind == "soft":
    g = (np.arange(128) + .5) / 64 - 1; u, v = np.meshgrid(g, g); a = np.clip((1 - np.hypot(u / .55, v / .95)) * 14, 0, 1)
    leaf = (np.concatenate([np.full((128, 128, 3), .8), a[..., None]], 2) * 255 + .5).astype(np.uint8)
    scene.add(P.Copies(lambda c: P.Mesh(corners, faces, uvs=uv, color=P.ImagePaint(leaf), double_sided=True, casts_shadows=False), rows))
else: scene.add(P.Copies(lambda c: P.Mesh(corners, faces, color=c.tint, double_sided=True, casts_shadows=False), rows))
scene.wait(1); P.run(scene)
