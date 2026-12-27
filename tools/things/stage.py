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
broad = float(np.linalg.norm(np.ptp(np.load(f"made/{N}/thing.npz")["points"][:, :2], axis=0)))
wide, look = float(E("WIDE", str(max(1.9, 1.35 * broad)))), tuple(float(v) for v in E("LOOK", "0,0,.5").split(","))  # what the picture shows across, and where, in heights of the thing
fov = 20 * D
far = wide / 2 / (np.tan(fov / 2) * 16 / 9)
view = P.Camera(look_at=look, distance=far, azimuth=(-90 + float(E("SIDE", "20"))) * D, elevation=float(E("UP", "8")) * D, fov=fov)
scene = P.Scene(fps=24, camera=view, background="#050506", look="film")
lie = float(E("DEEP", ".02"))  # it presses into the table by this much of its height
s = max(wide, 1.2)


def lamp(where, size, colour, lux, shadows=True):  # a P.Lamp, once the engine at hand has it; the one without shadows is what the room throws back, and no eye mirrors it
    one = Light(kind="rectangle", size=size, casts_shadows=shadows)
    one.specular = float(shadows)
    one.translation, one.color = tuple(look[k] + s * where[k] for k in range(3)), colour
    return P.Mobject(one.aim(look, illuminance=lux))


window = lamp((-1.9, -.9, 1.3), (float(E("WINDOW", "1")) * s, 1.3 * s * float(E("WINDOW", "1"))), "#e9f0ff", float(E("KEY", "7")))
edge = lamp((1.5, 1.9, 1.0), (.5 * s, .9 * s), "#ffd9ad", float(E("EDGE", "5")))
room = lamp((1.6, -2.4, .7), (3 * s, 2 * s), "#ffe9d2", float(E("ROOMLIGHT", ".8")), False)
LAMPS = [window, edge, room]
# There is no lens for solids yet: the ground goes out of focus by its own shader, and the room behind is a soft photograph, as wide as the film sees and half as much again.
behind, plain = 4.0, tuple(float(v) for v in E("PLAIN", "0,0,0").split(","))
sees, back = (far + behind) * np.tan(fov / 2) * 16 / 9 * 2 * 1.5, (float(E("SIDE", "20")) + float(E("ORBIT", "14")) / 2 * bool(E("SECONDS"))) * D
ground = P.ShaderMaterial("made.slang", "Ground", wood="made/wood.png", room="made/room.png", size=float(E("BOARD", "2.2")), gain=float(E("GAIN", "1.3")), dye=float(E("DYE", ".3")), way=(np.cos(back), np.sin(back)), focus=far, soft=float(E("SOFT", ".12")),
                          ends=.7, wall=behind, wide=sees, rough=.42, plain=plain, lamps=LAMPS)
table = P.Box(3 * sees, 2 * behind, .1, material=ground).move_to((0, 0, -.05 + lie * H)).rotate(back, axis=P.OUT, about_point=P.ORIGIN)
wall = P.Box(sees, .05, sees * 9 / 16, color=P.BLACK, roughness=1, emission=tuple(1.055 * (.06 * v) ** (1 / 2.4) - .055 for v in plain) if plain[0] else P.ImagePaint("made/room.png", strength=float(E("ROOM", ".8"))))
wall.move_to((0, behind, sees * 9 / 32 * .96)).rotate(back, axis=P.OUT, about_point=P.ORIGIN)
it = thing(f"made/{N}", height=H, seen=16 / 9 / wide, coat=E("COAT", "1") == "1", thick=float(E("THICK", ".0004")), rough=float(E("ROUGH")) if E("ROUGH") else None, relief=float(E("RELIEF", "1")), deep=float(E("DEEPER", "1.12")), lamps=LAMPS if E("INSIDE") or E("GLOSS") else (), gloss=float(E("GLOSS", "1")), inside=[float(v) for v in E("INSIDE").split(",")] if E("INSIDE") else None, shine=json.loads(E("SHINE", "{}"))).rotate(float(E("TURN", "0")) * D, axis=P.OUT, about_point=P.ORIGIN)
scene.add(table, wall, *([] if E("EMPTY") else [it]), window, edge, room, P.Mobject(Light(kind="fill", color=E("FILL", "#14161b"))))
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
