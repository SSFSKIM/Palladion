"""A woman in a long dress and a man in shirt and trousers walk, run, sit down and get up, each body one drawing. What hangs below her hips
hangs from them and lies on her legs; his shirt ends at his belt. Nothing is said of either. A development scene."""
import os
from pathlib import Path  # noqa: F401

import palladion as P

D, INK = P.DEGREES, "#2b2330"
WHO = os.environ.get("WHO", "dress")


def curve(points, **kw):
    """A closed outline through places, smooth but for corners: those given with a third number."""
    pts, runs, run = [*points, points[0]], [], []
    for p in pts:
        run.append((p[0], p[1], 0))
        if len(p) > 2 and len(run) > 1:
            runs.append(run)
            run = [run[-1]]
    if len(run) > 1:
        runs.append(run)
    shape = P.VMobject(**kw)
    for i, r in enumerate(runs):
        part = P.VMobject().set_points_smoothly(r)
        shape.append_points(part.points) if i else shape.set_points(part.points)
    return shape


def line(*points, width=4, color=INK, opacity=1):
    return P.VMobject(stroke_color=color, stroke_width=width, stroke_opacity=opacity, fill_opacity=0).set_points_smoothly([(x, y, 0) for x, y in points])


PLACES = {"hips": (0, 1.95), "chest": (.02, 2.62), "neck": (0, 3.14), "head": (.06, 3.36), "shoulder": (-.01, 2.95), "elbow": (-.07, 2.38), "hand": (.05, 1.84),
          "hip": (0, 1.9), "knee": (.03, 1.05), "foot": (-.05, .16), "toe": (.17, .07)}
CHAINS = {"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot toe"}


def head(hair):
    face = P.Circle(.37, fill_color="#f0b98f", fill_opacity=1, stroke_color=INK, stroke_width=4).move_to((.1, 3.62, 0))
    nose = curve([(.44, 3.66), (.56, 3.56), (.43, 3.5)], fill_color="#f0b98f", fill_opacity=1, stroke_width=0)
    marks = P.VGroup(line((.44, 3.67), (.56, 3.56), (.43, 3.5)), P.Dot((.3, 3.68, 0), radius=.035, color=INK), line((.3, 3.42), (.36, 3.4), (.4, 3.43), width=4))
    return P.VGroup(P.Rectangle(width=.2, height=.45, fill_color="#f0b98f", fill_opacity=1, stroke_width=0).move_to((.0, 3.24, 0)), face, nose, marks, hair)


def limbs(r, sleeve, trouser, shoe, far=.28):
    dim = lambda c: P.interpolate_color(c, "#241a38", far)  # noqa: E731
    for side, dark in (("left", dim), ("right", lambda c: c)):
        leg = P.VGroup(curve([(-.2, 1.98, 0), (.2, 1.98, 0), (.17, 1.05), (.11, .3), (.1, .16, 0), (-.13, .16, 0), (-.13, .4), (-.16, 1.0)], fill_color=dark(trouser), fill_opacity=1, stroke_color=INK, stroke_width=4),
                       curve([(-.15, .2, 0), (.1, .22, 0), (.3, .1), (.33, 0, 0), (-.15, 0, 0)], fill_color=dark(shoe), fill_opacity=1, stroke_color=INK, stroke_width=4))
        r.add(leg, on=f"{side} leg")
    return dim


def arms(r, side, color, dark=lambda c: c):
    arm = curve([(-.14, 3.02), (.0, 3.1), (.13, 3.0), (.07, 2.4), (.15, 1.95, 0), (-.03, 1.9, 0), (-.17, 2.36)], fill_color=dark(color), fill_opacity=1, stroke_color=INK, stroke_width=4)
    hand = P.Circle(.11, fill_color=dark("#f0b98f"), fill_opacity=1, stroke_color=INK, stroke_width=4).move_to((.07, 1.82, 0))
    r.add(P.VGroup(hand, arm), on=f"{side} arm")


def woman():
    r = P.Rig(joints=PLACES, chains=CHAINS, sides=("arm", "leg"), profile="right", alive=1)
    dim = limbs(r, "#2f7f86", "#e9c8a8", "#7a2f2a")
    arms(r, "left", "#2f7f86", dim)
    r.add(head(curve([(-.32, 3.5), (-.3, 3.86), (.1, 4.06), (.42, 3.86), (.2, 3.8), (.05, 3.62), (-.1, 3.3), (-.42, 3.2)], fill_color="#6b2f22", fill_opacity=1, stroke_color=INK, stroke_width=4)), on="head")
    gown = curve([(-.16, 3.14, 0), (.14, 3.12, 0), (.24, 2.8), (.27, 2.6), (.19, 2.26), (.3, 1.9), (.62, 1.0), (.86, .3, 0), (.3, .22), (-.3, .22), (-.9, .3, 0), (-.7, 1.0), (-.36, 1.85), (-.2, 2.26), (-.26, 2.7)],
                 fill_color="#2f7f86", fill_opacity=1, stroke_color=INK, stroke_width=5)
    band = curve([(-.86, .42, 0), (-.3, .34), (.3, .34), (.83, .42, 0), (.79, .56, 0), (.3, .48), (-.3, .48), (-.81, .56, 0)], fill_color="#f1c65b", fill_opacity=1, stroke_width=0)
    belt = curve([(-.22, 2.33, 0), (.2, 2.33, 0), (.2, 2.2, 0), (-.23, 2.2, 0)], fill_color="#f1c65b", fill_opacity=1, stroke_color=INK, stroke_width=3)
    folds = P.VGroup(line((-.12, 2.15), (-.3, 1.4), (-.5, .62)), line((.03, 2.12), (.0, 1.3), (-.05, .62)), line((.12, 2.15), (.26, 1.4), (.42, .62)))
    folds.set_stroke("#1d565c", 5)
    r.add(gown, band, folds, belt, on="body")
    arms(r, "right", "#3c97a0")
    return r


def man():
    r = P.Rig(joints=PLACES, chains=CHAINS, sides=("arm", "leg"), profile="right", alive=1)
    dim = limbs(r, "#e8e1d2", "#4a4f6b", "#3b2a26")
    arms(r, "left", "#e8e1d2", dim)
    r.add(head(curve([(-.28, 3.6), (-.24, 3.92), (.12, 4.04), (.44, 3.84), (.1, 3.8), (-.06, 3.6), (-.2, 3.42)], fill_color="#3a2b2b", fill_opacity=1, stroke_color=INK, stroke_width=4)), on="head")
    seat = curve([(-.24, 2.2, 0), (.24, 2.2, 0), (.26, 1.8), (0, 1.7), (-.28, 1.8)], fill_color="#4a4f6b", fill_opacity=1, stroke_color=INK, stroke_width=4)
    shirt = curve([(-.17, 3.14, 0), (.14, 3.12, 0), (.3, 2.8), (.3, 2.5), (.26, 2.12, 0), (-.26, 2.12, 0), (-.27, 2.5), (-.28, 2.8)], fill_color="#e8e1d2", fill_opacity=1, stroke_color=INK, stroke_width=4)
    r.add(seat, shirt, *(P.Dot((.17, y, 0), radius=.03, color=INK) for y in (2.9, 2.65, 2.4)), on="body")
    arms(r, "right", "#f4efe4")
    return r


scene = P.Scene(fps=24, background="#f3ead8")
who = (woman if WHO == "dress" else man)().shift((-5, -2.6, 0))
bench = P.Rectangle(width=1.5, height=1.02, fill_color="#b98a5a", fill_opacity=1, stroke_color=INK, stroke_width=4).move_to((3.05, -2.09, 0))
scene.add(P.Rectangle(width=60, height=2.0, fill_color="#d9c7a3", fill_opacity=1, stroke_width=0).move_to((0, -3.6, 0)), bench, who)
SIT = {"hips": {"shift": (-.22, -.66), "turn": 3 * D}, "chest": -2 * D, "right hand": {"at": who["right knee"]}, "left hand": {"at": who["left knee"]}}
scene.play(P.Walk(who, by=3.6, mood="happy"))
scene.play(P.Walk(who, by=4.6, mood="run", stand="easy"))
scene.wait(.3)
scene.play(P.Act(who, {.35: {"hips": {"shift": (-.03, -.1), "turn": -14 * D}, "chest": -10 * D}, .8: {"hips": {"shift": (-.2, -.64), "turn": -8 * D}, "chest": -4 * D}, 1.2: {"hips": {"shift": (-.22, -.66), "turn": 3 * D}, "chest": 0}}))
scene.wait(.8)
scene.play(P.Act(who, {.4: {"hips": {"shift": (-.1, -.5), "turn": -26 * D}, "chest": -14 * D}, .9: who.rest.only("body")}))
scene.play(P.Act(who, {.5: {"hips": {"turn": -48 * D}, "chest": -22 * D}, 1.2: {"hips": {"turn": -48 * D}, "chest": -22 * D}, 1.8: who.rest.only("body")}))
scene.wait(.4)

if __name__ == "__main__":
    P.run(scene)
