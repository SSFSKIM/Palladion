"""A night nurse comes into the kitchen for tea, and a heron is standing in the door. She has a word for it. Six shots of one scene."""
import palladion as P
from palladion.core import Light

D = P.DEGREES
TOP = .74
scene = P.Scene(fps=24, background="#0d1420")
view = scene.camera
nurse, heron = P.Figure(P.project["nurse"]), P.Figure(P.project["heron"])
kettle = P.Model(P.project["kettle"])

floor = P.Box(7, 6, .1, color="#6a5a48", roughness=.7).move_to((0, 0, -.05))
back = P.Box(7, .1, 3, color="#8b9c92", roughness=.95).move_to((0, 1.6, 1.5))
side = [P.Box(.1, 1.3, 3, color="#8b9c92", roughness=.95).move_to((2.4, y, 1.5)) for y in (.95, -2.1)] + [P.Box(.1, 1.75, .9, color="#8b9c92", roughness=.95).move_to((2.4, -.575, 2.55))]
board = P.Box(1.5, .6, .04, bevel=.008, color="#8a6238", roughness=.55).move_to((-.5, -.1, TOP - .02))
legs = [P.Box(.06, .06, TOP - .04, color="#6b4a2a", roughness=.7).move_to((-.5 + x, -.1 + y, (TOP - .04)/2)) for x in (-.68, .68) for y in (-.24, .24)]
mug = P.Cylinder(radius=.042, height=.09, color="#e9e2d2", roughness=.35).move_to((-.98, -.05, TOP + .045))
kettle.shift((-.62, -.12, TOP))
nurse.rotate(90*D, axis=P.OUT).shift((-2.2, .5, 0))
heron.rotate(-90*D, axis=P.OUT).shift((2.2, -.55, 0))


def lamp(at, aim, lux, color, size):
    light = Light(kind="rectangle", size=size, casts_shadows=True)
    light.translation, light.color = at, color
    return P.Mobject(light.aim(aim, illuminance=lux))


lights = [lamp((-.7, -.5, 2.6), (-.5, .3, 1.0), 9, "#ffd3a0", (.5, .5)),           # the lamp over the table
          lamp((4.2, -1.6, 2.6), (1.6, -.5, .6), 7, "#9db8f0", (1.2, 1.2)),        # the moon, in at the door behind the bird
          lamp((1.0, -3.0, 2.0), (-.3, .3, 1.1), 2.6, "#d6dcea", (1.6, 1.2)),
          P.Mobject(Light(kind="fill", color="#474e5c"))]

there, sees, looks, goes = 2.9, 3.7, 4.2, 6.8       # she is at the table; the bird sees her, she the bird; the bird makes up its mind
WIDE = dict(look_at=(.1, .1, .92), distance=5.2, azimuth=-92*D, elevation=6*D, fov=30*D)
HAND = dict(look_at=(-.58, -.05, .98), distance=1.7, azimuth=-118*D, elevation=10*D, fov=24*D)
FACE = dict(look_at=(-.46, .45, 1.46), distance=1.75, azimuth=-52*D, elevation=1*D, fov=20*D)
BIRD = dict(look_at=(2.05, -.55, .66), distance=2.2, azimuth=-150*D, elevation=4*D, fov=24*D)


def cut(at, shot):
    return view.animate(run_time=0).set(**shot).at(at)


view.set(**WIDE)
scene.add(floor, back, *side, board, *legs, mug, kettle, nurse, heron, *lights)
scene.play(P.Wait(11.8),
           P.Walk(nurse, to=(-.5, .5), facing=(-.5, -3, 0)),
           P.Act(nurse, {0: {"gaze": kettle},
                         there + .5: {"right hand": {"at": kettle, "by": (0, .03, .12), "palm": "down", "hold": .8}},
                         looks: {"gaze": {"at": heron["head"], "head": .8}},
                         looks + .45: {"chest": {"nod": .04}, "eyes": {"wide": .55}, "brows": {"up": .6}, "jawOpen": .16},
                         goes + .9: {"head": {"tilt": .14}, "eyes": {"wide": .1}, "brows": {"up": .25}, "jawOpen": 0},
                         # "Well. You too?": the lips alone, there is no sound here
                         9.35: {"mouthPucker": .5, "jawOpen": .08}, 9.5: {"mouthPucker": 0, "jawOpen": .22}, 9.65: {"jawOpen": .03},
                         9.85: {"mouthPucker": .55, "jawOpen": .1}, 10.05: {"mouthPucker": .2, "jawOpen": .12}, 10.25: {"mouthPucker": .35, "jawOpen": .1},
                         10.5: {"mouthPucker": 0, "jawOpen": 0, "mouth": {"smile": .85}, "eyes": {"smile": .45}, "brows": {"up": .2}}}, blinks=(1.6, 3.95, 9.1, 11.0)),
           P.Act(heron, {0: {"gaze": mug}, sees: {"gaze": {"at": nurse["head"], "head": .9}}, looks + 1.6: {"head": {"tilt": .3}}, goes - .3: {"head": {"tilt": 0}}}),
           P.Walk(heron, by=.75).at(goes),
           cut(there - .2, HAND), cut(looks + .1, FACE), cut(5.4, BIRD), cut(goes - .1, WIDE), cut(9.0, FACE))
if __name__ == "__main__":
    P.run(scene)
