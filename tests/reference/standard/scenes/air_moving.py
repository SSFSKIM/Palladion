"""Across glows, the shutter open: a ball that crosses before one, a rod through the middle of another, and a glow that itself moves."""
import palladion as P
from palladion.core import Light

scene = P.Scene(fps=60, background="#0c1018")
moon, sky = Light(kind="directional", color="#c8d4ff", casts_shadows=True), Light(kind="sky", color="#46597c", casts_shadows=True)
moon.translation, sky.illuminance = (-4, -6, 7), .5
scene.add(P.Box(16, 9, .1, color="#5a606b").shift(.05 * P.IN), P.Box(16, .2, 7, color="#6d7480").move_to((0, 2.6, 3.4)),
          P.Mobject(moon.aim((0, 0, 0), illuminance=1.2)), P.Mobject(sky))
scene.add(P.Halo((-1.8, .4, 2), 1.7, "#ffc27a", strength=1.5), P.Halo((2, .3, 2.2), 1.5, "#6aa6ff", strength=1.5))
ball = P.Sphere((-3.6, -.6, 1.7), .45, color="#e8e2d4")
rod = P.Cylinder(.14, 3, color="#3fa37c").move_to((.4, .3, 2))
lamp = P.Sphere((0, -.9, .8), .22, color="#e0506a", glow=P.Glow(white=1, size=.8))
scene.add(ball, rod, lamp)
scene.camera.set(look_at=(0, 0, 2.05), distance=9.5, azimuth=-90 * P.DEGREES, elevation=7 * P.DEGREES)
scene.play(ball.animate.shift(3.6 * P.RIGHT), rod.animate.shift(3.2 * P.RIGHT), lamp.animate.shift(2.4 * P.RIGHT), run_time=.2, rate_func=P.linear)
P.run(scene)
