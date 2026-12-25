"""Rain has caught a star, and shows it to Seed. Four shots of one scene."""
import palladion as P
from palladion.core import Light

D = P.DEGREES
VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", settings={"stability": "0.35", "style": "0.35", "speed": "0.9"})   # hushed
RAIN_V, SEED_V = {**VOICE, "voice": "EXAVITQu4vr4xnSDxMaL"}, {**VOICE, "voice": "TX3LPaxmHKxFdv7VOQHJ"}
scene = P.Scene(fps=24, background="#12141c")
view = scene.camera
l1 = scene.narrate("star/1", "You can't tell anyone.", **RAIN_V)
l2 = scene.narrate("star/2", "Tell them what?", **SEED_V)
l3 = scene.narrate("star/3", "That I caught one.", **RAIN_V)
l4 = scene.narrate("star/4", "Is that... a star?", **SEED_V)
l5 = scene.narrate("star/5", "Only a small one.", **RAIN_V)

TABLE = .72
rain, seed = P.Figure("rain"), P.Figure("seed")
rain.rotate(62*D, axis=P.OUT).shift((-.42, 0, 0))
seed.rotate(-62*D, axis=P.OUT).shift((.42, 0, 0))
stools = [P.Cylinder(radius=.17, height=.05, color="#6b4630", roughness=.7).move_to((x, .02, .425)) for x in (-.44, .44)]
table = P.Box(.52, 1.1, .04, bevel=.008, color="#5c3820", roughness=.9).move_to((0, -.25, TABLE - .02))

lit = P.ValueTracker(.10)                                     # a little of it comes through between her fingers
HOLD = (0, -.24, .918)                                       # where she opens her hands
ball = P.Sphere(radius=.013, color="#fff3c8", glow=P.Glow(strength=1.8*lit.value + .02, size=.05, color="#ffd27a", white=.8))
star = P.Group(ball).move_to(HOLD)
ball.casts_shadows = False
def thrown(to, lux, size=.03):                               # the star is the light: on each face, and on the palm it lies in
    light = Light(kind="rectangle", size=(size, size), casts_shadows=True, color="#ffbe66")
    light.translation = HOLD
    m = P.Mobject(light.aim(to, illuminance=lux))
    light.power = light.power*lit.value
    return m
on_faces = [thrown((-.34, -.03, 1.33), 7), thrown((.34, -.03, 1.33), 6), thrown((0, -.23, .89), 34)]

at_seed, at_rain = ({"at": who["head"], "by": (0, -.28, 0), "head": .7} for who in (seed, rain))   # on our side of each other
LAP = {"palm": "down", "fingers": {"forward": 1}, "relaxed": 1}
below = (0, -.24, .90)
RAIN = {
    0: {"hips": {"at": stools[0]}, "gaze": {"at": HOLD, "head": .7}, "chest": {"nod": .14},
        "left hand": {"at": below, "with": "palm", "palm": "up", "by": (0, 0, -.03), "fingers": {"forward": 1, "in": .3}, "open": .3},
        "right hand": {"at": below, "with": "palm", "palm": "down", "by": (0, 0, .03), "fingers": {"forward": 1, "in": .3}, "open": .3}},
    l1.start - .35: {"gaze": at_seed, "brows": {"up": .3}},
    l1.cue("anyone"): {"head": {"tilt": .06}, "chest": {"nod": .22}, "brows": {"low": .5}},
    l3.start - .3: {"gaze": {"at": HOLD, "head": .5}, "mouth": {"smile": .3}, "brows": "rest"},
    l3.cue("one") + .1: {"right hand": {"at": (-.12, -.40, .86), "palm": "up", "fingers": {"forward": 1}, "open": .4}},
    l3.end + .5: {"gaze": at_seed, "mouth": {"smile": .6}, "brows": {"up": .4}},
    l4.start: {"chest": {"nod": .26}, "gaze": {"at": HOLD, "head": .6}, "right hand": {"at": (-.17, -.44, TABLE + .02), "open": 0} | LAP},
    l5.start - .4: {"gaze": {"at": HOLD, "head": .5}},
    l5.cue("small") + .1: {"gaze": at_seed, "head": {"tilt": .12}, "mouth": {"smile": .8}, "eyes": {"smile": .5}, "right shoulder": {"up": .3}, "left shoulder": {"up": .3}},
    l5.end + .5: {"right shoulder": {"up": 0}, "left shoulder": {"up": 0}},
}
SEED = {
    0: {"hips": {"at": stools[1]}, "gaze": {"at": below, "head": .6}, "right hand": {"at": (.14, -.42, TABLE + .02)} | LAP, "left hand": {"at": (.20, .02, TABLE + .02)} | LAP},
    l1.start + .15: {"gaze": at_rain},
    l1.end - .1: {"brows": {"low": .4}, "head": {"tilt": -.08}},
    l2.cue("what"): {"gaze": {"at": below, "head": .5}, "chest": {"nod": .10}},
    l3.cue("caught") + .2: {"gaze": at_rain, "brows": {"up": .4}},
    l3.cue("one") + .45: {"gaze": {"at": HOLD, "head": .7}},
    l3.end + .35: {"eyes": {"wide": 1}, "brows": {"up": 1.2}, "mouth": {"oh": .5}, "chest": {"nod": -.04}},
    l4.start - .1: {"mouth": "rest", "chest": {"nod": .28}, "left hand": {"at": (.17, -.20, .80), "palm": "in", "fingers": {"forward": .6, "in": 1, "up": .3}, "open": .4}},
    l4.cue("star"): {"gaze": at_rain, "brows": {"up": .9}},
    l5.start + .3: {"gaze": {"at": HOLD, "head": .7}, "mouth": {"smile": .5}},
    l5.end + .35: {"gaze": at_rain, "chest": {"nod": .14}, "mouth": {"smile": .8}, "eyes": {"smile": .4, "wide": 0}, "brows": {"up": .3}},
}
wall = P.Box(6, .1, 3.2, color="#34404e", roughness=.95).move_to((0, 1.6, 1.6))
sides = [P.Box(.1, 6, 3.2, color="#34404e", roughness=.95).move_to((x, -1, 1.6)) for x in (-2.2, 2.2)]
def lamp(at, aim, lux, color, size, shadows=True):
    light = Light(kind="rectangle", size=size, casts_shadows=shadows)
    light.translation, light.color = at, color
    return P.Mobject(light.aim(aim, illuminance=lux))
lights = [lamp((-1.6, 1.0, 2.2), (0, 0, 1.2), 2.6, "#7f9be8", (.6, .9)), lamp((1.6, 1.0, 2.2), (0, 0, 1.2), 2.6, "#7f9be8", (.6, .9)),
          lamp((0, -2.2, 2.2), (0, 0, 1.2), .9, "#9fb0d8", (1.2, .8)), P.Mobject(Light(kind="fill", color="#343d50")),
          rain.lamp((0, -3, 1.4), 1.5, color="#8fa8e8", looks_at=seed["head"]), seed.lamp((0, -3, 1.4), 1.2, color="#8fa8e8", looks_at=rain["head"])]   # the moon on both faces
SHOTS = {"both": dict(look_at=(0, -.05, 1.14), distance=2.6, azimuth=-90*D, elevation=5*D, fov=20*D),
         "on seed": dict(look_at=(.20, -.06, 1.16), distance=1.9, azimuth=-155*D, elevation=7*D, fov=20*D),
         "seed's face": dict(look_at=(.31, -.05, 1.12), distance=1.25, azimuth=-128*D, elevation=2*D, fov=18*D),
         "rain's face": dict(look_at=(-.27, -.06, 1.10), distance=1.25, azimuth=-52*D, elevation=2*D, fov=18*D)}
def cut(name, at):
    return view.animate(run_time=0).set(**SHOTS[name]).at(at)
view.set(**SHOTS["both"])
scene.add(wall, *sides, *stools, table, star, rain, seed, *lights, *on_faces)
scene.play(P.Sequential(P.Wait(.9), l1, P.Wait(.35), l2, P.Wait(.6), l3, P.Wait(1.5), l4, P.Wait(.7), l5, P.Wait(2.2)),
           P.Act(rain, RAIN), P.Act(seed, SEED),
           *(P.Says(rain, l) for l in (l1, l3, l5)), *(P.Says(seed, l) for l in (l2, l4)), *(P.Hears(seed, l) for l in (l1, l3, l5)), *(P.Hears(rain, l) for l in (l2, l4)),
           lit.animate(run_time=.5).set_value(1).at(l3.cue("one") + .1), lit.animate(run_time=2.5).set_value(1.4).at(l4.start),
           cut("on seed", l2.start - .25), cut("rain's face", l3.start - .35), cut("seed's face", l3.end + .1), cut("both", l5.start - .45))
if __name__ == "__main__":
    P.run(scene)
