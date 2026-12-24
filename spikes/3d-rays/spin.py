"""The polished wheel of C5-cinematic-3d's clock, turning DEGREES while a shutter of 180 is open: python3 spin.py --out DIR"""
import os
import palladion as P
turn = float(os.environ["DEGREES"])
scene = P.Scene(fps=24)
wheel = P.Group(P.Box(6, .6, .2, bevel=.05, color="#c8c8cc", metalness=1, roughness=.15), P.Cylinder(radius=.3, height=.5, color="#23388a", metalness=1, roughness=.2).shift(2.7*P.RIGHT + .3*P.OUT), P.Torus(3.3, .15, color="#e0b060", metalness=1, roughness=.2))
scene.camera.set(look_at=P.ORIGIN, distance=14, elevation=30*P.DEGREES)
scene.add(wheel)
scene.play(P.Rotating(wheel, turn / 7.5 * P.TAU, axis=P.OUT, about_point=P.ORIGIN), run_time=1, rate_func=P.linear)
P.run(scene)
