"""The two people of `waiter.py` and `handover.py`, the cup and the tray that go from hand to hand there."""
import numpy as np

import palladion as P
from palladion.rig import Limb

INK, L, R = "#2b2233", "left hand", "right hand"


def a_hand(skin, side):
    """A mitten that hangs from the origin, its thumb to the body, as it is relaxed and as it has hold of something."""
    paint = dict(fill_color=skin, fill_opacity=1, stroke_color=INK, stroke_width=1.5)
    flat = P.VGroup(P.RoundedRectangle(width=.2, height=.34, corner_radius=.09, **paint).shift((0, -.16, 0)), P.RoundedRectangle(width=.08, height=.2, corner_radius=.035, **paint).rotate(-side * .5).shift((-side * .12, -.12, 0)))
    hold = P.VGroup(P.RoundedRectangle(width=.23, height=.25, corner_radius=.09, **paint).shift((0, -.13, 0)), P.RoundedRectangle(width=.08, height=.2, corner_radius=.035, **paint).rotate(side * 1.1).shift((-side * .01, -.13, 0)))
    return {"relaxed": flat, "hold": hold}


def person(coat, trousers, skin, hair, x, tall=1.0, mittens=False):
    who = P.Rig(joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.75), "shoulder": (.4, 3.02), "elbow": (.72, 2.4), "hand": (.86, 1.76), "hip": (.2, 1.8), "knee": (.23, 1.0), "foot": (.22, .12)},
                chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"), alive=1)
    line = dict(stroke_color=INK, stroke_width=2.5)
    for side, s in (("left", 1), ("right", -1)):
        who.add(P.Ellipse(width=.42, height=.2, fill_color=INK, fill_opacity=1, stroke_width=0).move_to((s * .3, .07, 0)), on=f"{side} foot")
        who.add(Limb(width=(.36, .3, .22), color=trousers, key=f"{side} trouser {x}"), on=f"{side} leg")
    who.add(Limb(width=(.92, .86, .3), color=coat, key=f"coat {x}"), on="body")
    who.add(P.Polygon((-.13, 3.2, 0), (.13, 3.2, 0), (0, 2.75, 0), fill_color="#f4efe6", fill_opacity=1, stroke_width=0), on="chest")
    face = P.VGroup(P.Ellipse(width=.74, height=.86, fill_color=skin, fill_opacity=1, stroke_width=0).move_to((0, 3.85, 0)),
                    P.ArcBetweenPoints((.4, 3.9, 0), (-.4, 3.9, 0), angle=2.9, fill_color=hair, fill_opacity=1, stroke_width=0),
                    *(P.Dot((k * .14, 3.84, 0), radius=.035, color=INK) for k in (-1, 1)), P.ArcBetweenPoints((-.11, 3.66, 0), (.11, 3.66, 0), angle=1.0, **line))
    who.add(face, on="head", name="face")
    for side, s in (("left", 1), ("right", -1)):
        who.add(Limb(width=(.28, .24, .19), color=coat, key=f"{side} sleeve {x}"), on=f"{side} arm")
        if mittens:
            at = who[f"{side} hand"].get_center()
            drawn = {k: v.shift(at) for k, v in a_hand(skin, s).items()}
            who.add(P.Drawings(drawn), on=f"{side} hand", name=f"{side} hand")
            who.hand(f"{side} hand", palm=at + (0, -.15, 0), over={k: v[1] for k, v in drawn.items()}, holds="hold")
            continue
        who.add(P.Circle(.12, fill_color=skin, fill_opacity=1, stroke_width=0).move_to(who[f"{side} hand"]), on=f"{side} hand")
    return who.scale(tall, about_point=(0, 0, 0)).shift((x, 0, 0))


def a_cup():
    """Its foot at the origin."""
    return P.VGroup(P.Polygon((-.14, .3, 0), (.14, .3, 0), (.1, 0, 0), (-.1, 0, 0), fill_color="#f7f4ee", fill_opacity=1, stroke_color=INK, stroke_width=2, key="cup"),
                    P.Rectangle(width=.25, height=.07, fill_color="#c0392b", fill_opacity=1, stroke_width=0).move_to((0, .22, 0)),
                    P.Arc(radius=.08, start_angle=np.pi / 2, angle=np.pi, stroke_color=INK, stroke_width=3).move_to((-.165, .16, 0)))


def a_tray():
    return P.VGroup(P.RoundedRectangle(width=1.3, height=.07, corner_radius=.03, fill_color="#9aa7b4", fill_opacity=1, stroke_width=0, key="tray"),
                    *(P.RoundedRectangle(width=.05, height=.15, corner_radius=.02, fill_color="#7f8c9a", fill_opacity=1, stroke_width=0).shift((k * .64, .05, 0)) for k in (-1, 1)))
