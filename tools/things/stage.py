"""One made thing on a cloth by a window, as a close shot of a film through a long lens: the same stage for every subject.    N=rabbit python3 stage.py ..."""
import json
import os
import struct
import zlib

import numpy as np

import palladion as P
from made import thing
from palladion.core import Light

E = os.environ.get
D = P.DEGREES
N, H = E("N"), 1.0
broad = float(np.linalg.norm(np.ptp(np.load(f"made/{N}/thing.npz")["points"][:, :2], axis=0)))
wide, look = float(E("WIDE", str(max(2.2, 1.35 * broad)))), tuple(float(v) for v in E("LOOK", "0,0,.5").split(","))  # what the picture shows across, and where, in heights of the thing
if E("NEAR"):  # its face, or what stands highest
    d_, parts = np.load(f"made/{N}/thing.npz")["points"], json.loads(open(f"made/{N}/parts.json").read())
    look = tuple(parts.get("nose") or [0, 0, .7])
    look, wide = (look[0], look[1], look[2] + .02), float(E("NEAR")) * max(np.ptp(d_, axis=0).max(), 1)
fov, UP = 11 * D, float(E("UP", "12"))
far = wide / 2 / (np.tan(fov / 2) * 16 / 9)
view = P.Camera(look_at=look, distance=far, azimuth=(-90 + float(E("SIDE", "20"))) * D, elevation=UP * D, fov=fov)
scene = P.Scene(fps=24, camera=view, background="#050506", look="film")
lie = float(E("DEEP", ".02"))  # it presses into the table by this much of its height
s = max(wide, 1.2)


def lamp(where, size, colour, lux, glints=1.0):  # a P.Lamp, once the engine at hand has it; `glints`: 0 for what the room throws back, which no eye mirrors
    one = Light(kind="rectangle", size=size, casts_shadows=True)
    one.specular = glints
    one.translation, one.color = tuple(look[k] + s * where[k] for k in range(3)), colour
    return P.Mobject(one.aim(look, illuminance=lux))


window = lamp((-1.9, -.9, 1.3), (float(E("WINDOW", "1")) * s, 1.3 * s * float(E("WINDOW", "1"))), "#e9f0ff", float(E("KEY", "7")))
edge = lamp((1.5, 1.9, 1.0), (.5 * s, .9 * s), "#ffd9ad", float(E("EDGE", "5")))
room = lamp((1.6, -2.4, .7), (3 * s, 2 * s), "#ffe9d2", float(E("ROOMLIGHT", ".9")), 0.0)
LAMPS = [window, edge, room]
# How much of the room's light each place of the ground sees past the thing: its shadows from 96 places of the sky, laid over one another.
d_ = np.load(f"made/{N}/thing.npz")
at_ = d_["points"][np.unique(d_["faces"])] - [0, 0, d_["points"][np.unique(d_["faces"])][:, 2].min()]
if not json.loads(open(f"made/{N}/words.json").read()).get("kind") == "animal":
    from glbs import rests
    at_ = at_ @ rests(at_).T
    at_ = at_ - [0, 0, at_[:, 2].min()]
turn_ = float(E("TURN", "0")) * D
at_ = at_ @ np.array([[np.cos(turn_), np.sin(turn_), 0], [-np.sin(turn_), np.cos(turn_), 0], [0, 0, 1]])
reach, many = float(np.abs(at_[:, :2]).max()), 384
shade = np.zeros((many, many))
if not E("EMPTY"):
    from scipy.ndimage import gaussian_filter, maximum_filter
    for k in range(96):
        up, turn = np.sqrt((k + .5) / 96), 2.399963 * k  # as much light from each: more places high up
        q = at_[:, :2] - at_[:, 2:] * np.sqrt(1 - up * up) / up * np.array([np.cos(turn), np.sin(turn)])
        i, j = ((q / (5 * reach) + .5) * many).astype(int).T
        on, there = (i >= 0) & (i < many) & (j >= 0) & (j < many), np.zeros((many, many), np.float32)
        there[many - 1 - j[on], i[on]] = 1
        shade += gaussian_filter(maximum_filter(there, 3), .8)
shade = np.repeat((255 * (1 - shade / 96).clip(0, 1) ** 1.3)[..., None], 3, 2).astype(np.uint8)
dark = f"made/{N}/shade{E('TURN', '')}{'-none' if E('EMPTY') else ''}.png"  # a shader takes a picture by its path
part = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))  # noqa: E731
open(dark, "wb").write(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", many, many, 8, 2, 0, 0, 0)) + part(b"IDAT", zlib.compress(np.concatenate([np.zeros((many, 1), np.uint8), shade.reshape(many, -1)], 1).tobytes())) + part(b"IEND", b""))
# There is no lens for solids yet: the cloth goes out of focus by its own shader. The camera looks down by more than half its lens's angle, so the cloth fills the picture and no edge shows.
back = (float(E("SIDE", "20")) + float(E("ORBIT", "14")) / 2 * bool(E("SECONDS"))) * D
cloth = P.ShaderMaterial("made.slang", "Ground", blots="made/wood.png", colour=tuple(float(v) for v in E("CLOTH", ".30,.27,.24").split(",")), way=(np.cos(back), np.sin(back)),
                         room=tuple(float(v) for v in E("ROOM", ".16,.17,.2").split(",")), focus=far, tall=.5 / np.tan(fov / 2), soft=float(E("SOFT", ".5")), keeps=reach, across=5 * reach, open=dark, grain=.004 * wide, lamps=LAMPS)
table = P.Box(80 * s, 80 * s, .1, material=cloth).move_to((0, 0, -.05 + lie * H)).rotate(back, axis=P.OUT, about_point=P.ORIGIN)
# What shines shows what stands round it: a softly lit dome, brighter towards the window, of which the picture sees nothing. It throws shadows, for what throws none is not mirrored either.
v, u = np.mgrid[0:128, 0:256] / [[[128]], [[256]]]
high = np.abs(v - .5) * 2  # 0 at the horizon, 1 above
paper = np.repeat((255 * (.35 + .4 * np.exp(-((high - .35) / .25) ** 2) + .25 * np.cos(2 * np.pi * (u - float(E("DOME_TURN", ".6"))))).clip(0, 1)[..., None]).astype(np.uint8), 3, 2)
much = float(E("CARDS", "1"))
cards = [P.Sphere(radius=20 * s, color=P.BLACK, roughness=1, emission=P.ImagePaint(paper, strength=.45 * much), lights_others=float(E("CARDS_LIGHT", ".5")))] if much else []
turned = lambda it: it.rotate(float(E("TURN", "0")) * D, axis=P.OUT, about_point=P.ORIGIN)  # noqa: E731
if E("GLB"):  # the library's own file in place of the folder that it was written from
    it = P.Model(E("GLB"))
    low, top = it.get_corner(P.DL + P.IN), it.get_corner(P.UR + P.OUT)
    it = turned(it.scale(H / float(top[2] - low[2]), about_point=P.ORIGIN))
else:
    it = turned(thing(f"made/{N}", height=H, seen=16 / 9 / wide, coat=E("COAT", "1") == "1", thick=float(E("THICK", ".0004")), rough=float(E("ROUGH")) if E("ROUGH") else None, relief=float(E("RELIEF", "1")), deep=float(E("DEEPER", "1.12")), lamps=LAMPS if E("INSIDE") or E("GLOSS") else (), gloss=float(E("GLOSS", "1")), inside=[float(v) for v in E("INSIDE").split(",")] if E("INSIDE") else None, shine=json.loads(E("SHINE", "{}")), colour=E("COLOUR", "texture.png")))
scene.add(table, *cards, *([] if E("EMPTY") else [it]), window, edge, room, P.Mobject(Light(kind="fill", color=E("FILL", "#14161b"))))
scene.camera.set(bloom=.6, grain=.6)
if E("SHOTS"):  # where the film looks from, in the thing's own space: for the second painting (`repaint.py --shots`)
    out, a, orbit = [], -float(E("TURN", "0")) * D, float(E("ORBIT", "14")) if E("SECONDS") else 0
    back = lambda p: [float(v) for v in (np.cos(a) * p[0] - np.sin(a) * p[1], np.sin(a) * p[0] + np.cos(a) * p[1], p[2])]  # noqa: E731
    for t in (0, 1) if orbit else (0,):
        az, el = (-90 + float(E("SIDE", "20")) + t * orbit) * D, UP * D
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
