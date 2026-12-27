"""A waiter's tray with a cup and a candle on it, both attached to it: the cup tips with the tray, the candle, `upright`, stays as it stands. A guest takes
the cup, which no longer minds the tray, moves it in the hand by a line of the script, and puts it back, where it tips with the tray again. A development scene."""
import numpy as np

import palladion as P
from palladion.rig import Limb

INK, L, R = "#2b2233", "left hand", "right hand"


def person(coat, trousers, skin, hair, x, tall=1.0):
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
        who.add(P.Circle(.12, fill_color=skin, fill_opacity=1, stroke_width=0).move_to(who[f"{side} hand"]), on=f"{side} hand")
    return who.scale(tall, about_point=(0, 0, 0)).shift((x, 0, 0))


scene = P.Scene(fps=24, background="#efe3d0")
scene.camera.frame.set(width=8.4).move_to((-.15, 2.25, 0))
floor = P.Rectangle(width=14, height=1.6, fill_color="#c9a987", fill_opacity=1, stroke_width=0).move_to((0, -.75, 0))
waiter, guest = person("#3a4a6b", "#22293a", "#e9b48f", "#4a2f22", 1.3), person("#b4543c", "#5b4a52", "#f0c6a4", "#c98a3a", -1.9)
table = P.VGroup(P.Rectangle(width=1.7, height=.09, fill_color="#7c5236", fill_opacity=1, stroke_width=0).move_to((-.1, 1.85, 0)),
                 P.Rectangle(width=.12, height=1.81, fill_color="#68432b", fill_opacity=1, stroke_width=0).move_to((-.1, .905, 0)))
tray = P.VGroup(P.RoundedRectangle(width=1.3, height=.07, corner_radius=.03, fill_color="#9aa7b4", fill_opacity=1, stroke_width=0, key="tray"),
                *(P.RoundedRectangle(width=.05, height=.15, corner_radius=.02, fill_color="#7f8c9a", fill_opacity=1, stroke_width=0).shift((k * .64, .05, 0)) for k in (-1, 1))).move_to((-.1, 1.97, 0))
top = 1.965
cup = P.VGroup(P.Polygon((-.14, .3, 0), (.14, .3, 0), (.1, 0, 0), (-.1, 0, 0), fill_color="#f7f4ee", fill_opacity=1, stroke_color=INK, stroke_width=2, key="cup"),
               P.Rectangle(width=.25, height=.07, fill_color="#c0392b", fill_opacity=1, stroke_width=0).move_to((0, .22, 0)),
               P.Arc(radius=.08, start_angle=np.pi / 2, angle=np.pi, stroke_color=INK, stroke_width=3).move_to((-.165, .16, 0))).shift((-.35, top, 0))
candle = P.VGroup(P.Rectangle(width=.1, height=.36, fill_color="#fdf6dc", fill_opacity=1, stroke_color=INK, stroke_width=2, key="candle").move_to((0, .22, 0)),
                  P.Ellipse(width=.3, height=.07, fill_color="#8a6d3b", fill_opacity=1, stroke_width=0).move_to((0, .035, 0)),
                  P.Ellipse(width=.09, height=.18, fill_color="#f5a623", fill_opacity=1, stroke_width=0).move_to((0, .5, 0))).shift((.3, top, 0))
scene.add(floor, waiter, guest, table, tray, cup, candle)
cup.attach_to(tray)
candle.attach_to(tray, upright=True)

scene.play(P.Act(waiter, {.8: {R: {"at": tray, "by": (.45, -.06), "holds": tray}}, 1.6: {R: {"at": (-.05, 2.55)}}, 2.3: {R: {"turn": .32}}, 3.1: {R: {"turn": -.3}}, 3.8: {R: {"turn": 0}}}),
           P.Act(guest, {1.6: {"head": -.12}}))
scene.play(P.Act(guest, {.8: {L: {"at": cup, "holds": cup}}, 1.5: {L: {"at": (-.8, 3.05)}}}))
scene.play(P.Act(waiter, {.6: {R: {"turn": -.3}}, 1.2: {R: {"turn": .3}}, 1.8: {R: {"turn": 0}}}))  # the cup is in the guest's hand
scene.play(cup.animate(run_time=.6).shift((0, .3, 0)))                                             # by this much, once, and the hand stays
scene.wait(.4)
scene.play(cup.animate(run_time=.6).shift((0, -.3, 0)))
scene.play(P.Act(guest, {.8: {L: {"at": tray.get_center() + (-.25, .145, 0), "holds": None}}, 1.5: {L: {"at": None}}}))
scene.play(P.Act(waiter, {.7: {R: {"turn": .32}}, 1.4: {R: {"turn": -.3}}, 2.0: {R: {"turn": 0}}, 2.6: {R: {"at": (-.1, 1.97)}}}))
scene.wait(.6)
