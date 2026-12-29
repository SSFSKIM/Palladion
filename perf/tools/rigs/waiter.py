"""A waiter's tray with a cup and a candle on it, both attached to it: the cup tips with the tray, the candle, `upright`, stays as it stands. A guest takes
the cup, which no longer minds the tray, moves it in the hand by a line of the script, and puts it back, where it tips with the tray again. A development scene."""
import palladion as P

from people import INK, L, R, a_cup, a_tray, person

scene = P.Scene(fps=24, background="#efe3d0")
scene.camera.frame.set(width=8.4).move_to((-.15, 2.25, 0))
floor = P.Rectangle(width=14, height=1.6, fill_color="#c9a987", fill_opacity=1, stroke_width=0).move_to((0, -.75, 0))
waiter, guest = person("#3a4a6b", "#22293a", "#e9b48f", "#4a2f22", 1.3), person("#b4543c", "#5b4a52", "#f0c6a4", "#c98a3a", -1.9)
table = P.VGroup(P.Rectangle(width=1.7, height=.09, fill_color="#7c5236", fill_opacity=1, stroke_width=0).move_to((-.1, 1.85, 0)),
                 P.Rectangle(width=.12, height=1.81, fill_color="#68432b", fill_opacity=1, stroke_width=0).move_to((-.1, .905, 0)))
tray = a_tray().move_to((-.1, 1.97, 0))
top = 1.965
cup = a_cup().shift((-.35, top, 0))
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
