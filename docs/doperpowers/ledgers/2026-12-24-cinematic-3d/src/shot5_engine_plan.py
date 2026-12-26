"""Shot 5's numbers for both halves of the engine's version (data and scene): the camera, the sails, the mist. No Blender. `m` is numpy or palladion.expr."""
import math
N, FPS, FOCAL = 168, 24, 35.
SUN = (75., 300., 140.); PX = 1 / (FOCAL / 36 * 1920)                             # metres a pixel of the finished picture, at 1 m
def cam_at(t, m):
    "place and way of the camera: one long breath"
    x = m.minimum(m.maximum((t + 1.2) / 8.8, 0), 1); e = x * x * x * (x * (6 * x - 15) + 10); at = (-3.2 + 6.2 * e, -1. + 3.0 * e, 5.6 + 3.2 * e); d = (.012 - .010 * e, 1. + 0 * e, .092 + 0 * e); l = m.sqrt(d[0] * d[0] + 1 + .092 ** 2); return at, tuple(c / l for c in d)
BRACE = math.radians(20)
SAILS = dict(main=(1.6, 12.8, 6.7, 7.9, 9.2, 1.9), maintop=(1.6, 22.7, 13.8, 5.4, 7.6, 1.6), fore=(-9.9, 9.35, 4.9, 6.9, 7.6, 1.5), foretop=(-9.9, 19.0, 10.4, 5.2, 6.6, 1.4))
def sail(k, U, V, t, m):
    "a square sail in the ship's space, U from -1 to 1, V from head to foot; it breathes"
    y0, z1, z0, w1, w0, b = SAILS[k]; br = 1 + .07 * m.sin(t * 1.1 + z1) + .03 * m.sin(t * 2.3 + 2 * z1); w = (w1 + (w0 - w1) * V - .5 * m.sin(math.pi * V)) / 2; s = m.maximum(m.sin(math.pi * (.06 + .80 * V)), 1e-4); bel = b * br * m.exp(.8 * m.log(s)) * (1 - .75 * U * U * (1 - .3 * V)); lift = .85 * (1 - U * U) * V * V * V * V * V * V * (z1 - z0) * .16
    x, y, c, s = U * w, -.35 - bel, math.cos(BRACE), math.sin(BRACE); return c * x - s * y, s * x + c * y + y0, z1 + (z0 - z1) * V + lift
def mizzen(U, V, t, m):
    a, b, c = (-.35, 5.0, 10.3), (-.2, 12.7, 20.7), (-.9, 14.2, 11.2); U = (U + 1) / 2; P = [(a[i] + (b[i] - a[i]) * U) * (1 - V) + V * c[i] for i in range(3)]; br = 1 + .1 * m.sin(t * .9 + 2); P[0] = P[0] - br * m.sin(math.pi * U) * m.sin(math.pi * (V * .9 + .05)) * (1 - V * .3); return tuple(P)
def cloth(k, U, V, t, m): return mizzen(U, V, t, m) if k == "mizzen" else sail(k, U, V, t, m)
NAMES = list(SAILS) + ["mizzen"]
PENNANTS = [((0, 1.0, 29.7), 6.2, .75), ((0, 13.9, 14.3), 3.4, .95), ((0, -10.4, 24.4), 3.2, .4)]
def pennant(i, U, V, t, m):
    at, L, h = PENNANTS[i]; ph = U * L / 1.6 * 6.283 - t * 5.2; off = (.05 + .30 * U) * m.sin(ph) * .8; return at[0] + off - 1.2 * U * L * .35, at[1] - U * L * .86, at[2] + V * h / 2 * (1 - .75 * U) - .10 * U * U * L + .12 * m.sin(ph * .7 + 1) * U
K = dict(SKY=0, GROUND=1, BUSH=2, FROND=3, TRUNK=4, WALL=5, ROOF=6, WINDOW=7, WOOD=8, HULL=9, SPAR=10, SAIL=11, PENNANT=12, BOAT=13, LEAF=14, BARK=15, FLOWER=16, ROCK=17, FAR=18, CREW=19, WATER=30)
HAND = {1: (34, 11, 1.7, 1, .16, .030, .05), 2: (23, 11, 2.6, 1, .16, .040, .10), 18: (44, 12, 1.8, 1, .12, .018, .05), 17: (24, 11, 2.0, 1, .18, .030, .03), 5: (22, 9, 1.1, 0, .12, .022, 0), 6: (20, 7, 1.4, 0, .16, .035, 0), 9: (30, 6, 1.3, 0, .16, .025, .02), 11: (42, 12, 1.4, 0, .10, .016, .04),
        13: (14, 5, 1., 0, .12, .02, 0), 14: (120, 24, 2.2, 1, .20, .035, .05), 15: (50, 17, 2.2, 1, .20, .026, .10), 3: (70, 14, 1.8, 1, .18, .03, .03), 16: (30, 13, 2.0, 1, .16, .02, .06), 0: (0, 0, 0, 1, .12, .014, .05), 30: (0, 0, 0, 0, .06, .012, .01)}
DRY = [1, 4, 6, 11, 14, 17, 19, 21, 23]; FULL = [0, 5, 7, 10, 12, 13, 20]; SHORT = [3, 9, 15, 16]
NEARER = .88      # a flower and its strokes are drawn this much closer along the eye's lines: the same picture, and no stroke of the leaf behind it lies over it
