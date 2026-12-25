"""A mist that lies on the ground and thins above it, over a view 60 metres deep: columns, boxes and two panes of glass in it."""
import palladion as P
from palladion.core import Light

scene = P.Scene(fps=60, background="#24344c")
sun, sky = Light(kind="directional", color="#ffd9a8", casts_shadows=True), Light(kind="sky", color="#6f8fbd", casts_shadows=True)
sun.translation, sky.illuminance = (-6, -3, 5), 1
scene.add(P.Box(60, 80, .1, color="#59604f").move_to((0, 30, -.05)), P.Mobject(sun.aim((0, 0, 0), illuminance=3)), P.Mobject(sky))
for k in range(7):
    y = 1 + 7 * k
    for x in (-3.6, 3.6):
        scene.add(P.Cylinder(.35, 4.5, color="#b9ab94").move_to((x, y, 2.25)))
    scene.add(P.Box(1.3, 1.3, 1 + .5 * k, color="#b4553c" if k % 2 else "#3f6ea3").move_to((-1.6 + .55 * k, y + 3.5, .5 + .25 * k)))
scene.add(P.Box(1.8, .05, 2.8, color="#8fd6ff", opacity=.35, roughness=.15).rotate(.35, axis=P.OUT).move_to((-1.7, 2.4, 1.4)),
          P.Box(2.4, .05, 3.4, color="#ffd27a", opacity=.35, roughness=.15).move_to((2, 10, 1.7)))
scene.add(P.Haze(half_at=11, color="#9fb3cf", floor=0, height=1.6))
scene.camera.set(look_at=(0, 6, 1.5), distance=14, azimuth=-90 * P.DEGREES, elevation=5 * P.DEGREES)
scene.wait(.5)
P.run(scene)
