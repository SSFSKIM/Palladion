"""A classroom by daylight: the camera starts behind a chair and rises slowly over the rows.

    python3 examples/classroom/scene.py --all --out <dir>

The room is NovaZeeke's Japanese Classroom (CC BY 3.0; LICENSE.txt), 79 meshes and 104,000
triangles, read from the converted geometry that perf/c11/library/classroom keeps.
"""

import gzip
import json
import math
import sys
from collections import defaultdict
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "python"), str(ROOT / "examples")]

import palladion  # noqa: E402
from palladion import Mobject, Scene, Wait  # noqa: E402
from palladion.core import Camera, Light  # noqa: E402
from palladion.expr import cos, sin, time  # noqa: E402
from solid import facing, join, solid  # noqa: E402

LENGTH = 10.0

scene = Scene(fps=60, background=(0.87, 0.883, 0.899))  # the horizon of `sky` below, as this exposure shows it

# ---------------------------------------------------------------- lamps: all of them, in one place
sun = Light(kind="directional", key="sun", casts_shadows=True)  # low, through the windows on the left
sun.rotation = facing((-0.8127, -0.3894, 0.4334))
sun.color, sun.illuminance = (1.0, 0.78, 0.55), 30.0
sky = Light(kind="sky", key="sky", color=(0.70, 0.94, 1.30), horizon=(0.88, 0.98, 1.13), ground=(0.50, 0.48, 0.45), casts_shadows=True)  # bright and hazy
sky.illuminance = 2.2
fill = Light(kind="fill", key="fill")  # what the sunlit room sends back: its colour and strength follow from the sun and the walls

# ---------------------------------------------------------------- the room, a mesh for each material
METAL = {"ChairStainless", "ChairFrame", "WindowFrame"}
# The sharpest crease to shade as round, in degrees: the tubes have eight sides, and so 45 between two
# of them. With these the shading is within a degree or so of the original's, but for the desks' rims.
CREASE = {"ChairFrame": 50, "ChairStainless": 50, "Rubber": 50, "ChairWood": 50, "DeskRim": 50, "FlagRed": 60, "FlagWhite": 60}
shapes, colour = defaultdict(list), {}
for mesh in json.loads(gzip.decompress((ROOT / "perf/c11/library/classroom/geometry.json.gz").read_bytes())):
    name, points, triangles = mesh["material"].removesuffix("BSDF"), np.array(mesh["positions"]), np.array(mesh["indices"])
    if mesh["name"] == "ChairWood_0005":  # the desks: a flat top is a mesh of its own, so that the round rim does not bend its light
        level = np.ptp(points[triangles, 2], axis=1) < 1e-4
        shapes["DeskTop"].append((points, triangles[level]))
        name, triangles, colour["DeskTop"] = "DeskRim", triangles[~level], mesh["color"]
    shapes[name].append((points, triangles))
    colour[name] = mesh["color"]
# The model has no roof, and its beams and pillars are open above the ceiling: without one the sun falls into them and out at
# their seams with the walls.
shapes["Walls"].append((np.array([(x, y, 3.05) for x, y in ((-4.517, -5.981), (4.517, -5.981), (4.517, 5.981), (-4.517, 5.981))]), np.array([(0, 1, 2), (0, 2, 3)])))
for name, parts in shapes.items():
    metalness, roughness = (0.8, 0.32) if name in METAL else (0.0, 0.68)
    scene.add(Mobject(solid(join(*parts), colour[name], name, crease=CREASE.get(name, 20), metalness=metalness, roughness=roughness)))

# ---------------------------------------------------------------- the camera: a third of the way to the blackboard, slowing to a stop
p = time() / LENGTH
u = 0.36 * p * p * (3 - 2 * p)
v = 1 - u
eye = Camera(key="camera")
eye.exposure = -0.1
eye.vertical_fov = 2 * math.atan(math.tan(math.radians(30)) * 9 / 16)
eye.translation = (-0.18 - 1.02 * v**5, -4.8 + 9.65 * u, 0.77 + 0.40 * u + 3 * u * v**3)
turn, tilt = math.radians(-5) / 2, (math.pi / 2 - math.radians(11) * u) / 2  # looks up the aisle, a little down
eye.rotation = (math.cos(turn) * sin(tilt), math.sin(turn) * sin(tilt), math.sin(turn) * cos(tilt), math.cos(turn) * cos(tilt))

scene.add(Mobject(sun), Mobject(sky), Mobject(fill), Mobject(eye))
scene.timeline = Wait(LENGTH, key="length")

if __name__ == "__main__":
    palladion.run(scene)
