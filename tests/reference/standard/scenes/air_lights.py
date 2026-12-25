"""Light in the air over a scene that lamps light: two cones that cross, a halo in and before them, solids that glow."""
import palladion as P
from palladion.core import Light

scene = P.Scene(fps=60, background="#0c1018")
floor = P.Box(16, 9, .1, color="#5a606b").shift(.05 * P.IN)
wall = P.Box(16, .2, 7, color="#6d7480").move_to((0, 2.6, 3.4))
moon, sky = Light(kind="directional", color="#c8d4ff", casts_shadows=True), Light(kind="sky", color="#46597c", casts_shadows=True)
moon.translation, sky.illuminance = (-4, -6, 7), .5
scene.add(floor, wall, P.Mobject(moon.aim((0, 0, 0), illuminance=1.2)), P.Mobject(sky))

for a, b, color in (((-2.3, .5, 4.1), (1.5, .5, 0), "#ffc27a"), ((2.3, -.2, 4.1), (-1.5, -.2, 0), "#6aa6ff")):
    scene.add(P.Sphere(a, .14, color=color, casts_shadows=False, glow=P.Glow(white=1, size=.6)), P.LightCone(a, b, radius=1.1, color=color, strength=.35))
scene.add(P.Halo((0, .1, 2), 1.5, "#ffe9c4", strength=1))
scene.add(P.Sphere((0, .1, .55), .55, color="#d8d3c8", roughness=.6),
          P.Sphere((-3, -.8, .6), .6, color="#e0506a", glow=True),
          P.Box(1, 1, 1, color="#3fa37c", glow=P.Glow(size=.5)).move_to((3, -.9, .5)))
scene.camera.set(look_at=(0, 0, 2.05), distance=12.5, azimuth=-90 * P.DEGREES, elevation=9 * P.DEGREES)
scene.wait(.5)
P.run(scene)
