"""One made thing on a wooden table by a window, as a close shot of a film: the same room for every subject.    N=rabbit python3 stage.py ..."""
import json
import os

import numpy as np

import palladion as P
from made import thing
from palladion.core import Light

E = os.environ.get
D = P.DEGREES
N, H = E("N"), 1.0
wide, look = float(E("WIDE", "2.2")), tuple(float(v) for v in E("LOOK", "0,0,.5").split(","))  # what the picture shows across, and where, in heights of the thing
fov = 20 * D
far = wide / 2 / (np.tan(fov / 2) * 16 / 9)
view = P.Camera(look_at=look, distance=far, azimuth=(-90 + float(E("SIDE", "20"))) * D, elevation=float(E("UP", "8")) * D, fov=fov)
scene = P.Scene(fps=24, camera=view, background="#050506", look="film", **({"fill_light": float(E("FILL"))} if E("FILL") else {}))
it = thing(f"made/{N}", height=H, seen=16 / 9 / wide, coat=E("COAT", "1") == "1").rotate(float(E("TURN", "0")) * D, axis=P.OUT, about_point=P.ORIGIN)
lie = float(E("DEEP", ".012"))  # it presses into the table by this much of its height
table = P.Box(9, 5, .1, color=P.ImagePaint("made/wood.png", repeat=(3, 1.7)), roughness=.38).move_to((0, 0, -.05 + lie * H))
wall = P.Box(16, .05, 9, color=P.ImagePaint("made/room.png"), roughness=.9).move_to((0, 5, 1.6))
s = max(wide, 1.2)


def lamp(where, size, colour, lux):  # a P.Lamp, once the engine at hand has it
    one = Light(kind="rectangle", size=size, casts_shadows=True)
    one.translation, one.color = tuple(look[k] + s * where[k] for k in range(3)), colour
    return P.Mobject(one.aim(look, illuminance=lux))


window, edge = lamp((-1.9, -.9, 1.3), (1.3 * s, 1.7 * s), "#e9f0ff", float(E("KEY", "7"))), lamp((1.5, 1.9, 1.0), (.5 * s, .9 * s), "#ffd9ad", float(E("EDGE", "6")))
scene.add(table, wall, it, window, edge)
scene.camera.set(bloom=.6, grain=.6)
if E("SHOTS"):  # where the film looks from, in the thing's own space: for the second painting (`repaint.py --shots`)
    out, a, orbit = [], -float(E("TURN", "0")) * D, float(E("ORBIT", "14")) if E("SECONDS") else 0
    back = lambda p: [float(v) for v in (np.cos(a) * p[0] - np.sin(a) * p[1], np.sin(a) * p[0] + np.cos(a) * p[1], p[2])]  # noqa: E731
    for t in (0, 1) if orbit else (0,):
        az, el = (-90 + float(E("SIDE", "20")) + t * orbit) * D, float(E("UP", "8")) * D
        eye = np.array(look) + far * np.array([np.cos(el) * np.cos(az), np.cos(el) * np.sin(az), np.sin(el)])
        out.append(dict(eye=back(eye), to=back(look), half=float(np.tan(fov / 2) * 16 / 9)))
    known = json.loads(open(E("SHOTS")).read()) if os.path.exists(E("SHOTS")) else {}
    open(E("SHOTS"), "w").write(json.dumps(known | {N: out}))
    raise SystemExit
if E("SECONDS"):
    scene.play(view.animate(rate_func=P.linear).orbit(float(E("ORBIT", "14")) * D), run_time=float(E("SECONDS")))
else:
    scene.wait(1)
if __name__ == "__main__":
    P.run(scene)
