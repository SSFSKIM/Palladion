"""A mother and a child take each other's hand, walk and let go; the child reaches for a balloon, and she has hold of its wrist and brings it down. A development scene."""
import palladion as P

from people import INK, L, R, person

scene = P.Scene(fps=24, background="#e6ecdf")
scene.camera.frame.set(width=8.4).move_to((.2, 2.25, 0))
ground = P.Rectangle(width=16, height=1.6, fill_color="#a9bd8f", fill_opacity=1, stroke_width=0).move_to((0, -.75, 0))
mom = person("#7a4a78", "#3a3350", "#eebb98", "#5a3222", -1.7, mittens=True)
kid = person("#e0a030", "#446688", "#f3c8a8", "#8a5a2a", -.1, tall=.7, mittens=True)
balloon = P.VGroup(P.Line((.78, 2.95, 0), (.78, 2.35, 0), stroke_color=INK, stroke_width=2), P.Ellipse(width=.5, height=.62, fill_color="#d8463a", fill_opacity=1, stroke_width=0).move_to((.78, 3.25, 0)))
scene.add(ground, balloon, mom, kid)

scene.play(P.Act(mom, {1.0: {L: {"joins": kid[R]}}}), P.Act(kid, {1.0: {R: {"joins": mom[L]}}}))
scene.play(P.Walk(mom, by=1.6), P.Walk(kid, by=1.6))
scene.wait(.3)
scene.play(P.Act(kid, {.7: {R: {"at": (.86, 2.4)}, "head": .15}}), P.Act(mom, {.7: {L: {"at": None}, "head": -.12}}))
scene.play(P.Act(mom, {.6: {L: {"at": kid["right wrist"], "hold": 1}}}))
scene.play(P.Act(kid, {.7: {R: {"at": (.62, 1.95)}, "head": 0}, 1.4: {R: {"at": (1.0, 1.5)}}}))
scene.wait(.5)
