"""What does a crowd of acting men cost? N of the 43 of the lecture theatre in study 15's film `one`, as its author seats them and as they act, in
its light and from its camera, without the two before them, the benches and the photograph.

    N=12 python3 men.py --out out          N: 1, 4, 12, 43. WEAR=1: with the beards, spectacles and hats on them, which are formula surfaces.

The people are PALLADION_FIGURES' one-gentleman and one-professor (tools/people)."""
import math
import os

import numpy as np
import palladion as P

import heads

N, WEAR = int(os.environ.get("N", 43)), os.environ.get("WEAR") == "1"
D = P.DEGREES
rng = np.random.default_rng(11)
s = P.Scene(fps=60, background="#000000", light=None)
ROWS = [(2.7, .32), (3.55, .80), (4.4, 1.30), (5.25, 1.80), (6.1, 2.30)]      # how far, how high its floor
SEATS = [(-66, -54, -43, -33, -23, -2.5, 11.5, 26, 41, 54, 66), (-56, -44, -32, -20, -8.5, 9, 20.5, 32, 45, 57),
         (-52, -43, -31, -21, -10, 1, 11, 22, 32, 52), (-47, -40, -31, -22, -13, -4, 6, 14, 24, 33, 42, 49)]
AIR = (-.42, -.10, 1.75)
floor = P.Cylinder(radius=9, height=.1, color="#33261b", roughness=.5).move_to((0, 0, -.05))
seats = sorted(((k, a) for k, row in enumerate(SEATS) for a in row), key=lambda q: (q[0], abs(q[1])))[:N]      # those before the camera first


def on_ledge(k, a, aside=0, up=0):
    r, f = ROWS[k]
    b = a*D + aside/r
    return (r - .27)*math.sin(b), (r - .27)*math.cos(b), f + 1.045 + up


men, acts = [], []
for n, (k, a) in enumerate(seats):
    r, f = ROWS[k]
    m = P.Figure(("one-gentleman", "one-professor")[n % 2], blinking=0)
    if WEAR:
        for thing in (heads.YOUNG, heads.OLD)[n % 2][n//2 % 5]():
            m["head"].add(thing)
    m.scale(rng.uniform(.95, 1.04), about_point=P.ORIGIN).stretch(rng.uniform(.88, 1.12), 0, about_point=P.ORIGIN).rotate(-a*D + rng.uniform(-.14, .14), axis=P.OUT, about_point=P.ORIGIN)
    m.shift((r*math.sin(a*D), r*math.cos(a*D), f))
    men.append(m)
    look, late, lean = tuple(np.array(AIR) + rng.normal(0, .04, 3)), rng.uniform(0, .5), rng.uniform(.03, .12)
    ledge = {"palm": "down", "fingers": {"forward": 1, "in": .5}, "relaxed": 1}
    first = {"gaze": {"at": (-.3, -.15, 1.25), "head": .6}, "head": {"tilt": rng.normal(0, .06)}}
    then = {"hips": {"nod": -lean}, "chest": {"nod": -lean/2, "turn": rng.normal(0, .08)}, "head": {"tilt": rng.normal(0, .12)}, "brows": {"up": rng.uniform(0, .5)}}
    if n % 4 == 1:
        then["right hand"] = {"at": "chin"}
    elif n % 4 == 2:
        first["left hand"] = ledge | {"at": on_ledge(k, a, -.16)}
    elif n % 4 == 3:
        first["left hand"], first["right hand"] = ledge | {"at": on_ledge(k, a, -.17)}, ledge | {"at": on_ledge(k, a, .17)}
    acts.append(P.Act(m, {0: first, 1.0 + late/2: {"gaze": {"at": look, "head": .7}}, (1.5 + late, 2.5 + late): then}))

s.camera.set(at=(.10, -4.85, 1.44), look_at=(-.10, 0, 1.51), fov=24*D)
spill = P.Lamp((-1.2, -1.0, 4.2), size=(1.2, 1.2), aim=(0, 3, 1.6), illuminance=2.6, color="#ffbf7c")
sky = P.Lamp((0, -3, 6), size=(4, 4), aim=(0, 2, 1.2), illuminance=.7, color="#dfe6f2")
s.add(floor, *men, spill, sky)
s.play(*acts, P.Wait(3))
if __name__ == "__main__":
    P.run(s)
