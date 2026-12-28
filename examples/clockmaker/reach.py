"""Which lamps and which casters each pixel of the lit room would ask, by boxes alone and at every pixel: what a frame costs where nothing is asked at corners
(reach.py PARTS [1920x1080]). A caster counts where the way from the pixel's place to the lamp goes through its drawing's box."""
import sys

import numpy as np

import count as C  # noqa: F401  (its numbers are printed first)

boxes = {n: (s["plane"], s["box"]) for n, s in C.said.items()}
LAMP, MOON = np.array((-.95, 1.24, 3.3)), np.array((-.5, 1.0, 1.25))


def met(place, way, far, caster, wide):
    (kind, *p), (l, r, b, t) = boxes[caster]
    axis = {"floor": 1, "side": 0, "card": 2}[kind]
    d = way[..., axis]
    with np.errstate(all="ignore"):
        k = ((p[2] if kind == "card" else p[0]) - place[..., axis]) / d
    q = place + way * k[..., None]
    u, v = (q[..., 0], q[..., 2]) if kind == "floor" else (q[..., 2], q[..., 1]) if kind == "side" else (q[..., 0] - p[0], q[..., 1] - p[1])
    return (k > 1e-3) & (far | (k < .999)) & (u > l - wide) & (u < r + wide) & (v > b - wide) & (v < t + wide)


lit = [("key", LAMP, False, None, ("cat",), True), ("moon", MOON, True, None, (), True), ("key again, no shadow", LAMP, False, ("cat", "bench front"), (), False),
       ("glow on the walls, no shadow", LAMP, False, ("back", "left", "window"), (), False), ("rim, no shadow", MOON, True, ("cat",), (), False)]
for name, at, far, only, out, casts in lit:
    screens = first = more = 0.0
    for n, ((kind, *p), _) in boxes.items():
        if only and n not in only or n in out:
            continue
        u, v, there = C.at(n, C.px, C.py)
        if not there.any():
            continue
        place = {"floor": lambda: (u, 0 * u + p[0], v), "side": lambda: (0 * u + p[0], v, u), "card": lambda: (p[0] + u, p[1] + v, 0 * u + p[2])}[kind]()
        place = np.stack(place, -1)[there]
        screens += there.mean()
        if casts:
            way = np.broadcast_to(at, place.shape) if far else at - place
            many = sum(met(place, way, far, c, .05).astype(int) for c in boxes if c != n)
            first += (many > 0).mean() * there.mean()
            more += np.maximum(many - 1, 0).mean() * there.mean()
    k = dict(px=2073600)["px"]
    print(f"{name:30s} screens lit {screens:.2f}  with a caster on the way {first:.2f}  further casters {more:.2f}  -> {.4 * screens + .6 * first + .2 * more:.2f} ms at every pixel, 1080p, by C2's figures")
