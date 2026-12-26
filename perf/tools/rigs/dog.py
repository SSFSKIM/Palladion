"""One dog of plain limbs goes at each of the ways of going on four legs, one under another. A development scene."""
import palladion as P

COAT, DARK, FAR, INK = "#c98a4b", "#7a4a2c", "#8f5f3a", "#2b1d18"
flat = dict(fill_opacity=1, stroke_width=0)


def dog(coat=COAT, far=FAR):
    d = P.Rig(profile="right", alive=1,
              joints={"hips": (0, 1.42), "loin": (.62, 1.5), "chest": (1.25, 1.42), "neck": (1.62, 1.72), "head": (1.95, 2.12),
                      "hip": (.0, 1.28), "knee": (.16, .84), "hock": (-.2, .44), "hind paw": (-.08, .06),
                      "shoulder": (1.38, 1.3), "elbow": (1.18, .86), "wrist": (1.27, .36), "fore paw": (1.38, .06),
                      "t1": (-.35, 1.5), "t2": (-.68, 1.42), "t3": (-.98, 1.42), "ear1": (1.86, 2.3), "ear2": (1.68, 2.02)},
              chains={"back": "hips loin chest neck head", "tail": "hips t1 t2 t3", "ear": "head ear1 ear2",
                      "hindleg": ["hips", "hip", "knee", "hock", "hind paw"], "foreleg": ["chest", "shoulder", "elbow", "wrist", "fore paw"]},
              sides=("hindleg", "foreleg"), loose={"tail": P.Spring(1.8, .25, weight=.1), "ear": P.Spring(3.2, .35, weight=.6)})
    for side, tint in (("left", far), ("right", coat)):
        if side == "right":
            d.add(P.Limb(width=(.16, .2, .05), color=coat), on="tail")
            d.add(P.Limb(width=(.62, .6, .78, .5, .36), color=coat), on="back")
        d.add(P.Limb(width=(.5, .3, .15, .13), color=tint), on=f"{side} hindleg")
        d.add(P.Limb(width=(.4, .24, .15, .13), color=tint), on=f"{side} foreleg")
        for paw in ("hind", "fore"):
            d.add(P.Ellipse(width=.26, height=.14, color=tint, **flat).move_to((*d[f"{side} {paw} paw"].get_center()[:2], 0)).shift((.05, .0, 0)), on=f"{side} {paw} paw")
    d.add(P.Ellipse(width=.62, height=.5, color=coat, **flat).move_to((1.98, 2.18, 0)), P.Ellipse(width=.46, height=.26, color=coat, **flat).move_to((2.3, 2.08, 0)),
          P.Circle(.06, color=INK, **flat).move_to((2.52, 2.13, 0)), P.Circle(.045, color=INK, **flat).move_to((2.1, 2.26, 0)), on="head")
    d.add(P.Limb(width=(.12, .26, .08), color=DARK), on="ear")
    return d


scene = P.Scene(fps=24, background="#eef0e4")
WAYS = ("walk", "sneaky", "trot", "proud", "canter", "gallop")
dogs = [dog().scale(.36, about_point=P.ORIGIN).shift((-7.6 + .3 * k, 2.6 - 1.28 * k, 0)) for k in range(6)]
for k, d in enumerate(dogs):
    scene.add(P.Line((-8, 2.6 - 1.28 * k + .02, 0), (8, 2.6 - 1.28 * k + .02, 0), color="#9aa58c", stroke_width=3), d)
scene.play(*(P.Walk(d, by=by, mood=m) for d, m, by in zip(dogs, WAYS, (3.4, 1.6, 7.5, 3.6, 9, 12))))

if __name__ == "__main__":
    P.run(scene)
