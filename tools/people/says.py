"""One line, said by any figure: `FIG=<folder or name> python3 says.py --out x --build`. She stands beside a ring, says what is on the recording, points
at it, and is seen whole, then close. The recording is that of PC-characters-3d's circle; it lies beside this in `scene.lock`."""
import os
import runpy
from pathlib import Path

import numpy as np

import palladion as P

D = P.DEGREES
VOICE = {"model": "eleven_multilingual_v2", "provider": "elevenlabs", "seed": 7, "voice": "JBFqnCBsd6RMkjVDRZzb"}
scene = P.Scene(fps=24, background="#39424f", look="film")
line = scene.narrate("narr/area", "Take a circle of radius r. Unroll its thin rings into a triangle, whose base is the circumference "
                     "and whose height is the radius. Its area is pi r squared.", key="narration", **VOICE)
cue = line.cue
fig = P.Figure(os.environ["FIG"])
pts = fig._points()
tall = float(pts[:, 2].max() - pts[:, 2].min())
eyes = fig.plain.card.eyes
face = np.array([eyes[s][1:] for s in ("left", "right")]).mean(0) if "left" in eyes else np.array([0, 0, .88 * tall])
face = np.array(fig.plain.card.data.get("face_middle", face), float)
gap = abs(eyes["left"][1] - eyes["right"][1]) if "left" in eyes else .06
turn = -14 * D
fig.rotate(turn, axis=P.OUT)
C = (-.40 * tall, -.20 * tall, .74 * tall)
R = .085 * tall
ring = P.Torus(major_radius=R, minor_radius=.006 * tall, color="#e8851c", roughness=.5).rotate(90 * D, axis=P.RIGHT).move_to(C)
hub = P.Sphere(radius=.010 * tall, color="#fff6e6", roughness=.4).move_to(C)
rim = (C[0] + R * .72, C[1], C[2] - R * .72)
bar = P.Line3D(C, (C[0] - R, C[1], C[2]), thickness=.008 * tall, color="#fff6e6")
floor = P.Cylinder(radius=6 * tall, height=.02, color="#59606b", roughness=.9).move_to((0, 0, -.0105))
to_us = (0, -2.6 * tall, float(face[2]))
RIGHT = "right hand"
ACT = {
    0: {"gaze": {"at": to_us, "head": .5}, "mouth": {"smile": .3}, "right hand": {"at": "right side", "relaxed": 1}},
    cue("circle") - .25: {"gaze": {"at": C, "head": .6}, "brows": {"up": .4}, RIGHT: {"at": (C[0] + R + .05 * tall, C[1] - .01 * tall, C[2] - .02 * tall), "with": "fingers", "point": 1, "palm": "in", "relaxed": 0}, "chest": {"turn": -.10}},
    cue("radius r"): {RIGHT: {"at": (C[0] + .012 * tall, C[1] - .015 * tall, C[2]), "with": "fingers", "point": 1}, "brows": "rest"},
    cue("r.", 1) + .3: {"gaze": {"at": to_us, "head": .5}, "brows": {"up": .5}, "mouth": {"smile": .5}},
    cue("Unroll") + .1: {RIGHT: {"at": (-.22 * tall, -.24 * tall, .66 * tall), "with": "palm", "palm": "up", "point": 0, "open": .5, "fingers": {"out": 1, "forward": .6, "up": .2}}, "chest": {"turn": .05}},
    cue("whose base"): {"gaze": {"at": C, "head": .3}, "head": {"tilt": .08}},
    cue("circumference") - .1: {"gaze": {"at": to_us, "head": .5}, "brows": {"up": .3}, "head": {"tilt": -.06, "nod": -.04}},
    cue("circumference") + .6: {RIGHT: {"at": "right side", "relaxed": 1, "open": 0}},
    cue("height"): {"head": {"nod": .05}, "brows": {"up": .6}},
    cue("radius", 2) + .4: {"head": {"nod": -.06, "tilt": 0}, "brows": "rest"},
    cue("Its area"): {"brows": {"up": .5}, "eyes": {"wide": .2}, "head": {"tilt": .06}},
    cue("squared") + .2: {"mouth": {"smile": .9}, "eyes": {"smile": .6}, "brows": {"glad": .5}, "head": {"nod": -.08}},
}
view = scene.camera
fov = 22 * D
far = lambda up: float(up / 2 / np.tan(fov / 2))  # noqa: E731
c, s = np.cos(turn), np.sin(turn)
at = lambda p: (float(c * p[0] - s * p[1]), float(s * p[0] + c * p[1]), float(p[2]))  # noqa: E731
SHOTS = {"whole": dict(look_at=(-.12 * tall, 0, .50 * tall), distance=far(1.16 * tall), azimuth=-90 * D, elevation=4 * D),
         "half": dict(look_at=(-.10 * tall, 0, .74 * tall), distance=far(.66 * tall), azimuth=-94 * D, elevation=3 * D),
         "close": dict(look_at=at(face), distance=far(max(4.6 * gap, .17 * tall)), azimuth=-90 * D, elevation=2 * D)}


def cut(name, when):
    return view.animate(run_time=0).set(**SHOTS[name]).at(when)


view.set(fov=fov, **SHOTS["whole"])
lamps = runpy.run_path(str(Path(__file__).parent / "lamps.py"))["lamps"](tall)
scene.add(floor, ring, hub, bar, fig, *lamps)
scene.play(P.Sequential(P.Wait(.6), line), P.Says(fig, line), P.Act(fig, ACT),
           cut("half", cue("circle") - .3), cut("close", cue("whose base") - .15), cut("whole", cue("squared") + .9))
scene.wait(.8)

if __name__ == "__main__":
    P.run(scene)
