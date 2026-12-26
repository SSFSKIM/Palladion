"""A night nurse comes into the kitchen for tea, and a heron is standing in the door. Four shots of one scene."""
import palladion as P
from palladion.core import Light

D = P.DEGREES
TOP = .74
scene = P.Scene(fps=24, background="#0d1420")
view = scene.camera
nurse, heron = P.Figure(P.project["nurse"]), P.Figure(P.project["heron"])
kettle = P.Model(P.project["kettle"])

floor = P.Box(7, 6, .1, color="#6a5a48", roughness=.7).move_to((0, 0, -.05))
back = P.Box(7, .1, 3, color="#7d8f86", roughness=.95).move_to((0, 1.6, 1.5))
side = [P.Box(.1, 1.3, 3, color="#7d8f86", roughness=.95).move_to((2.4, y, 1.5)) for y in (.95, -2.1)] + [P.Box(.1, 1.75, .9, color="#7d8f86", roughness=.95).move_to((2.4, -.575, 2.55))]
board = P.Box(1.5, .62, .04, bevel=.008, color="#8a6238", roughness=.55).move_to((-.5, .75, TOP - .02))
legs = [P.Box(.06, .06, TOP - .04, color="#6b4a2a", roughness=.7).move_to((-.5 + x, .75 + y, (TOP - .04)/2)) for x in (-.68, .68) for y in (-.25, .25)]
mug = P.Cylinder(radius=.042, height=.09, color="#e9e2d2", roughness=.35).move_to((-.86, .66, TOP + .045))
kettle.shift((-.42, .72, TOP))
nurse.rotate(90*D, axis=P.OUT).shift((-2.3, -.05, 0))
heron.rotate(-90*D, axis=P.OUT).shift((2.15, -.55, 0))


def lamp(at, aim, lux, color, size):
    light = Light(kind="rectangle", size=size, casts_shadows=True)
    light.translation, light.color = at, color
    return P.Mobject(light.aim(aim, illuminance=lux))


lights = [lamp((-.3, -.2, 2.7), (-.4, .2, .9), 7, "#ffcf96", (.45, .45)),          # the lamp over the table
          lamp((4.2, -1.6, 2.6), (1.6, -.5, .6), 6, "#9db8f0", (1.2, 1.2)),        # the moon, in at the door behind the bird
          lamp((-1.6, -3.0, 2.2), (0, 0, 1.0), 1.6, "#c9d2e6", (1.6, 1.2)),
          P.Mobject(Light(kind="fill", color="#3b4250"))]

sees, looks, goes = 3.6, 4.1, 6.4
WIDE = dict(look_at=(0, .1, .95), distance=5.4, azimuth=-92*D, elevation=7*D, fov=30*D)
HAND = dict(look_at=(-.42, .55, .95), distance=1.9, azimuth=-62*D, elevation=12*D, fov=24*D)
FACE = dict(look_at=(-.42, .12, 1.52), distance=1.7, azimuth=-38*D, elevation=2*D, fov=20*D)
BIRD = dict(look_at=(2.0, -.55, .62), distance=2.3, azimuth=-150*D, elevation=4*D, fov=24*D)


def cut(at, shot):
    return view.animate(run_time=0).set(**shot).at(at)


view.set(**WIDE)
scene.add(floor, back, *side, board, *legs, mug, kettle, nurse, heron, *lights)
scene.play(P.Wait(9), P.Walk(nurse, to=(-.42, .12), facing=kettle),
           P.Act(nurse, {0: {"gaze": kettle},
                         sees - .5: {"right hand": {"at": kettle, "by": (0, 0, .13), "palm": "down", "hold": .8}},
                         looks: {"gaze": {"at": heron["head"], "head": .8}},
                         looks + .7: {"chest": {"nod": .05}, "brows": "up"},
                         goes: {"gaze": {"at": heron["head"], "head": .8}, "head": {"tilt": .15}}, goes + 1.6: {"breath": 0}}),
           P.Act(heron, {0: {"gaze": mug}, sees: {"gaze": {"at": nurse["head"], "head": .9}}, goes: {"head": {"tilt": .3}}, goes + 1.6: {"breath": 0}}),
           cut(2.6, HAND), cut(looks + .1, FACE), cut(5.2, BIRD), cut(goes + .1, WIDE))
if __name__ == "__main__":
    P.run(scene)
