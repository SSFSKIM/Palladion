"""Two black holes go round each other over the sheet of space-time, meet, and the ripple they leave runs out to the Earth.

The picture is traced ray by ray in look.slang: time is the one thing the scene moves there."""
import palladion as P
from palladion import expr as X

from earth_map import land

MERGER = 4.38                                        # when it is brightest, seconds

scene = P.Scene(fps=60)
t = X.time()
flash = X.exp(-X.maximum(t - MERGER, 0) / .13) * X.exp(-(X.minimum(t - MERGER, 0) / .09) ** 2)

scene.add(P.FullScreenRectangle(fill_color="#000000", fill_opacity=1, stroke_width=0))
turning = P.ShaderSampler(wrap=("repeat", "edge"))
galaxy = P.ShaderTexture("look.slang", "Galaxy", size=(4096, 2048), unused=0)
grainy = P.ShaderTexture("look.slang", "Streaks", size=(1024, 1024), unused=0)
face = P.ShaderTexture("look.slang", "Ground", size=(2048, 1024), land=land(), around=turning)
trace = P.ShaderEffect("look.slang", "Trace", t=t, samples=16, shutter=1 / 120, galaxy=galaxy, grainy=grainy, face=face,
                       around=turning, tiled=P.ShaderSampler(wrap="repeat"))
glow = [P.ShaderEffect("look.slang", "Glow", levels=levels, amount=amount * (1 + more * flash), tint=tint)
        for levels, amount, more, tint in ((2, .10, 0, "#ffffff"), (5, .05, 5, "#ffe2c4"), (7, .025, 26, "#ffc890"))]
finish = P.ShaderEffect("look.slang", "Finish", t=t, reach=1, reach_unit="pixels")
scene.camera.add_effects(trace, *glow, finish)
scene.wait(8)
P.run(scene)
