"""Paris, 1887. A doctor lifts a woman's arm for the photographer, and it stays where he left it. The flash: the room is its photograph.
Then the photograph has somebody in it."""
import math
import numpy as np
import palladion as P
from palladion import expr as X

import heads

D, T = P.DEGREES, P.time()
FLASH, WAKES = 3.45, 4.55                                 # the plate is exposed; and she moves
S = X.minimum(T, FLASH)                                   # the time of the others, which stops
rng = np.random.default_rng(11)
s = P.Scene(fps=60, background="#000000", light=None)
view = s.camera

# ---- the room: a round floor, tiers in a half circle, a ledge before each, panels
WOOD, DARK = "#4a3223", "#23170f"
ROWS = [(2.7, .32), (3.55, .80), (4.4, 1.30), (5.25, 1.80), (6.1, 2.30)]      # how far, how high its floor
floor = P.Cylinder(radius=9, height=.1, color="#33261b", roughness=.5).move_to((0, 0, -.05))
place, turn, size, tint = [], [], [], []
def box(p, a, z, tone):
    place.append(p); turn.append(a); size.append(z); tint.append(tone)
for k, (r, f) in enumerate(ROWS):
    r0 = r - .34
    n = int(r0*2*85*D/.5)
    for a in np.linspace(-85, 85, n)*D:
        w = 1.02*r0*170*D/(n - 1)
        top, low = f + 1.0, (ROWS[k-1][1] if k else 0)
        box((r0*math.sin(a), r0*math.cos(a), (top + low)/2), -a, (w, .05, top - low), .45 + .2*rng.random())
        for q in (-.46, .46):                             # a stile at each side of a panel
            box(((r0 - .03)*math.sin(a) + q*w*math.cos(a), (r0 - .03)*math.cos(a) - q*w*math.sin(a), (top + low)/2), -a, (.05, .05, top - low), .75)
        box(((r0 - .03)*math.sin(a), (r0 - .03)*math.cos(a), top - .05), -a, (w, .06, .10), .85)
        box(((r0 - .03)*math.sin(a), (r0 - .03)*math.cos(a), low + .07), -a, (w, .06, .14), .7)
        box(((r0 + .06)*math.sin(a), (r0 + .06)*math.cos(a), top + .02), -a, (1.04*w, .30, .045), 1.0)
rows = P.Rows(place=np.array(place), turn=np.array(turn), size=np.array(size), tone=np.array(tint), tint=lambda r: P.interpolate_color(DARK, WOOD, r.tone))
tiers = P.Copies(lambda r: P.Box(bevel=.02, color=r.tint, roughness=.45), rows)
wall = P.Cylinder(radius=7.6, height=9, color="#2b2018", roughness=.95, double_sided=True).move_to((0, 0, 4.4))
wall.casts_shadows = False

def on_ledge(k, a, aside=0, up=0):
    """A place on the ledge before somebody who sits at `a` in the tier `k`."""
    r, f = ROWS[k]
    b = a*D + aside/r
    return (r - .27)*math.sin(b), (r - .27)*math.cos(b), f + 1.045 + up

# ---- the people
she, he = P.Figure("one-patient"), P.Figure("one-professor", alive=.25)      # at 1 his forward knee comes through the coat
she.rotate(4*D, axis=P.OUT)
he["neck"].add(*heads.collar())
he.rotate(38*D, axis=P.OUT).shift((-.95, .14, 0))
AIR = (-.42, -.10, 1.75)                                  # where he leaves her hand
men, acts, things = [], [], []
last = ""
wears = {}                                                # what is left of each kind to be worn, so that no two alike sit near each other
def worn(who, far):
    old = who == "one-professor"
    bag = wears.setdefault((old, far), [])
    if not bag:
        all_ = ((heads.OLD, heads.OLD_FAR), (heads.YOUNG, heads.YOUNG_FAR))[not old][far]
        bag += [all_[i] for i in rng.permutation(len(all_))]
    return bag.pop()()
SEATS = [(-66, -54, -43, -33, -23, -2.5, 11.5, 26, 41, 54, 66), (-56, -44, -32, -20, -8.5, 9, 20.5, 32, 45, 57),
         (-52, -43, -31, -21, -10, 1, 11, 22, 32, 52), (-47, -40, -31, -22, -13, -4, 6, 14, 24, 33, 42, 49)]
for k, seats in enumerate(SEATS):
    r, f = ROWS[k]
    for a in np.array(seats) + rng.uniform(-1.2, 1.2, len(seats)):
        who = rng.choice(["one-gentleman", "one-professor"], p=[.6, .4])
        if who == last and rng.random() < .7:
            who = {"one-gentleman": "one-professor", "one-professor": "one-gentleman"}[who]
        last = who
        m = P.Figure(who, blinking=0)
        for thing in worn(who, k > 1):
            m["head"].add(thing)
        big, wide = rng.uniform(.95, 1.04), rng.uniform(.88, 1.12)
        m.scale(big, about_point=P.ORIGIN).stretch(wide, 0, about_point=P.ORIGIN).rotate(-a*D + rng.uniform(-.14, .14), axis=P.OUT, about_point=P.ORIGIN)
        m.shift((r*math.sin(a*D), r*math.cos(a*D), f))
        men.append(m)
        look = tuple(np.array(AIR) + rng.normal(0, .04, 3))
        late, lean = rng.uniform(0, .5), rng.uniform(.03, .12)
        hand, other = ("left", "right") if rng.random() < .5 else ("right", "left")
        side = -1 if hand == "right" else 1               # its left hand lies at smaller angles: they look at us
        ledge = {"palm": "down", "fingers": {"forward": 1, "in": .5}, "relaxed": 1}
        first = {"gaze": {"at": (-.3, -.15, 1.25), "head": .6}, "head": {"tilt": rng.normal(0, .06)}}
        then = {"hips": {"nod": -lean}, "chest": {"nod": -lean/2, "turn": rng.normal(0, .08)}, "head": {"tilt": rng.normal(0, .12)}, "brows": {"up": rng.uniform(0, .5)}}
        kind = rng.choice(["still", "chin", "ledge", "both", "folded"], p=[.25, .2, .25, .2, .1])
        if kind == "chin":
            then[f"{hand} hand"] = {"at": "chin"}
        elif kind == "ledge":
            first[f"{hand} hand"] = ledge | {"at": on_ledge(k, a, -.16*side)}
        elif kind == "both":
            first["left hand"], first["right hand"] = ledge | {"at": on_ledge(k, a, -.17)}, ledge | {"at": on_ledge(k, a, .17)}
        elif kind == "folded":
            first["left hand"] = ledge | {"at": on_ledge(k, a, -.05), "fingers": {"in": 1}}
            first["right hand"] = ledge | {"at": on_ledge(k, a, .05, .03), "fingers": {"in": 1}}
        acts.append(P.Act(m, {0: first, 1.0 + late/2: {"gaze": {"at": look, "head": .7}}, (1.5 + late, 2.5 + late): then}))
        if rng.random() < .3 and k < 3:                   # his hat before him
            x, y, z = on_ledge(k, a, .33)
            things.append(P.Group(P.Cylinder(.15, .012, color="#0c0b0b", roughness=.4).move_to((x, y, z + .006)), P.Cylinder(.092, .17, color="#0c0b0b", roughness=.3).move_to((x, y, z + .09))))

HOLD = {"at": she["right hand"], "by": (-.02, .03, .0), "with": "palm", "hold": 1}
HERS = {"palm": "down", "fingers": {"out": .7, "down": 1}, "relaxed": 1}
NOTHING, LENS = {"at": (.9, -7, 2.3), "head": .5, "blink": False}, {"at": (-.02, -1.9, 1.50), "head": .9, "blink": False}
MINE = (-.04, -.21, 1.165)                                # where she has it again
OVER = (-.11, -.245, 1.12)                                # and its wrist, for her other hand
HER = {
    0: {"gaze": NOTHING, "head": {"tilt": -.10, "nod": .04}, "right hand": HERS | {"at": (-.40, -.24, 1.12)}, "eyes": {"low": .15}},
    (.0, 1.1): {"right hand": HERS | {"at": AIR}, "chest": {"tilt": .02}},
    WAKES + .15: {"gaze": {"at": AIR, "head": .55}, "brows": {"up": .25}, "eyes": {"wide": .1}},                # whose hand is that?
    WAKES + .6: {"right hand": HERS | {"at": AIR, "relaxed": .4, "fist": .6}},                                 # mine
    WAKES + 1.05: {"right hand": {"at": (-.47, -.36, 1.44), "palm": "in", "fingers": {"in": .6, "up": 1}, "relaxed": .5, "fist": .5}, "brows": "rest"},      # round her face
    WAKES + 1.2: {"gaze": {"at": (-.80, .02, 1.60), "head": .5, "blink": False}},                              # him: he is a picture
    WAKES + 1.6: {"right hand": {"at": MINE, "palm": "in", "fingers": {"in": 1, "up": .5}, "relaxed": .6, "fist": .4}, "chest": {"tilt": 0}, "head": {"tilt": 0, "nod": 0}},
    WAKES + 1.85: {"gaze": {"at": (-.42, -.42, 1.24), "head": .5, "blink": False}},                            # the hand that shows her
    WAKES + 1.86: {"left hand": {"at": OVER, "palm": "back", "fingers": {"in": 1, "up": .15}, "hold": .7}},
    WAKES + 2.4: {"gaze": LENS, "eyes": "rest", "browDown": .3, "eyeWideRight": .35},                         # and you?
    (WAKES + 2.4, WAKES + 2.9): {"breath": 1, "head": {"nod": .03}},
    (WAKES + 2.85, WAKES + 3.3): {"jawOpen": .07, "mouthSmile": .10},
}
HIS = {
    0: {"left hand": HOLD, "gaze": {"at": she["right hand"], "head": .7}, "face": {"calm": 1}},
    1.45: {"left hand": {"at": (-.50, -.22, 1.60), "hold": 0, "open": .6, "palm": "up", "fingers": {"in": 1, "up": .8}}},
    2.05: {"left hand": {"at": (-.38, -.34, 1.16), "palm": "up", "fingers": {"in": .2, "forward": 1}, "open": .7, "hold": 0}},
    2.35: {"gaze": {"at": (.55, -5.2, 1.7), "head": .85}, "chest": {"turn": -.25, "nod": .06}},
    2.95: {"right hand": {"at": "chest"}, "head": {"nod": .10}, "mouth": {"smile": .25}, "brows": {"up": .2}},
}

# ---- pages that somebody's sleeve has pushed off a ledge, and that never arrive
def page(x, y, z, seed, turn, lean):
    """One that hangs at (x, y, z) when the plate is exposed, and has come down there from above, swinging."""
    u = S - FLASH
    leaf = P.ParametricSurface(lambda a, b: (a, .035*X.sin(9*a + seed) + 1.6*b*b*(.4 + .3*X.sin(seed)), b), u_range=(-.105, .105), v_range=(-.148, .148), color="#dccfb4", lines=False, roughness=.8, resolution=14)
    for angle, axis in ((.35*X.sin(5*u + seed) + turn, P.UP), (lean + .5*X.sin(4.2*u + 2*seed), P.RIGHT), (.5*X.sin(3*u + seed), P.OUT)):
        leaf.rotate(angle, axis=axis, about_point=P.ORIGIN)
    return leaf.shift((x + .10*(X.sin(5*u + seed) - math.sin(seed)) + .1*u, y - .35*u, z - 1.25*u + .06*(X.sin(9*u + seed) - math.sin(seed))))
pages = [page(1.18, 1.0, 1.66, 0, .5, -.5), page(1.42, .75, 1.22, 2, -.7, -.9), page(1.06, .55, .84, 4, .25, -1.1), page(1.74, 1.1, 1.86, 5.2, 1.2, -.3)]

# ---- light: a gas reflector over the two, what of it reaches the tiers; and the flash, which stays
pair, room = [she, he, floor, *pages], [tiers, wall, *men, *things]
gas = P.Lamp((-1.5, -2.1, 3.3), size=(.8, .8), aim=(-.15, 0, 1.2), illuminance=9, color="#ffd49a", only=pair)
low = P.Lamp((-1.6, -4.4, 1.5), size=(1.2, 1.2), aim=(-.15, 0, 1.0), illuminance=1.8, color="#ffc98c", only=[she, he])
spill = P.Lamp((-1.2, -1.0, 4.2), size=(1.2, 1.2), aim=(0, 3, 1.6), illuminance=2.6, color="#ffbf7c", only=room)
back = P.Lamp((2.6, 2.2, 3.8), size=(.8, .8), aim=(0, 0, 1.3), illuminance=4.5, color="#ffc07a", only=[she, he])
sky = P.Lamp((0, -3, 6), size=(4, 4), aim=(0, 2, 1.2), illuminance=.7, color="#dfe6f2")
plate = P.Lamp((-2.5, -3.6, 1.75), size=(.35, .35), aim=(0, 0, 1.3), illuminance=9, color="#f6f8ff")
after = X.where(T < FLASH, 0, 1)
for l, left in ((gas, .05), (low, 0), (spill, .1), (back, .3)):
    l.strength = 1 - (1 - left)*after
sky.strength = .35 + 1.15*after
plate.strength = after*(1 + 80*X.exp(-13*X.maximum(T - FLASH - .035, 0)))

# ---- the camera: on its tripod; then into the picture
go = P.stops({3.75: 0, 7.6: 1, 9: 1.03})
view.set(at=(.10 - .12*go, -4.85 + 3.2*go, 1.44 + .06*go), look_at=(-.10 + .10*go, 0, 1.51 - .125*go), fov=24*D)
view.finish = "film"
view.set(exposure=0, vignette=1 + .3*after, grain=1 + .7*after)
# The photograph: all of the picture with its colours taken, and over it those of her alone, which come back.
everything = [floor, tiers, wall, she, he, *men, *things, *pages]
silver = P.FullScreenRectangle(fill_color="#808080", fill_opacity=1, stroke_width=0, blend="color")
hers = P.View(only=[she]).set_opacity(P.stops({4.7: 0, 6.4: 1})).set_blend("color")
photo = P.Layer(P.View(only=everything), silver, hers).set_opacity(after)
white = P.FullScreenRectangle(fill_color=P.WHITE, fill_opacity=1, stroke_width=0).set_opacity(after*X.clip(1 - (T - FLASH - .05)/.12, 0, 1)).fix_in_frame()
seen = view.project(she["head"])
away = 4.85 - 3.2*go
view.add_effects(P.ShaderEffect("lens.slang", "Lens", reach=.6, wide=P.stops({5.2: 0, 7.6: .065}), edge=.035, alone=P.stops({5.2: 0, 6.2: 1}),
                                head=(seen[0], seen[1]), metre=18.8/away))

s.add(*everything, gas, low, spill, back, sky, plate, photo, white)
s.play(P.Act(she, HER, blinks=(WAKES + 2.27,)), P.Act(he, HIS), *acts, P.Wait(8),
       *(m.alive.animate(run_time=0).set_value(0).at(FLASH) for m in (he, *men)))
if __name__ == "__main__":
    P.run(s)
