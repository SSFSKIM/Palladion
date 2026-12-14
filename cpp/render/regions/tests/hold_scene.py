"""A closed scene with a hold, a move, a hold, a return and a hold."""
import sys
from pathlib import Path as File

import numpy as np
from palladion.core import Scene, Path

s = Scene(fps=60)
a, b, c, d, e = (s.beat(t) for t in (1, .25, 1, .25, 1))
s.timeline = s.seq(a, b, c, d, e)
for i in range(101):
    pt = np.array([[0, 0], [.54, .06], [.56, .6], [.05, .58]], np.float64)
    p = Path(np.array([0, 1, 1, 1, 4], np.uint8), pt)
    p.fill_color = (0.2, .4, .8) if i<100 else (1, .8, 0)
    p.fill_opacity = .8
    p.stroke_width = 0.
    if i == 100:
        start = (-3., 0., 0.)
        p.translation = start
        p.tween("translation", to=(3., 0., 0.), during=b)
        p.tween("translation", to=start, during=d)
    else:
        p.translation = ((i%10-5)*.62,(i//10-5)*.62,0.)
    s.add(p)
s.write_wire(File(sys.argv[1]))
