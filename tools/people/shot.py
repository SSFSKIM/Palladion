"""The same three shots of any figure, by the engine: `FIG=<folder> python3 shot.py --out x --build`. Seconds 0 to 1 the whole of it from the front,
1 to 2 its head close, 2 to 4 it acts. Frames 12, 36 and 48 to 95 at 24 a second.
`KIND`: person, bust, animal, thing. An act of the figure's own may lie beside its card, `<name>.act.py`, with `ACT` (seconds from 0 to 2) and `LOOK`."""
import os
import runpy
from pathlib import Path

import numpy as np

import palladion as P

D = P.DEGREES
folder = Path(os.environ["FIG"])
kind = os.environ.get("KIND", "person")
fig = P.Figure(str(folder))
low, high = (f(fig._points()) for f in (lambda p: p.min(0), lambda p: p.max(0)))
tall, wide = float(high[2] - low[2]), float(np.abs(np.r_[low[:2], high[:2]]).max() * 2)
eyes = fig.plain.card.eyes
face = np.array([eyes[s][1:] for s in ("left", "right")]).mean(0) if "left" in eyes else np.array([0, low[1], low[2] + .8 * tall])
if "face_middle" in fig.plain.card.data:
    face = np.array(fig.plain.card.data["face_middle"], float)
if "FACE" in os.environ:  # how high in it the face is, for a figure whose card doesn't say: a share of its height
    face = np.array([0, low[1], low[2] + float(os.environ["FACE"]) * tall])
gap = abs(eyes["left"][1] - eyes["right"][1]) if "left" in eyes else .2 * tall
head = float(os.environ.get("HEAD", max(4.4 * gap, .17 * tall if kind == "person" else 0)))  # metres that the close picture shows downwards

ACT = {
    "person": {0: {}, .45: {"gaze": (-.9, -1.6, float(face[2]) + .15), "head": {"tilt": .08}}, .95: {"brows": {"up": .8}, "mouth": {"smile": .9}, "eyes": {"smile": .6},
               "right hand": {"at": (-.30 * tall / 1.7, -.33 * tall / 1.7, float(face[2]) - .08 * tall), "palm": "forward", "fingers": "up"}, "chest": {"turn": -.12, "nod": -.04}},
               1.3: {"gaze": (0, -3, float(face[2])), "right hand": {"tilt": .3}}, 1.6: {"right hand": {"tilt": -.3}, "mouth": {"laugh": .5}}, 1.9: {"right hand": {"tilt": .2}}},
    "bust": {0: {}, .7: {"head": {"turn": .35, "nod": .05}}, 1.5: {"head": {"turn": -.1, "tilt": .1}}},
    "animal": {0: {}, .8: {"head": {"turn": .4, "nod": .1}}, 1.6: {"head": {"turn": -.2, "nod": -.15}}},
    "thing": {0: {}},
}[kind]
SEEN = {}
if (own := folder / f"{folder.name}.act.py").exists():
    more = runpy.run_path(str(own))
    ACT, SEEN = more.get("ACT", ACT), more

fov = 24 * D
far = lambda up: float(up / 2 / np.tan(fov / 2))  # noqa: E731
turn = float(os.environ.get("TURN", SEEN.get("TURN", {"person": 0, "bust": 0, "animal": 35, "thing": 30}[kind]))) * D
fig.rotate(turn, axis=P.OUT)
c, s = np.cos(turn), np.sin(turn)
at = lambda p: (float(c * p[0] - s * p[1]), float(s * p[0] + c * p[1]), float(p[2]))  # noqa: E731
mid = (0, 0, float(low[2] + tall * .5))
whole = far(max(tall * 1.12, wide * .62))
view = P.Camera(look_at=mid, distance=whole, azimuth=-90 * D, elevation=4 * D, fov=fov, near=.02)
scene = P.Scene(fps=24, camera=view, background="#4c5563", look=os.environ.get("LOOK", "film"))
floor = P.Cylinder(radius=6 * tall, height=.02, color="#59606b", roughness=.9).move_to((0, 0, -.0105))
for node in fig._drawn:  # `engine.shapes` has no shadows yet of a bent mesh whose picture lets light through: hair, lashes, brows
    if fig.plain.file.looks.get((node.key or "").split("/")[0], {}).get("alpha"):
        node.casts_shadows = False
scene.add(floor, fig)
if __name__ == "__main__":
    lamps = runpy.run_path(str(Path(__file__).parent / "lamps.py"))["lamps"](tall)
    scene.add(*lamps)
    scene.wait(1)
    scene.camera.set(look_at=at(SEEN.get("FACE", face)), distance=far(SEEN.get("HEAD", head)), azimuth=(-90 - 14) * D, elevation=2 * D)
    scene.wait(1)
    scene.camera.set(look_at=(0, 0, float(low[2] + tall * .62)) if kind == "person" else mid, distance=whole * (.72 if kind == "person" else .95), azimuth=(-90 + 12) * D, elevation=5 * D)
    scene.play(P.Act(fig, ACT, run_time=2))
    P.run(scene)
