"""One thing in the study's room by our engine: near, whole, and from all round, a frame each at four a second.   MESH=st/crab-hi3d.glb SHOT='{...}' python3 ours.py --render ...

SHOT: {"to": [x, y, z], "wide": , "side": , "up": ,   the whole;   "near": {"to": , "wide": , "side": , "up": }, "size": [w, d, h]}, in the thing's longer sides.
MESH as it was delivered (a GLB, by P.Model), or MADE: the folder that study 17's later steps wrote (made/<name>), with COAT, ROUGH, SHINE, INSIDE."""
import json
import os

import numpy as np

import palladion as P
from palladion.core import Light
from room import LAMPS, PRESS, placed

E = os.environ.get
D = P.DEGREES
shot = json.loads(E("SHOT") or open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "shots.json")).read())
shot = shot.get(E("SUBJECT", E("SCRIPT")), shot)
if (own := E("MESH") or (E("MADE") or "").replace("made/", "st/") + ".glb") and os.path.exists(aim := own.replace(".glb", ".aim.json")):  # the same place of the thing on every mesh
    shot["near"]["to"] = json.loads(open(aim).read())
FOV = 20 * D
views = [shot["near"], shot] + [shot | {"turn": float(t)} for t in E("TURNS", "0,60,120,180,240,300").split(",")]
if E("ONLY"):
    views = [views[int(k)] for k in E("ONLY").split(",")]
far = lambda v: v["wide"] / 2 / (np.tan(FOV / 2) * 16 / 9)  # noqa: E731
look = lambda v: dict(look_at=tuple(v["to"]), distance=far(v), azimuth=(-90 + v["side"]) * D, elevation=v["up"] * D)  # noqa: E731
view = P.Camera(**look(views[0]), fov=FOV)
scene = P.Scene(fps=4, camera=view, background="#050506", look="film")
table = P.Box(9, 5, .1, color=P.ImagePaint("room/wood.png", repeat=(3, 1.7)), roughness=.38).move_to((0, 0, -.05))
back = placed(shot, FOV)["wall"]
wall = P.Box(back["wide"], .05, back["wide"] * 9 / 16, color=P.BLACK, roughness=1, emission=P.ImagePaint("room/room.png", strength=.8)).rotate(back["way"] - P.PI / 2, axis=P.OUT).move_to(back["at"])
lamps = []
for where, size, colour, lux, shadows in LAMPS:
    one = Light(kind="rectangle", size=size, casts_shadows=shadows)
    one.translation, one.color = where, colour
    lamps.append(P.Mobject(one.aim((0, 0, .4), illuminance=lux)))
if E("MADE"):
    from made import thing
    s = float(E("HIGH", "1"))
    it = thing(E("MADE"), height=s, seen=16 / 9 / shot["wide"] / s, coat=E("COAT", "1") == "1", deep=1.1, rough=float(E("ROUGH", ".62")), lamps=lamps,
               inside=[float(v) for v in E("INSIDE").split(",")] if E("INSIDE") else None, shine=json.loads(E("SHINE", "{}")), metal=E("METAL"))
elif E("SCRIPT"):
    import importlib
    it = importlib.import_module("made_" + E("SCRIPT")).thing()
elif E("BALLS"):
    it = P.Group(*(P.Sphere(radius=.16, color=c, roughness=r, metalness=m).move_to((x, 0, .16)) for x, c, r, m in ((-.36, "#808080", 1, 0), (0, "#c03020", .4, 0), (.36, "#d0a060", .3, 1))))
else:
    it = P.Model(E("MESH"))
aloft = float(np.load(os.path.join(E("MADE"), "thing.npz"))["points"][:, 2].min()) * s if E("ALOFT") else 0  # a moment of a leap: `thing` would set it down
it = P.Group(it).shift((0, 0, aloft - PRESS))
scene.add(table, wall, it, *lamps, P.Mobject(Light(kind="fill", color="#20242c")))
scene.camera.set(bloom=0, grain=0)
turned = 0
for k, v in enumerate(views):
    if k:
        view.set(**look(v))
    if (t := v.get("turn", 0)) != turned:
        it.rotate((t - turned) * D, axis=P.OUT, about_point=P.ORIGIN)
        turned = t
    scene.wait(.25)
if __name__ == "__main__":
    P.run(scene)
