"""A gull beats its wings and glides, and carp wave through the water: poses gone through round and round. A development scene."""
import palladion as P

D, flat = P.DEGREES, dict(fill_opacity=1, stroke_width=0)


def gull():
    b = P.Rig(joints={"body": (0, 0), "neck": (.55, .1), "head": (.85, .18), "tail": (-.75, -.02), "shoulder": (.25, .1), "elbow": (.05, .75), "wrist": (.2, 1.45), "tip": (-.35, 2.3)},
              chains={"back": "body neck head", "rump": "body tail", "wing": ["body", "shoulder", "elbow", "wrist", "tip"]}, sides=("wing",), profile="right")
    b.add(P.Limb(width=(.62, .46, .30, .02), color="#9fb0bd"), on="left wing")
    b.add(P.Limb(width=(.42, .16), color="#f4f1ea"), on="rump")
    b.add(P.Limb(width=(.42, .40, .30), color="#f7f4ee"), on="back")
    b.add(P.Circle(.2, color="#f7f4ee", **flat).move_to((.9, .2, 0)), P.Polygon((1.05, .27, 0), (1.05, .13, 0), (1.42, .13, 0), color="#e9a13b", **flat), P.Circle(.03, color="#22262b", **flat).move_to((.97, .25, 0)), on="head")
    b.add(P.Limb(width=(.70, .52, .34, .02), color="#c9d3da"), on="right wing")
    return b


def carp(color):
    f = P.Rig(joints={"head": (0, 0), "s1": (-.45, 0), "s2": (-.9, 0), "s3": (-1.35, 0), "s4": (-1.75, 0), "fin": (-2.3, 0)}, chains={"spine": "head s1 s2 s3 s4 fin"})
    f.add(P.Limb(width=(.40, .58, .56, .40, .20, .50), color=color), on="spine")
    f.add(P.Circle(.24, color=color, **flat).move_to((.08, 0, 0)), P.Circle(.03, color="#231a16", **flat).move_to((.14, .15, 0)), P.Circle(.03, color="#231a16", **flat).move_to((.14, -.15, 0)), on="head")
    return f


scene = P.Scene(fps=24, background="#cfe0e6")
water = P.Rectangle(width=16, height=3.6, fill_color=P.LinearGradient("#5fa3a8", "#23565f"), stroke_width=0).move_to((0, -2.4, 0))
g = gull().scale(1.05).shift((-5.4, 1.2, 0))
fish = [carp(c).scale(.62 + .1 * k).shift((-3.5 - 1.8 * k, -1.5 - .8 * k, 0)) for k, c in enumerate(("#e8743b", "#f3ead9", "#d94f30"))]
scene.add(water, *fish, g)

UP = g.pose({f"{s} {j}": a * D for s in ("left", "right") for j, a in (("shoulder", 14), ("elbow", -10), ("wrist", 18))})
DOWN = g.pose({f"{s} {j}": a * D for s in ("left", "right") for j, a in (("shoulder", 128), ("elbow", 14), ("wrist", -26))})
GLIDE = g.pose({f"{s} {j}": a * D for s in ("left", "right") for j, a in (("shoulder", 62), ("elbow", -22), ("wrist", 34))})
beat = P.Act(g, {.2: DOWN, .5: UP}, times=5, overlap={"right wing": .045, "left wing": .045})
WAVE = 80 * D
swim = [P.Act(f, {.3 - .03 * k: {"spine": WAVE}, .6 - .06 * k: {"spine": -WAVE}}, times=8 + k, overlap=.085, push=0) for k, f in enumerate(fish)]
scene.play(P.Succession(beat, P.Act(g, {.35: GLIDE, 1.6: GLIDE})), g.animate(run_time=4.6, rate_func=P.linear, path_arc=-.3).shift((9.5, 1.0, 0)),
           *swim, *(f.animate(run_time=4.6, rate_func=P.linear).shift(((6.5 + k), 0, 0)) for k, f in enumerate(fish)))

if __name__ == "__main__":
    P.run(scene)
