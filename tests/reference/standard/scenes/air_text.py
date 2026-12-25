"""White words in space before a bright glow: along their edge a pixel is part white and part glow. They lean a little, so that
every share of a pixel comes up."""
import palladion as P
from palladion.core import Light

scene = P.Scene(fps=60, background="#05070c")
sky = Light(kind="sky", color="#46597c", casts_shadows=True)
sky.illuminance = .4
scene.add(P.Box(16, .2, 9, color="#3a4356").move_to((0, 3, 0)), P.Mobject(sky))
scene.add(P.Halo((-1.2, 1, .1), 2.2, "#ff9a3c", strength=3), P.Halo((1.3, 1, 0), 2, "#4aa0ff", strength=3))
words = P.InWorld(P.Text("GLOW", font_size=125, color=P.WHITE))
words.rotate(6 * P.DEGREES, about_point=P.ORIGIN).rotate(P.PI / 2, axis=P.RIGHT, about_point=P.ORIGIN)
scene.add(words.shift((0, -.5, 0)))
scene.camera.set(look_at=(0, 0, 0), distance=8, azimuth=-90 * P.DEGREES, elevation=0)
scene.wait(.5)
P.run(scene)
