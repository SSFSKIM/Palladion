"""There you are: a girl looks for what she sowed, and gives up too early. Nine shots of one scene, written by an author who had the guide and nothing else."""
import math
import random
import palladion as P
from palladion.core import Light

D = P.DEGREES
WINDOW_Y, WINDOW_Z, WALL_X = (-1.45, -.62), (1.0, 2.15), -1.9
SUN = (1, .25, -.42)                       # the way the evening light goes
TOP = .72

scene = P.Scene(fps=30, background="#10131c")
view = scene.camera

# ---- the room
wall, wood, dark = "#8f8a80", "#8a5c3c", "#4c3326"
def box(x, y, z, color, roughness=.8, bevel=.004):
    (x0, x1), (y0, y1), (z0, z1) = x, y, z
    return P.Box(x1 - x0, y1 - y0, z1 - z0, bevel=bevel, color=color, roughness=roughness).move_to(((x0 + x1)/2, (y0 + y1)/2, (z0 + z1)/2))

W, (wy0, wy1), (wz0, wz1) = (WALL_X - .12, WALL_X), WINDOW_Y, WINDOW_Z
room = [box((-2.4, 4.3), (-3.2, 1.7), (-.05, 0), "#6a4a35", .6),
        box((-2.4, 4.3), (1.6, 1.7), (0, 2.9), wall),
        box((4.2, 4.3), (-3.2, 1.7), (0, 2.9), wall), box((-2.4, 4.3), (-3.2, 1.7), (2.7, 2.9), wall),
        box(W, (-3.2, wy0), (0, 2.9), wall), box(W, (wy1, 1.6), (0, 2.9), wall),
        box(W, (wy0, wy1), (0, wz0), wall), box(W, (wy0, wy1), (wz1, 2.9), wall)]
frame = [box((WALL_X - .07, WALL_X - .03), ((wy0 + wy1)/2 - .02, (wy0 + wy1)/2 + .02), WINDOW_Z, dark),
         box((WALL_X - .07, WALL_X - .03), WINDOW_Y, ((wz0 + wz1)/2 - .02, (wz0 + wz1)/2 + .02), dark)]

table = box((-.5, .32), (-.75, .5), (TOP - .035, TOP), wood, .65, .008)
legs = [box((x - .025, x + .025), (y - .025, y + .025), (0, TOP - .035), dark) for x in (-.44, .26) for y in (-.69, .44)]
stool = P.Cylinder(radius=.17, height=.04, color=wood, roughness=.5).move_to((.86, 0, .43))
stool_legs = [P.Line3D((.86 + .09*a, .09*b, .42), (.86 + .14*a, .14*b, 0), color=dark, thickness=.03) for a in (-1, 1) for b in (-1, 1)]

# ---- the pot, its tag and what is behind it
CLAY = "#b5623c"
def pot(at, size=1, color=CLAY):
    line = P.Polygon((0, 0, 0), (.046, 0, 0), (.060, .088, 0), (.068, .088, 0), (.070, .112, 0), (.061, .112, 0), (.058, .096, 0), (0, .096, 0))
    return P.SolidOfRevolution(line, axis=P.UP, color=color, roughness=.75).rotate(90*D, axis=P.RIGHT, about_point=P.ORIGIN).scale(size, about_point=P.ORIGIN).shift(at)
PX, PY = .17, .03
SOIL = TOP + .098
bowl = pot((PX, PY, TOP))
soil = P.Cylinder(radius=.0585, height=.01, color="#3a261c", roughness=1).move_to((PX, PY, SOIL - .005))
chance = random.Random(4)
crumbs = []
for _ in range(60):                                                       # broken earth, none of it where the sprout is
    way, far, r = chance.uniform(0, math.tau), .055*math.sqrt(chance.uniform(.08, 1)), chance.uniform(.0016, .0046)
    crumbs.append(P.Sphere(radius=r, color=chance.choice(("#4a3224", "#3f2a1f", "#573c2b")), roughness=1).stretch(chance.uniform(.5, .9), 2)
                  .stretch(chance.uniform(.8, 1.5), 0).move_to((PX + far*math.cos(way), PY + far*math.sin(way), SOIL + .0005)))
stem = P.Line3D((PX - .012, PY, SOIL - .004), (PX - .010, PY + .001, SOIL + .024), color="#a9c95a", thickness=.0035)
leaves = [P.Sphere(radius=.01, color="#7cc043", roughness=.5).stretch(.62, 0).stretch(.22, 2).stretch(1.25, 1)
          .rotate(a*35*D, axis=P.RIGHT).move_to((PX - .010, PY + a*.0115, SOIL + .029)) for a in (-1, 1)]
leaves.append(P.Sphere(radius=.0022, color="#8ec44e").move_to((PX - .010, PY + .0005, SOIL + .0245)))
sprout = P.Group(stem, *leaves).scale(1.35, about_point=(PX - .012, PY, SOIL)).shift((.005, .014, 0))
plant = P.Group(bowl, soil, *crumbs, sprout)

TX, TZ = PX + .006, SOIL + .036                                           # the tag stands between her and the sprout
board = P.Box(.0025, .044, .086, bevel=.001, color="#efe4cc", roughness=.8).move_to((TX, PY, TZ))
flower = [P.Cylinder(radius=.0065, height=.0042, direction=P.RIGHT, color="#d9483b").move_to((TX, PY + .0095*math.cos(a), TZ + .02 + .0095*math.sin(a)))
          for a in (k*72*D + 90*D for k in range(5))]
flower += [P.Cylinder(radius=.0055, height=.0046, direction=P.RIGHT, color="#f2b632").move_to((TX, PY, TZ + .02)),
           P.Box(.0042, .0025, .026, bevel=0, color="#4f8a3a").move_to((TX, PY, TZ - .006))]
tag = P.Group(board, *flower).rotate(10*D, axis=P.OUT, about_point=(TX, PY, TZ))
SHELF = 1.32                                                              # what she sowed before: the same tag, nothing in the earth
shelf = [box((-1.0, .35), (1.38, 1.6), (SHELF - .03, SHELF), dark)]
for x, size in ((-.78, 1.25), (-.42, .95), (-.12, 1.1)):
    shelf += [pot((x, 1.48, SHELF), size, "#9c6a50"), P.Cylinder(radius=.0585*size, height=.01, color="#33241c", roughness=1).move_to((x, 1.48, SHELF + .093*size)),
              P.Box(.044, .0025, .086, bevel=.001, color="#d8ccb4").rotate(6*D*(size - 1)*10, axis=P.UP).move_to((x + .01, 1.48, SHELF + .098*size + .03))]
CAN, TIN = (-.22, .28), "#3d7478"
can = [P.Cylinder(radius=.075, height=.13, color=TIN, metalness=.6, roughness=.4).move_to((*CAN, TOP + .065)),
       P.Torus(.055, .007, color=TIN, metalness=.6, roughness=.4).rotate(90*D, axis=P.RIGHT).move_to((CAN[0] - .09, CAN[1], TOP + .085)),
       P.Line3D((CAN[0] + .06, CAN[1], TOP + .03), (CAN[0] + .19, CAN[1], TOP + .16), color=TIN, thickness=.018),
       P.Cone(.028, .035, direction=(-1, 0, -1), color=TIN).move_to((CAN[0] + .195, CAN[1], TOP + .165))]
scene.add(*shelf, *can)
sprout.set_opacity(0)                                                     # nobody sees it before she does
scene.add(*room, *frame, table, *legs, stool, *stool_legs, plant, tag)

sun = Light(kind="directional", casts_shadows=True)
sun.color = "#ffb36b"
scene.add(P.Mobject(sun.aim(SUN, illuminance=14)), P.Mobject(Light(kind="fill", color="#3a3f52")))
sky = Light(kind="rectangle", size=(.9, .8), casts_shadows=True)       # what the evening sky sends in by the window
sky.translation, sky.color = (WALL_X + .05, -1.0, 1.5), "#b4c3ec"
table_glow = Light(kind="rectangle", size=(.7, .5), casts_shadows=False)  # what the lit table throws back
table_glow.translation, table_glow.color = (.0, -.45, .74), "#ff9a5a"
door = Light(kind="rectangle", size=(.8, 1.4), casts_shadows=True)     # the corridor she came from, behind her
door.translation, door.color = (4.15, .5, 1.2), "#ffd2a0"
pick = Light(kind="rectangle", size=(.4, .4), casts_shadows=False)     # a little more of the same sky for the pot, or its great moment is black
pick.translation, pick.color = (-.45, .35, 1.6), "#c4d0f0"
scene.add(P.Mobject(pick.aim((PX, PY, SOIL), illuminance=1.2)))
scene.add(P.Mobject(sky.aim((.6, 0, 1.2), illuminance=2.6)), P.Mobject(table_glow.aim((.1, -.40, 1.4), illuminance=1.6)),
          P.Mobject(door.aim((.6, 0, 1.3), illuminance=.8)))

girl = P.Figure("rain", eye_light=.6).shift((3.95, -.5, 0)).rotate(-90*D, axis=P.OUT)

# ---- the story, by its moments
SMILES, HESITATES = .8, .9
walk = P.Walk(girl, to=(.54, -.03), through=[(1.45, -.42), (.85, -.36)], facing=plant, mood={"happy": .5, "hurried": .5})
there    = walk.run_time + .125     # she stands at the table, and her weight comes to rest
hopes    = there + .6               # leans over the pot and looks for it
bare     = hopes + 1.0              # what she sees: a tag, and earth
falls    = bare + 1.4 + .5          # it goes out of her face
asks     = falls + 1.3              # a look to the window
gives_up = asks + 1.0                # eyes shut
leaves_  = gives_up + .9            # looks to where she came from: go?
sits     = leaves_ + HESITATES      # no
down     = sits + 1.1
reaches  = down + 2.0               # her fingers are on the tag
pulls    = reaches + .7             # it's out
reads    = pulls + 1.0              # the flower it promised
sees     = reads + 1.2              # and there, where it stood
knows    = sees + .8
says     = knows + .9               # very low
takes    = says + 1.55              # her hand is on the pot
light    = takes + 1.0              # it stands in the sun
plants   = light + .9               # and the flower back in its earth
end      = plants + 2.4
print({k: round(float(v), 2) for k, v in dict(globals()).items() if isinstance(v, (int, float)) and k.islower()})

edge = (.27, -.21, TOP)
SUNNY = (PX + .0, PY - .26, TOP + .056)
tag_hold = {"at": tag, "with": "pinch", "by": (0, 0, .034), "palm": "in", "fingers": {"down": 1, "forward": .6}}
down_at = lambda **more: {"gaze": {"at": plant, "head": .15, **more}}

acts = {
    0: {"gaze": {"at": plant, "head": .3}, "mouth": {"smile": .45}, "brows": {"up": .35}, "eyes": {"wide": .2}},
    (there - .3, hopes): {"hips": {"shift": (0, -.10, -.34), "nod": -.14}, "chest": {"nod": 0}, "head": {"nod": .24},      # down to it, as a child
                          "left hand": {"at": edge, "palm": "down", "fingers": "forward", "flat": .6},
                          "right hand": {"at": (.27, .2, TOP), "palm": "down", "fingers": "forward", "flat": .6},
                          "mouth": {"smile": .4, "grin": .6}, "brows": {"up": .9, "sad": .15}, "eyes": {"wide": .3}} | down_at(head=0),
    hopes + .35: {"gaze": {"at": plant, "by": (0, -.05, .05), "head": "still"}},
    hopes + .7: {"gaze": {"at": plant, "by": (0, .05, .05), "head": "still"}},
    bare: down_at(head=0),
    (falls - .5, falls + .2): {"mouth": "rest", "brows": {"up": .2, "sad": .3}},
    (falls + .1, falls + .8): {"brows": {"sad": .8}, "eyes": {"sad": .5}, "mouth": {"frown": .3}, "head": {"nod": .06}},
    (falls + .5, asks): {"hips": {"shift": (0, 0, 0), "nod": 0}, "chest": {"nod": 0}, "right hand": {"at": "right side", "relaxed": 1}},
    asks + .15: {"gaze": {"at": (WALL_X, -1, 1.7), "head": .5}, "head": {"nod": 0}},
    gives_up: {"eyes": "shut", "breath": 1},
    gives_up + .4: {"eyes": {"low": .4}, "breath": 0, "left shoulder": {"up": -.2}, "right shoulder": {"up": -.2}, "chest": {"nod": -.06}} | down_at(),
    leaves_: {"gaze": {"at": (2.0, -1.6, 1.2), "head": .6}, "chest": {"turn": .12, "nod": 0}},
    sits: {"chest": {"turn": 0}} | down_at(),
    (sits + .15, down): {"hips": {"at": stool}},
    (down, down + .6): {"chest": {"nod": -.2}, "head": {"nod": -.05}, "mouth": {"press": .5}},
    (reaches - .7, reaches): {"right hand": tag_hold | {"holds": tag, "pinch": 1}, "right elbow": "down", "chest": {"nod": 0}, "hips": {"nod": .06}, "gaze": {"at": tag, "head": .1}},
    (reaches + .15, pulls): {"right hand": {"at": (PX + .03, PY + .02, TOP + .26), "turn": -40*D}},
    reads: {"right hand": {"at": (.31, -.12, .86), "turn": 0}, "right elbow": "down", "mouth": {"smile": .15}, "chest": {"nod": .08}, "hips": {"nod": .06}},
    sees: down_at() | {"blink": False},
    sees + .45: {"eyes": {"wide": .7}, "brows": {"up": .8}, "mouth": {"oh": .3}, "breath": 1, "chest": {"nod": 0}},
    (sees + .4, knows + .4): {"right hand": {"at": (.27, .13, TOP + .10)}},                     # the tag is forgotten
    knows: {"chest": {"nod": 0}, "hips": {"nod": 0}} | down_at(head=.1),
    knows + .5: {"mouthSmileLeft": .5},
    knows + .65: {"mouth": {"smile": .6}, "brows": {"up": .4, "sad": .3}, "breath": 0},
    knows + .9: {"eyes": {"smile": .5}},
    takes: {"left hand": {"at": plant, "with": "palm", "fingers": {"forward": 1, "down": .2}, "palm": "in", "by": (.07, 0, -.01), "hold": .6, "holds": plant}, "right hand": {"at": (.27, .16, TOP + .12)}},
    (takes + .1, light): {"left hand": {"at": SUNNY, "holds": None}, "chest": {"nod": -.12, "turn": .1}},
    plants: {"right hand": {"at": (SUNNY[0] - .036, SUNNY[1] + .026, TZ), "holds": None}},
    plants + .1: {"left hand": {"at": (.24, -.42, TOP + .02), "palm": "down", "relaxed": 1, "fingers": {"forward": 1, "in": .6}}},
    (plants + .3, plants + 1.2): {"right hand": {"at": (.29, .04, TOP + .015), "palm": "down", "fingers": {"forward": .7, "in": .7}, "relaxed": 1}, "right elbow": "down",
                                  "head": {"tilt": .16}, "chest": {"nod": -.2, "turn": .1}},
    plants + .5: {"mouth": {"smile": SMILES}, "eyes": {"smile": .9*SMILES}},
}

# ---- the shots
WIDE  = dict(look_at=(.65, .1, .95), distance=3.6, azimuth=-112*D, elevation=8*D, fov=34*D)
FACE  = dict(at=(-.85, -.62, .84), look_at=(.40, -.02, 1.22), fov=33*D)
HOPE  = FACE | dict(look_at=(.35, -.02, 1.03), fov=23*D)
EARTH = dict(at=(.48, -.10, 1.15), look_at=(PX, PY, SOIL + .015), fov=36*D)
PULL  = dict(at=(.30, -.21, 1.15), look_at=(PX, PY, SOIL + .035), fov=38*D)
SIDE  = dict(look_at=(.58, 0, .98), distance=2.9, azimuth=-108*D, elevation=5*D, fov=30*D)
SEAT  = dict(look_at=(.48, 0, .98), distance=1.9, azimuth=-135*D, elevation=6*D, fov=28*D)
CLOSE = dict(look_at=(.49, -.05, 1.03), distance=1.5, azimuth=-142*D, elevation=2*D, fov=23*D)
LAST  = dict(look_at=(.42, -.1, .98), distance=2.0, azimuth=-128*D, elevation=9*D, fov=28*D)
NEAR  = dict(look_at=(.40, -.12, .97), distance=1.45, azimuth=-132*D, elevation=7*D, fov=28*D)
view.set(**WIDE)
def cut(at, where):
    return view.animate(run_time=0).set(**where).at(at)

scene.add(girl)
VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="EXAVITQu4vr4xnSDxMaL", settings={"stability": "0.35", "style": "0.35", "speed": "0.9"})   # hers in caught_star, hushed
line = scene.narrate("there/1", "There you are.", seed=1, **VOICE)
scene.play(walk, P.Act(girl, acts), P.Sequential(P.Wait(says), line), P.Says(girl, line, ahead=.4, push=.7),
           cut(there, HOPE), cut(bare, EARTH), P.Do(scene.remove, girl).at(bare), P.Add(girl).at(bare + 1.4), cut(bare + 1.4, FACE), cut(gives_up + .55, SIDE),
           cut(down + .7, SEAT), cut(reaches + .1, PULL), P.Do(sprout.set_opacity, 1).at(reaches + .1), cut(pulls + .5, CLOSE), cut(takes - .6, LAST), view.animate(run_time=end - plants + .3).set(**NEAR).at(plants - .3), P.Wait(end))
P.run(scene)
