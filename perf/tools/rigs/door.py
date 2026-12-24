"""She walks to the door, takes the handle, opens it and goes: the authoring page's second script."""
import palladion as P
from palladion.rig.acting import Act, Walk
from palladion.rig.figure import Limb, Rig

COAT, SKIN, NAVY, HAIR = "#d8573c", "#f2c3a0", "#27304f", "#3a2030"
flat = dict(fill_opacity=1, stroke_width=0)

girl = Rig(
    joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.8),
            "shoulder": (.4, 3.0), "elbow": (.8, 2.4), "hand": (.95, 1.7),
            "hip": (.2, 1.8), "knee": (.24, 1.0), "foot": (.22, .12)},
    chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"},
    sides=("arm", "leg"))
for side in ("left", "right"):
    girl.add(Limb(width=(.36, .28, .2), color=NAVY), on=f"{side} leg")
    girl.add(P.Ellipse(width=.42, height=.2, color=HAIR, **flat).move_to(girl[f"{side} foot"]).shift(.02 * P.DOWN), on=f"{side} foot")
    girl.add(Limb(width=(.28, .23, .17), color=COAT), on=f"{side} arm")
    girl.add(P.Circle(.13, color=SKIN, **flat).move_to(girl[f"{side} hand"]), on=f"{side} hand")
girl.add(Limb(width=(.85, .75, .3), color=COAT), on="body")
girl.add(P.Circle(.58, color=HAIR, **flat).move_to((0, 4.02, 0)), P.Circle(.5, color=SKIN, **flat).move_to((0, 3.9, 0)), on="head")

scene = P.Scene(fps=24, background="#f3e6cf")
floor = P.Rectangle(width=16, height=1.2, color="#cfae86", **flat).move_to((0, -3.4, 0))
door = P.VGroup(P.Rectangle(width=1.7, height=4.6, color="#8a5a44", **flat), P.Circle(.1, color="#f0c040", **flat).shift(.6 * P.LEFT))
door.move_to((3.4, -.5, 0))
handle = door[1]
girl.scale(.95, about_point=P.ORIGIN).shift(2.8 * P.DOWN + 5 * P.LEFT)
scene.add(floor, door, girl)

scene.play(Walk(girl, to=door.get_left() + .75 * P.LEFT))
scene.play(girl["left hand"].animate.reach(handle.live.get_center()))
scene.play(P.Rotate(door, -25 * P.DEGREES, about_point=door.get_corner(P.DR)))
scene.play(girl["left hand"].animate.release(), Walk(girl, by=-3.5, mood="tired"))
scene.wait(.3)

if __name__ == "__main__":
    P.run(scene)
