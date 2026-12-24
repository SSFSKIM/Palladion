"""A girl drawn in code waves: the authoring page's first script, as an author writes it."""
import palladion as P
from palladion.rig.acting import Act
from palladion.rig.figure import Limb, Rig

COAT, SKIN, NAVY, HAIR = "#d8573c", "#f2c3a0", "#27304f", "#3a2030"

girl = Rig(
    joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.8),
            "shoulder": (.4, 3.0), "elbow": (.8, 2.4), "hand": (.95, 1.7),
            "hip": (.2, 1.8), "knee": (.24, 1.0), "foot": (.22, .12)},
    chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"},
    sides=("arm", "leg"))

for side in ("left", "right"):
    girl.add(Limb(width=(.34, .27, .2), color=NAVY), on=f"{side} leg")
    girl.add(Limb(width=(.28, .23, .17), color=COAT), on=f"{side} arm")
    girl.add(P.Circle(.13, color=SKIN, fill_opacity=1, stroke_width=0).move_to(girl[f"{side} hand"]), on=f"{side} hand")
girl.add(Limb(width=(.85, .75, .3), color=COAT), on="body")
hair = P.Circle(.58, color=HAIR, fill_opacity=1, stroke_width=0).move_to((0, 4.02, 0))
girl.add(hair, P.Circle(.5, color=SKIN, fill_opacity=1, stroke_width=0).move_to((0, 3.9, 0)), on="head")

UP = girl.pose({"right shoulder": 115 * P.DEGREES, "right elbow": 50 * P.DEGREES, "body": -5 * P.DEGREES})
OUT = UP | {"right elbow": 15 * P.DEGREES, "head": 6 * P.DEGREES}

scene = P.Scene(fps=30, background="#f3e6cf")
girl.shift(2.4 * P.DOWN)
scene.add(girl)
scene.play(Act(girl, {.5: UP, .8: OUT, 1.1: UP, 1.4: OUT, 2.1: girl.rest}))
scene.wait(.5)

if __name__ == "__main__":
    P.run(scene)
