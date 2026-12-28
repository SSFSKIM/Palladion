"""A cup is taken off a tray that is on its way and handed on, all in one group that goes by a rate of its own: the hand closes on the cup where that rate has
brought the tray by then, and the cup goes from hand to hand without a jump. A development scene."""
import palladion as P

from people import L, R, a_cup, a_tray, person

scene = P.Scene(fps=24, background="#efe3d0")
scene.camera.frame.set(width=8.4).move_to((-.3, 2.25, 0))
floor = P.Rectangle(width=14, height=1.6, fill_color="#c9a987", fill_opacity=1, stroke_width=0).move_to((0, -.75, 0))
waiter, guest = person("#3a4a6b", "#22293a", "#e9b48f", "#4a2f22", 1.15), person("#b4543c", "#5b4a52", "#f0c6a4", "#c98a3a", -1.75)
table = P.VGroup(P.Rectangle(width=2.0, height=.09, fill_color="#7c5236", fill_opacity=1, stroke_width=0).move_to((-.3, 1.95, 0)),
                 P.Rectangle(width=.12, height=1.9, fill_color="#68432b", fill_opacity=1, stroke_width=0).move_to((-.3, .95, 0)))
tray = a_tray().scale(.7).move_to((.3, 2.05, 0))
cup = a_cup().shift((.3, 2.045, 0))
scene.add(floor, waiter, guest, table, tray, cup)
cup.attach_to(tray)

scene.play(P.AnimationGroup(
    tray.animate(run_time=2.8, rate_func=P.linear).shift((-1.2, 0, 0)),
    P.Act(guest, {1.4: {L: {"at": cup, "holds": cup}}, 2.2: {L: {"at": (-.45, 2.85)}}, 3.0: {L: {"at": (-.45, 2.85)}}, 3.9: {L: {"at": None}}}),
    P.Act(waiter, {3.0: {R: {"at": cup, "holds": cup}}, 3.8: {R: {"at": (.25, 2.95)}}}),
    rate_func=P.smooth))
scene.wait(.4)
scene.play(cup.animate(run_time=.6).rotate(-.5))  # tipped in the waiter's hand, once and by this much
scene.wait(.5)
