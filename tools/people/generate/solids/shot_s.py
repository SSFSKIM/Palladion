"""The same light and views as shot.py for a thing made by script: `WHAT=telescope python3 shot_s.py --out x --build`. Frames 12, 36, 75."""
import importlib
import os
import runpy
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import palladion as P  # noqa: E402

D = P.DEGREES
name = os.environ["WHAT"]
module = importlib.import_module(name + "_s")
tall, turn, look = {"telescope": (1.62, 30, (0, 0, 1.36)), "boat": (1.15, 55, (0, -.6, .3))}[name]
thing = getattr(module, name)()
low = {"boat": .17}.get(name, 0)
thing.shift((0, 0, low)).rotate(turn * D, axis=P.OUT, about_point=P.ORIGIN)
far = lambda up: up / 2 / .2126  # noqa: E731
whole = far(max(tall * 1.12, {"boat": 3.7 * .62}.get(name, 0)))
mid = (0, 0, tall / 2 if name != "boat" else .3)
up = 24 if name == "boat" else 4
view = P.Camera(look_at=mid, distance=whole, azimuth=-90 * D, elevation=up * D, fov=24 * D, near=.02)
scene = P.Scene(fps=24, camera=view, background="#4c5563", look="film")
if __name__ == "__main__":
    floor = P.Cylinder(radius=6 * tall, height=.02, color="#59606b", roughness=.9).move_to((0, 0, -.0105))
    lamps = runpy.run_path(str(Path(os.environ.get("LAMPS", HERE.parents[1])) / "lamps.py"))["lamps"](tall)
    scene.add(floor, thing, *lamps)
    scene.wait(1)
    scene.camera.set(look_at=look, distance=far(.55 if name == "telescope" else .9), azimuth=-104 * D, elevation=(8 if name == "telescope" else 22) * D)
    scene.wait(1)
    scene.camera.set(look_at=mid, distance=whole, azimuth=-60 * D, elevation=up * D)
    scene.wait(2)
    P.run(scene)
