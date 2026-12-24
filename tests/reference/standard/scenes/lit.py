"""Flat drawings under two lamps, one of which moves (the guide's plant). GRAIN=0 gives the light clean borders."""
import os

import palladion as P

scene = P.Scene()
night = P.FullScreenRectangle(fill_color="#241c33", fill_opacity=1, stroke_width=0)
candle = P.Dot((-2.4, 2.2, 0), radius=.1, color="#fff2c0", glow=True)
pot = P.RoundedRectangle(corner_radius=.9, width=2.6, height=2.2, fill_color="#3f8f86", fill_opacity=1, stroke_width=0).shift(.8 * P.DOWN)
rim = P.RoundedRectangle(corner_radius=.22, width=2, height=.45, fill_color="#d9d2c0", fill_opacity=1, stroke_width=0).next_to(pot, P.UP, buff=-.2)
leaves = P.VGroup(*(P.Ellipse(width=.5, height=1.7, fill_color=c, fill_opacity=1, stroke_width=0).rotate(a).move_to((x, 1.5, 0))
                    for c, a, x in (("#4f7d3a", .5, -.45), ("#6fa04a", -.4, .4))))
plant = P.VGroup(leaves, pot, rim)
plant.set_light(P.Lamp(candle, front=1.4, reach=4), P.Lamp(direction=(.8, .5, .3), color="#5989ff"),
                **({} if float(os.environ.get("GRAIN", 1)) else {"grain": 0, "brush": 0}))
scene.add(night, plant, candle)
scene.play(candle.animate.shift(4.8 * P.RIGHT), run_time=2)
scene.play(plant.light.more.animate.set_value(.3))
P.run(scene)
