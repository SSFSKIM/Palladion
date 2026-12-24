import math
import numpy as np
import palladion as P

n = 512
y, x = np.mgrid[0:n, 0:n] / n
def bytes_(*c, a=None):
    return (np.clip(np.stack([np.broadcast_to(v, x.shape) for v in c], -1), 0, 1) * 255 + .5).astype(np.uint8)
def smooth(seed, cells, octaves=5):
    r, out = np.random.default_rng(seed), 0
    for o in range(octaves):
        k = cells << o; g = r.random((k, k)); u, v = x * k, y * k
        i, j = u.astype(int) % k, v.astype(int) % k; f, h = u % 1, v % 1; f, h = f * f * (3 - 2 * f), h * h * (3 - 2 * h)
        out = out + ((g[j, i] * (1 - f) + g[j, (i + 1) % k] * f) * (1 - h) + (g[(j + 1) % k, i] * (1 - f) + g[(j + 1) % k, (i + 1) % k] * f) * h) / 2 ** (o + 1)
    return out
def normals(height, deep):
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * deep; dy = (np.roll(height, 1, 0) - np.roll(height, -1, 0)) * deep
    m = np.stack([-dx, -dy, np.ones_like(dx)], -1); m /= np.linalg.norm(m, axis=-1, keepdims=True)
    return np.uint8(np.round((m + 1) * 127.5))

row = (y * 8).astype(int); bx = (x * 4 + .5 * (row % 2)) % 1; by = y * 8 % 1
edge = np.minimum(np.minimum(bx, 1 - bx) * 2, np.minimum(by, 1 - by)); brick = np.clip((edge - .06) / .07, 0, 1)
grain = smooth(3, 8); tone = np.random.default_rng(5).random((8, 5))[row, ((x * 4 + .5 * (row % 2)).astype(int)) % 4]
wall = bytes_(*(brick * (a + .16 * tone + .14 * grain) + (1 - brick) * b for a, b in ((.42, .55), (.12, .53), (.07, .5))))
wall_up = normals(brick * (1 + .35 * grain), 9)
tiles = ((x * 2).astype(int) + (y * 2).astype(int)) % 2
floor = bytes_(*(np.where(tiles, .78, .10) + .06 * smooth(7, 16) for _ in range(3)))
land = smooth(11, 4, 6); land = land - .12 * np.abs(2 * y - 1) ** 6
sea = land < .5
globe = bytes_(*(np.where(np.abs(2 * y - 1) > .86 + .2 * (land - .5), .9, np.where(sea, s, g + (land - .5) * h)) for s, g, h in ((.03, .16, 1.6), (.16, .38, .6), (.42, .10, .7))))
wear = smooth(13, 6)
metal = bytes_(wear * 0 + .25 + .7 * np.clip((wear - .42) * 5, 0, 1), .25 + .7 * np.clip((wear - .42) * 5, 0, 1), .25 + .7 * np.clip((wear - .42) * 5, 0, 1))

scene = P.Scene(fps=30)
t = P.ValueTracker(0)
ground = P.ParametricSurface(lambda u, v: (u, v, 0), u_range=(-14, 14), v_range=(-10, 30), color=P.ImagePaint(floor, repeat=(14, 20)), roughness=.35, resolution=(2, 2))
back = P.Box(9, .5, 3.6, color=P.ImagePaint(wall, repeat=(3, 1.2)), normal=P.ImagePaint(wall_up, repeat=(3, 1.2)), roughness=.85).move_to((0, 3.4, 1.8))
earth = P.Sphere(radius=1.3, color=P.ImagePaint(globe), roughness=P.ImagePaint(np.where(sea[..., None], 70, 215).astype(np.uint8).repeat(3, -1))).move_to((-2.6, 0, 1.3))
can = P.Cylinder(radius=.8, height=2, color=P.GOLD, metalness=1, roughness=P.ImagePaint(metal, repeat=(2, 1))).move_to((.3, -.2, 1))
sliding = P.Torus(major_radius=.8, minor_radius=.35, color=P.ImagePaint(bytes_(np.where(x < .5, .95, .1), np.where(x < .5, .75, .2), np.where(x < .5, .1, .3)), repeat=(12, 1), offset=(t.value, 0))).move_to((2.9, -.3, .35))
scene.add(ground, back, earth, can, sliding)
scene.camera.set(look_at=(0, .5, 1), distance=13, azimuth=-80 * P.DEGREES, elevation=14 * P.DEGREES, fov=34 * P.DEGREES)
scene.play(scene.camera.animate.orbit(35 * P.DEGREES), t.animate.set_value(.25), P.Rotate(earth, P.PI, axis=P.OUT), run_time=4, rate_func=P.linear)
if __name__ == "__main__":
    P.run(scene)
