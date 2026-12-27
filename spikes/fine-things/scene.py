"""A body of the study drawn by the engine: the same strands, solid, lamps, sky and camera.    N=rabbit2 [FPS=24] [EXPOSURE=stops] [FINISH=film] [COAT=0] [SOLID=0: the strands alone, on what isn't drawn] [ONLY=0,2: these lamps] [CASTS=0] [SKY=0] [SECONDS=s ORBIT=degrees | TURN=degrees: the thing turns] python3 scene.py --at 0 ..."""
import os

import numpy as np

import palladion as P
import scenes as S
from palladion.core import Light

E = os.environ.get
z = S.make(E("N", "rabbit"))
c = z["cam"]
light = lambda v: tuple(float(x) for x in np.asarray(v) @ np.linalg.inv(S.TO2020).T)  # noqa: E731  as three plain numbers of the SDK are: linear sRGB
at, to = np.array(c["at"]), np.array(c["at"]) + c["ahead"] * np.linalg.norm(z["p"].reshape(-1, 3).mean(0) - c["at"])
camera = P.Camera(at=tuple(map(float, at)), look_at=tuple(map(float, to)), fov=2 * float(np.arctan(c["tan"])))
scene = P.Scene(fps=int(E("FPS", "24")), camera=camera, background="#000000", look=E("LOOK_") or None)


def lamp(at, to, size, colour, lux, casts):
    one = Light(kind="rectangle", size=size, casts_shadows=casts)
    one.translation, one.color = tuple(map(float, at)), colour
    return P.Mobject(one.aim(tuple(map(float, to)), illuminance=lux / float(S.light(colour) @ [.2627, .6780, .0593])))  # the engine's lamp is lux times its colour


for k, one in enumerate(z["lamps"]):
    if str(k) in E("ONLY", "0,1,2,3,4,5,6,7"):
        scene.add(lamp(*one["said"], one["casts"] and E("CASTS", "1") == "1"))
if np.any(z["sky"]) and E("SKY", "1") == "1":
    up, side, down = map(light, z["sky"])
    scene.add(P.Mobject(Light(kind="sky", color=up, horizon=side, ground=down, casts_shadows=True)))
solid, things = None, []
if len(z["f"]):
    solid = P.Mesh(z["v"], z["f"], color="#%02x%02x%02x" % tuple(int(round(255 * float(v))) for v in S.shown(z["skin"])), roughness=float(E("SKIN_ROUGH", "1")), specular=0)
    if E("SOLID", "1") == "1":
        things.append(solid)
    elif E("SOLID") == "far":
        scene.add(P.Mesh(z["v"] + (9, 9, 0), z["f"], color="#808080"))
if E("COAT", "1") == "1":
    things.append(P.Strands(z["p"], radius=z["r"], color=S.shown(z["root"]), tip_color=S.shown(z["tip"]), roughness=z["roughness"], scale_tilt=z["tilt"],
                        ground=None if solid is None or E("GROUND") == "0" else solid))
thing = P.Group(*things)
scene.add(thing)
if E("FINISH") != "film":
    scene.camera.set(finish=None)
if E("EXPOSURE"):
    scene.camera.set(exposure=float(E("EXPOSURE")))
if E("SECONDS") and E("TURN"):
    scene.play(thing.animate(rate_func=P.linear).rotate(float(E("TURN")) * P.DEGREES, axis=P.OUT), run_time=float(E("SECONDS")))
elif E("SECONDS"):
    scene.play(camera.animate(rate_func=P.linear).orbit(float(E("ORBIT", "14")) * P.DEGREES), run_time=float(E("SECONDS")))
else:
    scene.wait(1)
if __name__ == "__main__":
    P.run(scene)
