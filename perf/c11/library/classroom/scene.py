"""Back row to blackboard. Geometry from NovaZeeke's Japanese Classroom (see LICENSE.txt)."""
import gzip
import json
import math
from pathlib import Path

from palladion import expr as E
from palladion.core import Camera, Light, Scene, Surface, Tracker
from palladion.rate import smoothstep


def classroom(*, revised, move_seconds=8, smallest=None):
    """`move_seconds` and `smallest` (keep that many meshes) make the long, light variant of cpp/render/source's rate.py."""
    s = Scene(fps=30, key="classroom", background=(.64, .78, 1.))
    opening = s.beat(1, label="back row")
    move = s.beat(move_seconds, label="rise and push in")
    close = s.beat(1, label="eraser")
    s.timeline = s.seq(opening, move, close)

    meshes = json.loads(gzip.decompress(Path(__file__).with_name("geometry.json.gz").read_bytes()))
    if smallest is not None:
        meshes = sorted(meshes, key=lambda mesh: len(mesh["indices"]))[:smallest]
    for mesh in meshes:
        obj = Surface(positions=mesh["positions"], indices=mesh["indices"],
                      double_sided=True, key=mesh["name"])
        obj.base_color = (1., .065, .025) if revised and mesh["name"] == "FoamEraser" else mesh["color"]
        metal = mesh["material"] in {"ChairStainlessBSDF", "ChairFrameBSDF", "WindowFrameBSDF"}
        obj.metalness = .8 if metal else 0.
        obj.roughness = .32 if metal else .68
        s.add(obj)

    daylight = Light(key="windows")
    daylight.rotation = (.23, -.48, 0., math.sqrt(1 - .23**2 - .48**2))
    daylight.illuminance = 2.6
    daylight.color = (1., .92, .79)
    sky = Light(kind="environment", key="fill")
    sky.color = (.70, .84, 1.)
    sky.illuminance = .52

    dolly = Tracker(key="dolly")
    dolly.value = (0., 0.)
    dolly.tween("value", to=(1., 0.), during=move, rate=smoothstep)
    u = dolly.read("value")
    v = 1-u
    eye = Camera(key="eye")
    eye.vertical_fov = 2*math.atan(math.tan(math.radians(30))*9/16)
    # Rise above the chair backs early and descend toward the tray.
    eye.translation = (-.18 - 1.02*v*v*v*v*v, -4.8 + 9.65*u, .77 + .40*u + 3*u*v*v*v)
    # Rz(yaw) Rx(tilt): look up the +Y aisle, settling on the eraser.
    a = math.radians(-5)/2
    b = (math.pi/2 - math.radians(11)*u)/2
    eye.rotation = (math.cos(a)*E.sin(b), math.sin(a)*E.sin(b),
                    math.sin(a)*E.cos(b), math.cos(a)*E.cos(b))
    return s.add(daylight, sky, dolly, eye)


if __name__ == "__main__":
    import palladion
    palladion.run(classroom(revised=False))
