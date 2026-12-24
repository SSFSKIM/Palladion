"""A pattern that grows out of a few seeds: shaders that run in several passes, each reading what the one before it wrote.

`Coral` in `growth.slang` takes one step of a chemical reaction a pass, and `steps`, a number of the scene like any
other, says how many. `Glow` halves the picture until it is small and doubles it again; how often follows from its
radius and the size of the film.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402

LOOK = Path(__file__).parent / "growth.slang"


def build():
    s = P.Scene(fps=30)
    s.add(P.FullScreenRectangle(fill_color=P.RadialGradient("#12283a", "#060a12"), fill_opacity=1, stroke_width=0))
    coral = P.ShaderTexture(LOOK, "Coral", size=(448, 252), steps=1, feed=.0545, decay=.062)
    relief = P.ShaderEffect(LOOK, "Relief", pattern=coral, coral="#c2375a", tip="#ffc9a3", values={"light": .25})
    glow = P.ShaderEffect(LOOK, "Glow", radius=.4, amount=.4)
    s.camera.add_effects(relief, glow)

    s.play(coral.animate(run_time=8, rate_func=P.smooth).set(steps=3600))
    s.play(glow.animate(run_time=1.5).set(radius=.7, amount=.3))
    s.wait(.5)
    return s


if __name__ == "__main__":
    P.run(build())
