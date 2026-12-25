"""Rain has caught a star, and shows it to Seed. Six shots of one scene."""
import palladion as P
from palladion import expr as X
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

lit = P.ValueTracker(.16)                                     # a little of it comes through between her fingers
T = X.time()
beats = 1 + .10*X.sin(2.1*T) + .04*X.sin(8.3*T + 1) + .03*X.sin(13.1*T)      # it is alive: a slow breath, and a flicker over it
HOLD = (0, -.24, .918)                                       # where she opens her hands
ball = P.Sphere(radius=.0042, color="#fff8e0", glow=P.Glow(strength=(9*lit.value + .05)*beats, size=.016, color="#ffd98a", white=1))   # a small white-hot core
star = P.Group(ball).move_to(HOLD)
def haze(k, far, size, strength, turn):                      # and light about it, more on one side than on the other, which goes slowly round
    a, c = turn*T + 2.1*k, ball.live.get_center()
    return P.Halo((c[0] + far*X.cos(a), c[1] + far*X.sin(a), c[2] + .6*far*X.sin(1.3*a + k)), radius=size*(1 + .10*X.sin(2.1*T + k)), color="#ffb84e", strength=strength*lit.value*beats)
hazes = [haze(0, 0, .065, 1.5, 0), haze(1, .011, .030, 2.0, .7), haze(2, .014, .022, 1.6, -.5), haze(3, .009, .040, 1.3, .4)]
ball.casts_shadows = False
def thrown(to, lux, size=.055):                               # the star is the light: on each face, and on the palm it lies in
    light = Light(kind="rectangle", size=(size, size), casts_shadows=True, color="#ffbe66")
    light.translation = HOLD
    m = P.Mobject(light.aim(to, illuminance=lux))
    light.power = light.power*lit.value*beats
    return m
on_faces = [thrown((-.34, -.03, 1.33), 5.5), thrown((.34, -.03, 1.33), 4.5), thrown((0, -.23, .89), 34)]

at_seed, at_rain = ({"at": who["head"], "by": (0, -.28, 0), "head": .7} for who in (seed, rain))   # on our side of each other
LAP = {"palm": "down", "fingers": {"forward": 1}, "relaxed": 1}
open_ = l3.end + .10                                         # when she begins to open her hands
sees = open_ + 2.15                                          # and when he does
RAIN = {
    0: {"hips": {"at": stools[0]}, "gaze": {"at": star, "head": .7}, "chest": {"nod": .16},
        "left hand": {"at": star, "with": "palm", "palm": "up", "by": (0, 0, -.034), "fingers": {"forward": 1, "in": .3}, "hold": .35, "holds": star},
        "right hand": {"at": star, "with": "palm", "palm": "down", "by": (0, 0, .020), "fingers": {"forward": .3, "in": 1}, "hold": .45}},
    l1.start - .35: {"gaze": at_seed, "brows": {"up": .3}},
    l1.cue("anyone"): {"head": {"tilt": .06}, "chest": {"nod": .24}, "brows": {"low": .5}},
    l3.start - .3: {"gaze": {"at": star, "head": .5}, "mouth": {"smile": .3}, "brows": "rest"},
    l3.cue("one"): {"gaze": at_seed | {"head": .4}, "brows": {"up": .4}},
    open_: {"gaze": {"at": star, "head": .5, "blink": False}, "mouth": {"smile": .5}},
    (open_, open_ + .55): {"right hand": {"by": (-.05, .03, .075), "open": .6, "hold": 0, "fingers": {"forward": .6, "in": .5, "up": .6}}},                      # the hand on top peels off
    open_ + .85: {"right hand": {"at": (-.15, -.36, .97), "by": (0, 0, 0)}},                                    # and aside, not through the light
    open_ + 1.2: {"right hand": {"at": (-.17, -.44, TABLE + .02), "open": 0, "fingers": {"forward": 1, "in": 0}} | LAP, "left hand": {"open": .5, "hold": 0}, "chest": {"nod": .20}},
    open_ + 1.45: {"gaze": at_seed | {"head": .5, "blink": False}, "mouth": {"smile": .7}, "brows": {"up": .6}},          # what does he say?
    l4.start: {"chest": {"nod": .24}},
    l5.start - .5: {"gaze": {"at": star, "head": .5}, "brows": "rest"},
    l5.cue("small") + .1: {"gaze": at_seed, "head": {"tilt": .12}, "mouth": {"smile": .6}, "right shoulder": {"up": .3}, "left shoulder": {"up": .3}},
    l5.end + .5: {"right shoulder": {"up": 0}, "left shoulder": {"up": 0}, "breath": .5},
    l5.end + 1.3: {"mouth": {"smile": 1}, "eyes": {"smile": .6}, "chest": {"nod": .28}, "breath": 0, "gaze": {"at": star, "head": .4}},
}
SEED = {
    0: {"hips": {"at": stools[1]}, "gaze": {"at": star, "head": .5}, "right hand": {"at": (.20, -.46, TABLE + .02)} | LAP, "left hand": {"at": (.24, .02, TABLE + .02)} | LAP},
    l1.start + .15: {"gaze": at_rain},
    l1.end - .1: {"head": {"tilt": .22}, "mouth": {"frown": .5}, "brows": {"up": .4}},
    l2.start - .10: {"gaze": {"at": star, "head": .3, "blink": False}},                                   # what has she there?
    l2.cue("what"): {"gaze": at_rain | {"head": .5, "blink": False}, "chest": {"nod": .10}},
    l3.end + .1: {"gaze": {"at": star, "head": .4, "blink": False}, "mouth": "rest", "brows": "rest", "head": {"tilt": 0}},
    sees: {"eyes": {"wide": .3}},
    sees + .35: {"eyes": {"wide": 1}, "brows": {"up": 1.3}},
    (sees + .4, sees + 1.0): {"mouth": {"oh": .55}, "chest": {"nod": -.03}, "breath": 1, "right shoulder": {"up": .15}, "left shoulder": {"up": .15}},
    l4.start - .1: {"mouth": "rest"},
    (l4.start, l4.end): {"chest": {"nod": .28}, "breath": 0, "right shoulder": {"up": 0}, "left shoulder": {"up": 0}},
    l4.cue("star"): {"gaze": at_rain | {"blink": False}, "brows": {"up": 1}},
    (l4.end + .1, l4.end + .7): {"mouth": {"smile": .6}},
    l5.start - .1: {"eyes": {"wide": .3}, "gaze": {"at": star, "head": .6}},
    (l5.start, l5.cue("small")): {"left hand": {"at": (.17, -.12, TABLE + .025), "with": "palm", "palm": "down", "fingers": {"forward": .6, "in": 1}, "relaxed": 1}},
    (l5.end + .1, l5.end + .8): {"left hand": {"at": star, "with": "palm", "palm": "up", "by": (.055, .02, -.075), "fingers": {"in": 1, "forward": .3}, "hold": .3}},   # his hand comes under hers
    l5.end + .55: {"gaze": at_rain, "mouth": {"smile": .8}, "eyes": {"smile": .4, "wide": 0}, "brows": {"up": .3}},
    l5.end + 1.6: {"gaze": {"at": star, "head": .5}},
}
wall = P.Box(6, .1, 3.2, color="#34404e", roughness=.95).move_to((0, 1.6, 1.6))
pane = P.Box(.9, .02, 1.0, color="#16305e", glow=P.Glow(strength=.10, size=.1, color="#2c4f9a")).move_to((-.02, 1.52, 1.62))
bars = [P.Box(w, .05, h, bevel=.006, color="#2b2430", roughness=.8).move_to((-.02 + x, 1.49, 1.62 + z)) for w, h, x, z in ((1.0, .06, 0, .52), (1.08, .07, 0, -.52), (.06, 1.05, -.48, 0), (.06, 1.05, .48, 0), (.03, 1.0, 0, 0))]
sky = [P.Sphere(radius=.003 + .002*(k % 3 == 0), color="#dfe8ff", glow=P.Glow(strength=.5, size=.012, white=.7)).move_to((-.02 + x, 1.50, 1.62 + z))
       for k, (x, z) in enumerate(((-.36, .34), (-.22, .12), (-.30, -.20), (-.10, .40), (-.08, -.05), (.10, .30), (.17, .02), (.33, .38), (.28, -.16), (.38, .14), (.09, -.33), (-.17, -.38)))]
sides = [P.Box(.1, 6, 3.2, color="#34404e", roughness=.95).move_to((x, -1, 1.6)) for x in (-2.2, 2.2)]
def lamp(at, aim, lux, color, size, shadows=True):
    light = Light(kind="rectangle", size=size, casts_shadows=shadows)
    light.translation, light.color = at, color
    return P.Mobject(light.aim(aim, illuminance=lux))
lights = [lamp((-1.6, 1.0, 2.2), (0, 0, 1.2), 2.6, "#7f9be8", (.6, .9)), lamp((1.6, 1.0, 2.2), (0, 0, 1.2), 2.6, "#7f9be8", (.6, .9)),
          lamp((0, -2.2, 2.2), (0, 0, 1.2), .9, "#9fb0d8", (1.2, .8)), P.Mobject(Light(kind="fill", color="#343d50")),
          rain.lamp((0, -3, 1.4), 2.8, color="#8fa8e8", looks_at=seed["head"]), seed.lamp((0, -3, 1.4), 1.9, color="#8fa8e8", looks_at=rain["head"])]   # the moon on both faces
SHOTS = {"both": dict(look_at=(0, -.05, 1.075), distance=2.35, azimuth=-90*D, elevation=5*D, fov=20*D),
         "on seed": dict(look_at=(.24, -.08, 1.13), distance=1.75, azimuth=-138*D, elevation=6*D, fov=20*D),
         "her hands": dict(look_at=(-.01, -.25, .885), distance=.86, azimuth=-66*D, elevation=24*D, fov=20*D),
         "seed's face": dict(look_at=(.31, -.05, 1.12), distance=1.25, azimuth=-128*D, elevation=2*D, fov=18*D),
         "rain's face": dict(look_at=(-.27, -.06, 1.10), distance=1.25, azimuth=-52*D, elevation=2*D, fov=18*D)}
def cut(name, at):
    return view.animate(run_time=0).set(**SHOTS[name]).at(at)
view.set(**SHOTS["both"])
scene.add(wall, pane, *bars, *sky, *sides, *stools, table, star, *hazes, rain, seed, *lights, *on_faces)
scene.play(P.Sequential(P.Wait(.9), l1, P.Wait(.35), l2, P.Wait(.6), l3, P.Wait(4.0), l4, P.Wait(.7), l5, P.Wait(2.8)),
           P.Act(rain, RAIN), P.Act(seed, SEED),
           *(P.Says(rain, l) for l in (l1, l3, l5)), *(P.Says(seed, l) for l in (l2, l4)), *(P.Hears(seed, l) for l in (l1, l3, l5)), *(P.Hears(rain, l) for l in (l2, l4)),
           lit.animate(run_time=(.1, None)).set_value(1).at(open_ + .05).until(open_ + .80), lit.animate(run_time=2.5).set_value(1.25).at(l4.start),
           cut("on seed", l2.start - .30), cut("rain's face", l3.start - .35), cut("her hands", open_ - .10), cut("rain's face", open_ + 1.10), cut("seed's face", sees - .05), cut("both", l5.start - .45))
if __name__ == "__main__":
    P.run(scene)
