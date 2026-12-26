"""A thing seen from all round in even light, a second for each side: colours as they are, or (`HOW=place`) where each spot of it is.
    THING=glb/rabbit.glb [SIDES="0,45,..."] [UPS="8,..."] [HOW=place]"""
import numpy as np

import palladion as P
from glbs import thing
from near import E
from palladion.core import Light

SIDES = [float(v) for v in E("SIDES", "0,45,90,135,180,225,270,315").split(",")]
UPS = [float(v) for v in E("UPS", "8").split(",")]
D = P.DEGREES


def cameras(points, fov=14.0, aspect=1.0):
    """(look_at, distance, azimuth, elevation) for each side; the whole of the thing just fits."""
    low, high = points.min(0), points.max(0)
    mid = (low + high) / 2
    size = float(np.linalg.norm(points - mid, axis=1).max())
    far = size / np.sin(np.radians(fov / 2)) * 1.02
    return [(tuple(mid), far, -90 + s, UPS[k % len(UPS)]) for k, s in enumerate(SIDES)], fov


if __name__ == "__main__":
    points, faces, normals = thing(P.__file__ and __file__.rsplit("/", 1)[0] + "/" + E("THING"))
    eyes, fov = cameras(points)
    at, far, az, el = eyes[0]
    scene = P.Scene(fps=1, aspect=1.0, camera=P.Camera(look_at=at, distance=far, azimuth=az * D, elevation=el * D, fov=fov * D, near=.01), background="#c8cacd", look="vivid")
    model = P.Model(E("THING"), height=1)
    model.move_to((0, 0, model.get_depth() / 2))
    scene.add(model, P.Mobject(Light(kind="fill", color="#ffffff")))
    for at, far, az, el in eyes:
        scene.camera.set(look_at=at, distance=far, azimuth=az * D, elevation=el * D)
        scene.wait(1)
    P.run(scene)
