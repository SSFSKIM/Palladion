"""A watch goes from hand to hand: he lets it hang from his fingers, she takes it, lays her other hand to it, and holds it to her ear. Seven seconds, two set-ups: the hands
alone, large, and then her face. What it asks of the engine: fingers that lie on a small thing and on each other, skin and polished metal a hand's breadth
from the lens, eyes and a face that listen. In metres. STILL=1.9 holds everything as it stands about then. PLAIN=1 leaves out what the camera's finish adds.
"""
import math
import os

import numpy as np
import palladion as P
from palladion import expr as X

D = P.DEGREES
END, FPS = 7.0, 24
STILL = float(os.environ["STILL"]) if os.environ.get("STILL") else None
t = P.time() if STILL is None else STILL
CUT = 3.35

scene = P.Scene(fps=FPS, sky="#5d6b86", background="#000000")
scene.sky.strength = .10
view = scene.camera


def person(name, at, turn, **more):
    return P.Figure(name, **more).rotate(turn * D, axis=P.OUT).shift((*at, 0))


# ---------------------------------------------------------------- the watch, on its back, its middle at the origin
GOLD = dict(color="#c9963f", metalness=1)


def turned(profile, **look):
    """A body turned about z from (radius, height) in millimetres."""
    return P.SolidOfRevolution(P.Polygon(*[(r * 1e-3, h * 1e-3, 0) for r, h in profile]), axis=P.UP, **look).rotate(90 * D, axis=P.RIGHT)


@P.cached
def dial(n=1024):
    """White enamel with a track of minutes and twelve bars, the quarters doubled."""
    y, x = np.mgrid[0:n, 0:n]
    x, y = (x + .5) / n * 2 - 1, 1 - (y + .5) / n * 2
    r, a = np.hypot(x, y), np.degrees(np.arctan2(x, y)) % 360
    near = lambda step, half: np.abs((a + step / 2) % step - step / 2) * math.pi / 180 * r < half
    ink = ((np.abs(r - .93) < .004) | (np.abs(r - .87) < .004) | ((r > .87) & (r < .93) & near(6, .006)) | ((r > .87) & (r < .93) & near(30, .016)))
    bars = (r > .58) & (r < .80) & near(30, .022)
    double = (r > .58) & (r < .80) & (np.abs((a + 45) % 90 - 45) * math.pi / 180 * r > .035) & (np.abs((a + 45) % 90 - 45) * math.pi / 180 * r < .065)
    rim = (np.abs(r - .58) < .005) | (np.abs(r - .80) < .005)
    out = np.empty((n, n, 4)); out[:] = (244, 239, 226, 255)
    out[ink | bars | double | rim] = (26, 24, 30, 255)
    out[r > 1] = 0
    return out.astype(np.uint8)


case = turned([(0, -5.6), (12, -5.4), (19, -4.4), (22.6, -2.6), (23.6, -.8), (24.0, 0), (23.6, .8), (22.9, 2.6), (22.2, 4.0), (21.0, 4.7), (20.2, 4.5), (20.0, 3.2), (0, 3.2)], roughness=.24, **GOLD)
case.shift(-np.array(case.get_center()) + (0, 0, -.45e-3))
face = P.ParametricSurface(lambda u, v: (.0401 * (u - .5), .0401 * (v - .5), .0034), u_range=(0, 1), v_range=(0, 1), lines=False, color=P.ImagePaint(dial(), alpha_cutoff=.5), roughness=.18)
hands = [P.Box(w, long, .0004, bevel=.0001, color="#23283a", metalness=.6, roughness=.3).move_to((math.sin(a) * long * .38, math.cos(a) * long * .38, .0039 + k * .0005)).rotate(-a, axis=P.OUT)
         for k, (w, long, a) in enumerate(((.0015, .0115, 305 * D), (.0010, .0170, 48 * D)))]
pin = P.Cylinder(radius=.0009, height=.0014, **GOLD, roughness=.25).move_to((0, 0, .0042))
stem = P.Cylinder(radius=.0022, height=.0050, **GOLD, roughness=.25).rotate(90 * D, axis=P.RIGHT).move_to((0, .0262, 0))
crown = P.Cylinder(radius=.0038, height=.0050, **GOLD, roughness=.3).rotate(90 * D, axis=P.RIGHT).move_to((0, .0300, 0))
bow = P.Torus(major_radius=.0068, minor_radius=.0009, **GOLD, roughness=.25).move_to((0, .0335, 0))
watch = P.Group(case, face, *hands, pin, stem, crown, bow)
AT = (-.25, -.12, 1.10)
watch.rotate(90 * D, axis=P.RIGHT, about_point=P.ORIGIN).rotate(22 * D, axis=P.OUT, about_point=P.ORIGIN).shift(AT)   # it hangs, its crown up, its dial to us and a little to her

# ---------------------------------------------------------------- the two, turned a little to us
him, her = person("one-professor", (-.60, .10), 66, eye_light=.7), person("one-patient", (.53, .04), -62, eye_light=.9)
EAR = {"at": "left ear", "with": face, "aims": "in"}
HIS = {0: {"gaze": watch, "right hand": {"at": watch, "by": (0, 0, .034), "with": "pinch", "palm": "down", "fingers": {"forward": 1, "down": .5}, "holds": watch}, "left hand": {"at": "left side", "relaxed": 1}},
       (.35, 1.25): {"right hand": {"gives": her}},
       1.5: {"gaze": {"at": her["head"], "head": .5}, "brows": {"up": .25}},
       (2.45, 3.35): {"right hand": {"at": "right side", "relaxed": 1}},
       3.6: {"mouth": {"smile": .4}, "eyes": {"smile": .4}}}
HERS = {0: {"gaze": {"at": watch, "head": .5}, "left hand": {"at": "left side", "relaxed": 1}, "right hand": {"at": "belly"}},
        (1.05, 1.85): {"left hand": {"at": watch, "by": (0, 0, -.020), "holds": watch, "with": "pinch", "palm": "up", "fingers": "forward"}},
        (2.10, 2.85): {"left hand": {"at": (.20, -.16, 1.12)}},
        (2.45, 3.15): {"right hand": {"at": watch, "hold": 1}},
        (3.65, 4.50): {"left hand": EAR},
        4.35: {"right hand": {"at": "chest"}, "head": {"tilt": -.12}},
        4.9: {"eyes": {"wide": .2}, "brows": {"up": .4}, "mouth": {"oh": .15}},
        5.5: {"eyes": {"shut": 1}, "brows": {"up": .2}, "mouth": {"smile": .55}},
        6.5: {"eyes": {"smile": .4}, "gaze": {"at": him["head"], "head": .4}, "mouth": {"smile": .8}}}

if os.environ.get("SIMPLE"):                                        # only words that older trees know too: to draw one frame on several of them
    HIS = {0: {"gaze": her["head"], "right hand": {"at": (-.27, -.10, 1.10), "palm": "up"}, "left hand": {"at": "left side", "relaxed": 1}}}
    HERS = {0: {"gaze": him["head"], "left hand": {"at": (-.02, -.12, 1.12), "palm": "up"}, "right hand": {"at": "belly"}}}
# ---------------------------------------------------------------- a consulting room: shelves behind, a table, a window on the left with the sun in it
rng = np.random.default_rng(6)
BACK = 2.1
wood = lambda: str(rng.choice(["#4a2f1d", "#523521", "#442a1a"]))
room = [P.Box(9, 9, .1, color="#4f3a28", roughness=.45).move_to((0, 0, -.05)), P.Box(9, .1, 3.4, color="#3a2a20", roughness=.8).move_to((0, BACK + .37, 1.7))]
for z in np.arange(.42, 2.9, .40):
    room.append(P.Box(5.6, .34, .028, bevel=.004, color=wood(), roughness=.5).move_to((.2, BACK + .15, z)))
for x in np.arange(-2.6, 3.1, .92):
    room.append(P.Box(.035, .36, 2.7, bevel=.004, color=wood(), roughness=.5).move_to((x, BACK + .15, 1.4)))
leather = ["#5b1f1c", "#1f3a33", "#23304a", "#6b4a2a", "#3b2417", "#71582f", "#4a4338", "#7a2f22"]
for z in np.arange(.434, 2.7, .40):
    x = -2.55
    while x < 2.95:
        wide, high, deep = rng.uniform(.022, .055), rng.uniform(.22, .33), rng.uniform(.17, .23)
        if rng.uniform() < .07:
            x += rng.uniform(.05, .20)
            continue
        c, mid = str(rng.choice(leather)), x + wide / 2
        room.append(P.Box(wide * .96, deep, high, bevel=.005, color=c, roughness=.55).move_to((mid, BACK + .16, z + high / 2)))
        if rng.uniform() < .6:
            room += [P.Box(wide * .97, .002, .006, color="#b78f45", metalness=1, roughness=.4).move_to((mid, BACK + .16 - deep / 2 - .0005, z + high * k)) for k in (.16, .80, .86)]
        x += wide
table = P.Box(1.5, .62, .04, bevel=.008, color="#5a3a24", roughness=.35).move_to((.02, .98, .76))
legs = [P.Box(.06, .06, .74, bevel=.006, color="#4a2f1d", roughness=.5).move_to((x, y, .37)) for x in (-.66, .70) for y in (.74, 1.22)]
papers = [P.Box(.21, .297, .0012, color=c, roughness=.9).rotate(a * D, axis=P.OUT).move_to((x, y, .7812 + .0014 * k)) for k, (x, y, a, c) in enumerate(((-.20, .92, 12, "#e6dcc4"), (-.16, .95, -7, "#efe7d2"), (.30, 1.0, 24, "#e9dfc9")))]
lamp_foot = turned([(0, 0), (70, 0), (68, 12), (22, 26), (12, 60), (10, 300), (0, 300)], roughness=.3, color="#a57c3c", metalness=1)
lamp_foot.shift(np.array((.52, 1.05, .78)) - np.array(lamp_foot.get_center()) + (0, 0, .15))
shade = P.SolidOfRevolution(P.Polygon((.03, 0, 0), (.13, -.10, 0), (.126, -.10, 0), (.028, -.004, 0)), axis=P.UP, color="#e9d3a2", roughness=.8).rotate(90 * D, axis=P.RIGHT)
shade.shift(np.array((.52, 1.05, 1.12)) - np.array(shade.get_center()))
WX = -2.35                                                          # the window's wall, and its bars, which the sun throws on all behind
frame = [P.Box(.10, 1.5, .9, color="#6d5d49", roughness=.9).move_to((WX, .95, .45)), P.Box(.10, 1.6, .8, color="#6d5d49", roughness=.9).move_to((WX, .95, 3.0)),
         P.Box(.10, 1.6, 3.4, color="#6d5d49", roughness=.9).move_to((WX, 2.50, 1.7)), P.Box(.10, 2.2, 3.4, color="#6d5d49", roughness=.9).move_to((WX, -.95, 1.7))]
frame += [P.Box(.05, .035, 1.8, color="#d9cfba", roughness=.6).move_to((WX, y, 1.75)) for y in (.17, .68, 1.19, 1.70)] + [P.Box(.05, 1.55, .035, color="#d9cfba", roughness=.6).move_to((WX, .95, z)) for z in (.92, 1.36, 1.80, 2.24, 2.58)]

# ---------------------------------------------------------------- the light: the sun through that window, its sky, and the lamp on the table
sun = P.Lamp(direction=(-.88, .34, .33), color="#ffd3a0", illuminance=13, angular_size=.8 * D)
sky = P.Lamp((WX - .1, .95, 1.75), size=(1.5, 1.7), aim=(0, 0, 1.2), color="#a9c0e6", illuminance=2.2)
front = P.Lamp((.9, -2.6, 2.1), size=(1.2, 1.2), aim=(.1, 0, 1.2), color="#ffe6c8", illuminance=1.5)
lamps = dict(sun=sun, sky=sky, front=front)
lamps.pop(os.environ.get("NO"), None)                               # NO=sun leaves that lamp out, to see which of them makes what
scene.add(*room, table, *legs, *papers, lamp_foot, shade, *frame, him, her, watch, *lamps.values())

# ---------------------------------------------------------------- the camera
goes = lambda *kv: P.stops(dict(kv)) if STILL is None else float(np.interp(STILL, *zip(*kv)))
follow = goes((0, -.17), (.55, -.17), (1.6, -.06), (2.25, -.05), (3.0, .13), (END, .13))      # the camera goes along with the watch, a little late
near = goes((CUT, 0.), (END, 1.))                                                              # and creeps towards her as she listens
HANDS = dict(at=(follow + .05, -1.50, 1.27), look_at=(follow, 0, 1.135), fov=14.5 * D)
HERFACE = dict(at=(-.05 + .05 * near, -1.10 + .10 * near, 1.50), look_at=(.505, 0, 1.450), fov=22 * D)
view.set(**(HANDS if STILL is None or STILL < CUT else HERFACE))
view.finish = None                                                  # the film finish deepens skin in warm light too much as yet
if not os.environ.get("PLAIN"):
    view.set(bloom=.6, vignette=.6, grain=.5)

if STILL is None:
    scene.play(P.Act(him, HIS, blinks=(.6, 2.4)), P.Act(her, HERS, blinks=(1.1, 3.9)), view.animate(run_time=0).set(**HERFACE).at(CUT), P.Wait(END))
else:
    scene.play(P.Act(him, HIS, blinks=()), P.Act(her, HERS, blinks=()), P.Wait(END))
P.run(scene)
