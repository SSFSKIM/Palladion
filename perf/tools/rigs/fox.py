"""A fox crouches, leaps and lands; tail and ears come after: the authoring page's third script, its fox drawn here."""
import palladion as P
from palladion.rig.acting import Act
from palladion.rig.figure import Limb, Rig
from palladion.rig.spring import Spring

RED, DARK, CREAM = "#d9692f", "#6b2f1c", "#f6e3cc"
flat = dict(fill_opacity=1, stroke_width=0)
D = P.DEGREES

fox = Rig(profile="right",
          joints={"hips": (0, 1.1), "chest": (1.5, 1.2), "neck": (2.0, 1.6), "head": (2.35, 2.0),
                  "t1": (-.45, 1.25), "t2": (-.95, 1.15), "t3": (-1.45, 1.0), "t4": (-1.9, 1.0),
                  "ear1": (2.25, 2.35), "ear2": (2.15, 2.8), "arm": (1.45, 1.0), "wrist": (1.4, .5), "paw": (1.5, .06),
                  "hip": (.05, 1.0), "hock": (-.2, .5), "foot": (.05, .06)},
          chains={"back": "hips chest neck head", "tail": "hips t1 t2 t3 t4", "ear": "head ear1 ear2",
                  "foreleg": "chest arm wrist paw", "leg": "hips hip hock foot"}, sides=("foreleg", "leg"),
          loose={"tail": Spring(1.7, .22, weight=.15, inertia=1.3), "ear": Spring(5, .35, weight=0, bend=.8)})
for side, tint in (("left", DARK), ("right", RED)):
    if side == "right":
        fox.add(Limb(width=(.2, .5, .62, .5, .06), color=RED), on="tail")
        fox.add(Limb(width=(.85, .95, .7, .5), color=RED), on="back")
    fox.add(Limb(width=(.5, .22, .16), color=tint), on=f"{side} leg")
    fox.add(Limb(width=(.34, .2, .16), color=tint), on=f"{side} foreleg")
fox.add(P.Ellipse(width=1.0, height=.8, color=RED, **flat).move_to((2.45, 2.05, 0)), P.Polygon((2.6, 1.75, 0), (3.2, 1.85, 0), (2.75, 2.25, 0), color=CREAM, **flat),
        P.Circle(.07, color=DARK, **flat).move_to((3.18, 1.88, 0)), P.Circle(.06, color=DARK, **flat).move_to((2.62, 2.15, 0)), on="head")
fox.add(Limb(width=(.4, .3, .04), color=DARK), on="ear")

CROUCH = fox.pose({"back": -14 * D, "neck": 16 * D, "right hip": 35 * D, "left hip": 35 * D, "right hock": -60 * D, "left hock": -60 * D, "right arm": -30 * D,
                   "left arm": -30 * D, "right wrist": 45 * D, "left wrist": 45 * D})
LEAP = fox.pose({"back": 16 * D, "right hip": -55 * D, "left hip": -45 * D, "right arm": 65 * D, "left arm": 50 * D, "right wrist": 10 * D})
LAND = fox.pose({"back": -22 * D, "right hip": 40 * D, "left hip": 50 * D, "right arm": 25 * D, "left arm": 15 * D})

scene = P.Scene(fps=24, background="#dfe9dc")
hill = P.Rectangle(width=16, height=1.6, color="#8fae7a", **flat).move_to((0, -3.6, 0))
fox.shift(2.8 * P.DOWN + 5 * P.LEFT)
scene.add(hill, fox)
scene.wait(.3)
scene.play(Act(fox, {.35: CROUCH, .6: LEAP, 1.05: LAND, 1.4: fox.rest}),
           fox.animate(run_time=.7, path_arc=-P.PI / 2.2).shift(6 * P.RIGHT).at(.35))
scene.wait(1.4)

if __name__ == "__main__":
    P.run(scene)
