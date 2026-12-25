"""Light and mist that are shown as they were given (`unlit=True`), over a card in the world and over solids that lamps light."""
import palladion as P
from palladion.core import Light

scene = P.Scene(fps=60, background="#12161f")
sun, sky = Light(kind="directional", color="#fff1dc", casts_shadows=True), Light(kind="sky", color="#5d7396", casts_shadows=True)
sun.translation, sky.illuminance = (-4, -6, 7), .7
scene.add(P.Box(60, 60, .1, color="#7a7f88").move_to((0, 22, -.05)), P.Mobject(sun.aim((0, 0, 0), illuminance=2.5)), P.Mobject(sky))

panel = P.RoundedRectangle(corner_radius=.2, width=3.4, height=2.4, fill_color="#2f4a66", fill_opacity=1, stroke_width=0)
words = P.Text("CARD", font_size=80, color="#f2ead8")
card = P.InWorld(P.VGroup(panel, words)).rotate(P.PI / 2, axis=P.RIGHT, about_point=P.ORIGIN).move_to((-1.7, .6, 1.6))
scene.add(card, P.Sphere((1.6, .4, .9), .9, color="#c9cdd4", roughness=.5), P.Box(1, 1, 1.5, color="#3f7fd6").move_to((3.3, .8, .75)))

scene.add(P.Halo((-.2, -.6, 1.7), 1.7, "#ff1a4d", strength=1.2, unlit=True),       # strongly coloured, half before the card
          P.Halo((2.45, -.3, 1.5), 1.6, "#ffe2a6", strength=1, unlit=True),         # partly before the ball and the box, partly behind
          P.LightCone((-3.3, -.4, 3.6), (-2.1, -.4, .2), radius=.8, color="#35d0ff", strength=.4, unlit=True),
          P.Haze(half_at=12, color="#3b62b8", floor=0, height=.5, unlit=True))
scene.camera.set(look_at=(0, 0, 1.7), distance=11.5, azimuth=-90 * P.DEGREES, elevation=9 * P.DEGREES)
scene.wait(.5)
P.run(scene)
