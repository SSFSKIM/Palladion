"""Scenes that nobody tuned, by the public words alone: PLACE=meadow|fir|heads|person|rug|moss [SECONDS=s] python3 places.py --at 0 ...
person: HAIR=<name>.hair.npz and its figure's meshes (study of people), in $FINE_DATA."""
import os
import pathlib

import numpy as np

import palladion as P
from palladion.core import Light

E = os.environ.get
PLACE, SECONDS, FPS = E("PLACE", "meadow"), float(E("SECONDS", "0")), int(E("FPS", "24"))
rng = np.random.default_rng(3)


def lamp(at, to, size, colour, lux, casts=True):
    one = Light(kind="rectangle", size=size, casts_shadows=casts)
    one.translation, one.color = tuple(map(float, at)), colour
    return P.Mobject(one.aim(tuple(map(float, to)), illuminance=lux))


def sun(way, colour, lux):
    """way: to the sun"""
    one = Light(kind="directional", casts_shadows=True)
    one.color = colour
    return P.Mobject(one.aim(tuple(-float(x) for x in way), illuminance=lux))


def sky(over, side, ground, lux=1.0):
    one = Light(kind="sky", color=over, horizon=side, ground=ground, casts_shadows=True)
    one.illuminance = lux
    return P.Mobject(one)


def tube(path, radius, sides=10):
    """a branch along a path, as a mesh"""
    path = np.asarray(path, float)
    way = np.gradient(path, axis=0)
    way /= np.linalg.norm(way, axis=1, keepdims=True)
    x = np.cross(way, (.31, .2, .93))
    x /= np.linalg.norm(x, axis=1, keepdims=True)
    y = np.cross(way, x)
    a = np.linspace(0, 2 * np.pi, sides, endpoint=False)
    r = np.broadcast_to(radius, len(path))
    v = (path[:, None] + r[:, None, None] * (np.cos(a)[None, :, None] * x[:, None] + np.sin(a)[None, :, None] * y[:, None])).reshape(-1, 3)
    i, j = np.meshgrid(np.arange(len(path) - 1), np.arange(sides), indexing="ij")
    p, q = (i * sides + j).ravel(), (i * sides + (j + 1) % sides).ravel()
    return v, np.concatenate([np.stack([p, q, q + sides], 1), np.stack([p, q + sides, p + sides], 1)])


def joined(parts):
    at = np.cumsum([0] + [len(v) for v, _ in parts])
    return np.concatenate([v for v, _ in parts]), np.concatenate([f + k for (_, f), k in zip(parts, at)])


def meadow():
    n = 121
    u = np.linspace(-1, 1, n)
    x, y = np.meshgrid(9 * u, 9 * u + 7, indexing="ij")
    high = lambda x, y: .22 * np.sin(.7 * x + .4) * np.cos(.55 * y) + .05 * np.sin(2.3 * x + 1.1 * y)
    v = np.stack([x, y, high(x, y)], -1).reshape(-1, 3)
    i = (np.arange(n - 1)[:, None] * n + np.arange(n - 1)[None]).ravel()
    ground = P.Mesh(v, np.concatenate([np.stack([i, i + n, i + n + 1], 1), np.stack([i, i + n + 1, i + 1], 1)]), color="#3b3222", roughness=1, specular=0)
    grass = P.Fur(ground, many=int(E("MANY", "690000")), length=.34, radius=.0016, uneven=.6, lean=12 * P.DEGREES, bend=55 * P.DEGREES, comb=(1, .3, 0), messy=.8, clump=.25,
                  color="#5c7a2a", tip_color="#a3b24f", varied=.22, points=6, roughness=.35)
    camera = P.Camera(at=(0, -2.6, .75), look_at=(0, 4, .25), fov=40 * P.DEGREES)
    return camera, [ground, grass, sun((.35, 1, .32), "#ffdfae", 14), sky("#7fa6dc", "#dfe6ea", "#3d4a24", 1.0)], "#c9d8e6"


def fir():
    branches, hosts = [], []
    main = np.stack([np.linspace(-.12, .13, 26), .012 * np.sin(np.linspace(0, 2.4, 26)), .02 - .35 * np.linspace(-.1, .28, 26) ** 2], -1)
    hosts.append(tube(main, np.linspace(.0026, .0012, 26)))
    for k in range(9):
        t = .12 + .085 * k
        at = main[int(t * 25)]
        for side in (-1, 1):
            long = .075 * (1 - .75 * t) * (.9 + .2 * rng.random())
            s = np.linspace(0, 1, 14)[:, None]
            way = np.array([.72, side * .69, -.05])
            hosts.append(tube(at + long * s * way + np.array([0, 0, -.12]) * long * s ** 2, np.linspace(.0013, .0007, 14), 8))
    bark = P.Mesh(*joined(hosts), color="#6d5038", roughness=.8)
    needles = P.Fur(bark, many=int(E("MANY", "9000")), length=.017, radius=.00042, uneven=.25, blunt=True, lean=52 * P.DEGREES, bend=-14 * P.DEGREES, comb=(1, 0, .15), messy=.35,
                    color="#24481d", tip_color="#4f7a38", varied=.12, points=4, roughness=.25)
    camera = P.Camera(at=(.02, -.33, .17), look_at=(.015, 0, .008), fov=36 * P.DEGREES)
    return camera, [bark, needles, lamp((-.5, .55, .6), (0, 0, 0), (.35, .35), "#fff1dc", 7), lamp((.6, -.7, .5), (0, 0, 0), (.9, .9), "#cfe0ff", 1.6), sky("#6d86a8", "#8b8f8c", "#3a3228", .5)], "#20262b"


def rug():
    n = 60
    u = np.linspace(-.5, .5, n)
    x, y = np.meshgrid(1.2 * u, .8 * u, indexing="ij")
    v = np.stack([x, y, 0 * x + .012 * np.exp(-((x - .1) ** 2 + (y + .05) ** 2) / .01)], -1).reshape(-1, 3)
    i = (np.arange(n - 1)[:, None] * n + np.arange(n - 1)[None]).ravel()
    under = P.Mesh(v, np.concatenate([np.stack([i, i + n, i + n + 1], 1), np.stack([i, i + n + 1, i + 1], 1)]), color="#7d2f25", roughness=1, specular=0)
    ring = lambda at: np.where((np.hypot(at[:, 0], at[:, 1]) * 9 % 1 < .5)[:, None], np.array([.78, .66, .47]), np.array([.55, .16, .12]))
    pile = P.Fur(under, many=int(E("MANY", "500000")), length=.012, radius=.00016, uneven=.15, blunt=True, lean=15 * P.DEGREES, bend=20 * P.DEGREES, comb=(1, 0, 0), messy=.7, clump=.7, tufts=30000,
                 color=ring, varied=.1, points=4, roughness=.45)
    floor = P.Mesh(np.array([[-3, -3, -.001], [3, -3, -.001], [3, 3, -.001], [-3, 3, -.001]]), np.array([[0, 1, 2], [0, 2, 3]]), color="#8d6a48", roughness=.5)
    camera = P.Camera(at=(.35, -.95, .5), look_at=(0, 0, 0), fov=34 * P.DEGREES)
    return camera, [under, pile, floor, lamp((-1.4, .9, 1.1), (0, 0, 0), (.8, .8), "#fff0de", 6), sky("#8b98a8", "#9a9a98", "#4a4036", .6)], "#1c1d20"


def heads():
    import scenes as S
    out = []
    for k, name in enumerate(("head_black", "head_white", "head_blond")):
        z = S.make(name)
        shift = np.array([.42 * (k - 1), 0, 0])
        body = P.Mesh(z["v"] + shift, z["f"], color="#%02x%02x%02x" % tuple(int(round(255 * float(v))) for v in S.shown(z["skin"])), roughness=.5)
        out += [body, P.Strands(z["p"] + shift, radius=z["r"], color=S.shown(z["root"]), tip_color=S.shown(z["tip"]), roughness=z["roughness"], scale_tilt=z["tilt"], ground=body)]
    camera = P.Camera(at=(-.3, -2.4, .12), look_at=(0, 0, -.1), fov=20 * P.DEGREES)
    return camera, out + [lamp((-1.6, -1.8, 1.2), (0, 0, 0), (1, 1.2), "#fff3e4", 4), lamp((1.1, 1.7, 1), (0, 0, 0), (.6, .6), "#dbe6ff", 7), sky("#56606e", "#6a665f", "#3c342c", .5)], "#2b2e33"


camera, things, back = globals()[PLACE]()
scene = P.Scene(fps=FPS, camera=camera, background=back, look=E("LOOK_") or None)
for one in things:
    scene.add(one)
if E("EXPOSURE"):
    scene.camera.set(exposure=float(E("EXPOSURE")))
if SECONDS:
    scene.play(camera.animate(rate_func=P.linear).orbit(float(E("ORBIT", "14")) * P.DEGREES), run_time=SECONDS)
else:
    scene.wait(1)
if __name__ == "__main__":
    P.run(scene)
