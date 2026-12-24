"""Fills that end softly, in one place more than in another, and a wash (the guide's still life). GRAIN=0 leaves the
grain out: the engine reads it once a pixel, so single pixels of it are no measure."""
import os

import palladion as P

g = float(os.environ.get("GRAIN", 1))
scene = P.Scene()
paper = P.FullScreenRectangle(fill_color="#efe3cc", fill_opacity=1, stroke_width=0)
plain = {"fill_opacity": 1, "stroke_width": 0}
wall = P.Rectangle(width=11, height=5.6, fill_color="#c8d5cf", **plain).set_edge(1.1, grain=.8 * g)
table = P.Rectangle(width=12, height=2, fill_color="#d9b48f", **plain).shift(2.3 * P.DOWN).set_edge([(P.UP, .05), (P.DOWN, .9)], grain=.8 * g)
pear = P.Union(P.Circle(1.3).shift(.5 * P.DOWN), P.Circle(.75).shift(1.1 * P.UP), inner_radius=1, fill_color="#d8b345", **plain)
dark = P.Difference(pear, P.Circle(1.75).shift(.75 * P.UR), fill_color="#8a4f2a", fill_opacity=.75, stroke_width=0)
dark.set_edge([(P.LEFT, .1), (P.UR, 1), (P.DOWN, .5)])
blush = P.Ellipse(width=1.1, height=1.5, fill_color="#d9653b", fill_opacity=.6, stroke_width=0).shift(.35 * P.DOWN + .3 * P.RIGHT)
blush.set_edge(.9, grain=.5 * g)
fruit = P.Layer(pear, dark, blush, clip=pear.copy())
foot = P.Dot((-.4, -1.75, 0), fill_opacity=0)
cast = P.Ellipse(width=4.2, height=.55, fill_color="#5d3b33", fill_opacity=.6, stroke_width=0).move_to((-1.7, -1.8, 0))
cast.set_edge([(foot, .05), (P.LEFT, .8)])
sun = P.Circle(.6, fill_color="#f0c9a0", **plain).move_to((3.6, 1.5, 0))
sun.set_edge(.5, colors={0: P.WHITE, .45: "#e59a72", .5: ("#e59a72", 0)})
ball = P.Circle(.8, fill_color=P.RadialGradient("#ffe9c9", "#d86a55", "#5a2445", focus=.32 * P.UL, grain=.5 * g), **plain).move_to((3.4, -1.2, 0))
scene.add(paper, wall, sun, table, foot, cast, ball, fruit)
scene.play(dark.edge.soft.animate.set_value(.4), cast.edge.soft.animate.set_value(1.5), ball.animate.shift(P.RIGHT))
P.run(scene)
