"""Holes from images: a chain-link fence that runs into the distance, a tree of leaves, and a lace curtain."""
import numpy as np
import palladion as P
from palladion import expr as X

n = 256
y, x = np.mgrid[0:n, 0:n] / n
def rgba(c, a): return np.uint8(np.round(np.clip(np.dstack([np.broadcast_to(np.asarray(v, float), a.shape) for v in c] + [a]), 0, 1) * 255))
wire = np.minimum(abs((x + y) % 1 - .5), abs((x - y) % 1 - .5)) * n
fence = rgba((.55, .58, .6), np.clip(9 - np.minimum(abs(((x + y) % 1) - .5), abs(((x - y) % 1) - .5)) * n + .5, 0, 1))
u, v = 2 * x - 1, 1 - y
half = .78 * np.sin(np.pi * np.clip(v, 0, 1) ** .8) ** .9 * .6
leaf_a = np.clip((half + .02 * np.sin(60 * v) - abs(u)) * n / 4 + .5, 0, 1)
vein = np.minimum(abs(u), abs((abs(u) * .9 - v) * 7 % 1 - .5) / 7 + .008)
leaf = rgba((.12 + .16 * (vein < .012), .34 + .2 * v + .12 * (vein < .012), .06), leaf_a)
r = np.hypot((x * 4 % 1) - .5, (y * 4 % 1) - .5)
lace = rgba((.93, .9, .84), np.clip(((abs(r - .36) < .07) | (r < .12) | (abs(r - .52) < .05)) * 1.0, 0, 1))

rng = np.random.default_rng(4)
pos, uvs, tri = [], [], []
for k in range(420):  # leaves about a crown
    d = rng.normal(size=3); d /= np.linalg.norm(d); c = d * (.6 + .75 * rng.random()) * (1, 1, .85) + (0, 0, 2.5)
    a = rng.normal(size=3); a -= d * (a @ d) * .7; a /= np.linalg.norm(a); b = np.cross(d, a); b /= np.linalg.norm(b); s = .16 + .1 * rng.random()
    i = len(pos)
    pos += [c - a * s, c + a * s, c + a * s + 2 * s * b, c - a * s + 2 * s * b]; uvs += [(0, 0), (1, 0), (1, 1), (0, 1)]; tri += [(i, i + 1, i + 2), (i, i + 2, i + 3)]

scene = P.Scene(fps=30)
ground = P.ParametricSurface(lambda u, v: (u, v, 0), u_range=(-30, 30), v_range=(-10, 60), color="#7d8a6a", roughness=.9, resolution=(2, 2))
links = P.ParametricSurface(lambda u, v: (-2.4 + .12 * u, u, v), u_range=(-6, 34), v_range=(0, 2.2), color=P.ImagePaint(fence, repeat=(160, 9), alpha_cutoff=.5), metalness=.6, roughness=.5, resolution=(2, 2))
trunk = P.Cylinder(radius=.13, height=1.9, color="#5b4632", roughness=.9).move_to((1.1, 1, .95))
crown = P.Mesh(np.array(pos) + (1.1, 1, 0), tri, uvs=uvs, color=P.ImagePaint(leaf, alpha_cutoff=.5), roughness=.7)
curtain = P.ParametricSurface(lambda u, v: (u, 4.5 + .15 * X.sin(6 * u), v), u_range=(2.6, 5.2), v_range=(.2, 2.6), color=P.ImagePaint(lace, repeat=(4, 4), alpha_cutoff=.5), roughness=.9, resolution=(60, 2))
scene.add(ground, links, trunk, crown, curtain)
scene.camera.set(look_at=(.9, 1.5, 1.6), distance=9.5, azimuth=-100 * P.DEGREES, elevation=7 * P.DEGREES, fov=38 * P.DEGREES)
scene.play(scene.camera.animate.orbit(8 * P.DEGREES), run_time=4, rate_func=P.linear)
if __name__ == "__main__":
    P.run(scene)
