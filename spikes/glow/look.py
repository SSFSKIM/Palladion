"""One sheet of a scene's moments by the exact light."""
import sys
from glow import *
s = scenes.SCENES[sys.argv[1]]()
w = World(s)
r = [(f"t={t}", shown(w.at(t).picture(w.exact(2048)), s.exposure)) for t in s.times]
sheet([r[i:i + 3] for i in range(0, len(r), 3)], OUT / f"look-{s.name}.png")
print(len(w.body))
