"""The marks as the guide has them: copies of a card with a stroke's picture as its opacity, each lit by a colour of its own from its row, no lamp. python3 cards.py [soft|cut] --at 0 --size 480x270 --out o"""
import sys, numpy as np, palladion as P
from palladion import expr as X
from palladion.core import Light
kind = sys.argv.pop(1); rng = np.random.default_rng(1); n = 60
y, x = np.mgrid[0:32, 0:128] / np.array([31., 127.]).reshape(2, 1, 1); a = np.clip(1.4 - 1.5 * np.abs(2 * y - 1) ** 3 - .9 * (x > .75 + .2 * np.sin(23 * y)), 0, 1); stroke = np.dstack([np.full((32, 128, 3), 255), a * 255]).astype(np.uint8)
rows = P.Rows(place=np.c_[rng.uniform(-3, 3, n), np.linspace(0, .5, n), rng.uniform(-1.5, 1.5, n)], turn=lambda r: P.quaternion(r.angle, P.UP), angle=rng.uniform(-.3, .3, n), hue=rng.uniform(0, 1, n), tint=lambda r: P.interpolate_color("#ff9a5e", "#6a4a90", X.minimum(X.maximum(r.hue + .3 * X.sin(X.time()), 0), 1)))
scene = P.Scene(fill_light=0); scene.camera.set(look_at=(0, 0, 0), distance=9, azimuth=-P.PI / 2, elevation=0, fov=.6); l = Light(kind="directional"); l.illuminance = 1e-3; scene.add(P.Mobject(l))
def card(r):
    c = P.Mesh([(-.6, 0, -.15), (.6, 0, -.15), (.6, 0, .15), (-.6, 0, .15)], [(0, 1, 2), (0, 2, 3)], uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], color=P.ImagePaint(stroke, **({"alpha_cutoff": .5} if kind == "cut" else {})), casts_shadows=False); c.node.base_color = (0, 0, 0) if kind == "cut" else (0, 0, 0); c.node.emission = tuple(r.tint); return c
scene.add(P.Copies(card, rows)); scene.wait(1); P.run(scene)
