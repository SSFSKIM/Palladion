"""A figure's face as large as the picture, by the engine, one state a second: `FIG=<folder> python3 near.py --out x --build`; frames 22, 46, 70 ...
at 24 a second show `STATES` in turn. What a sheet in draft can't say about lids, corners and skin is seen here."""
import os
import runpy
from pathlib import Path

import numpy as np

import palladion as P

D = P.DEGREES
STATES = {"rest": {}, "shut": {"eyes": {"shut": 1}}, "half": {"eyes": {"shut": .5}}, "aside": {"gaze": (-2.0, -2.0, 1.2)}, "other": {"gaze": (2.0, -1.6, 1.6)},
          "ah": {"mouth": {"ah": 1}}, "grin": {"mouth": {"grin": 1}}, "laughing": {"mouth": "rest", "face": "laughing"}}
fig = P.Figure(os.environ["FIG"])
pts = fig._points()
tall = float(np.ptp(pts[:, 2]))
face = np.array(fig.plain.card.data["face_middle"], float)
eyes = fig.plain.card.eyes
gap = abs(eyes["left"][1] - eyes["right"][1])
fov = 18 * D
lead = {"gaze": {"at": (0, -3 * tall, float(face[2])), "head": 0}, "eyes": "rest", "mouth": "rest"}
act = {}
for i, (n, s) in enumerate(STATES.items()):
    act[float(i)] = {**lead, **{k: ({"at": v, "head": .35} if k == "gaze" else v) for k, v in s.items()}}
scene = P.Scene(fps=24, look="film", background="#39424f",
                camera=P.Camera(look_at=tuple(face), distance=float(1.75 * gap / np.tan(fov / 2)), azimuth=(-90 + float(os.environ.get("ASIDE", 12))) * D, elevation=2 * D, fov=fov, near=.02))
scene.add(fig, *runpy.run_path(str(Path(__file__).parent / "lamps.py"))["lamps"](tall))
scene.play(P.Act(fig, act, run_time=len(STATES)))
if __name__ == "__main__":
    P.run(scene)
