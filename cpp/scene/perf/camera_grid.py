"""Spike C's 2D camera scene (spikes/framevalues/scenes/camera_grid.py at 406a2fc50), written again
for N1's M4 rows; composed, nothing of the owner's material: a plane-like grid of lines and 400
small marks under the composition's view group, a few marks drawn on the screen outside it, and the
camera zooming in, holding, panning and holding. Writes <out>/camera_grid.wire.

    python3 cpp/scene/perf/camera_grid.py <out>
"""
import sys

import numpy as np
from palladion.core import Group, Path, Scene

s = Scene(fps=60)
beats = [s.beat(d) for d in (1.0, 2.0, 1.0, 2.0, 1.0)]  # hold, zoom, hold, pan, hold
s.timeline = s.seq(*beats)
view = Group(key="view")
for x in np.arange(-7.0, 7.01, 0.5):
    view.add(Path([0, 1], [[x, -4.0], [x, 4.0]], key=f"v{x:+.1f}"))
for y in np.arange(-4.0, 4.01, 0.5):
    view.add(Path([0, 1], [[-7.0, y], [7.0, y]], key=f"h{y:+.1f}"))
ang = np.linspace(0, 2 * np.pi, 13)
verbs = np.array([0] + [3] * 4 + [4], dtype=np.uint8)
rng = np.random.default_rng(7)
for i in range(400):
    cx, cy = rng.uniform(-6.5, 6.5), rng.uniform(-3.5, 3.5)
    pts = np.stack([np.cos(ang) * 0.06 + cx, np.sin(ang) * 0.06 + cy], axis=1)
    p = Path(verbs, pts, key=f"m{i}")
    p.fill_color = (0.9, 0.6, 0.2)
    p.fill_opacity = 1.0
    view.add(p)
hud = [Path([0, 1, 1, 1, 4], [[-7.0, 3.6], [-5.0, 3.6], [-5.0, 3.9], [-7.0, 3.9]], key=f"hud{k}") for k in range(3)]
for k, h in enumerate(hud):
    h.translation = (0.0, -0.4 * k, 0.0)
view.tween("scale", to=(3.0, 3.0, 1.0), during=beats[1], rate=lambda a: a * a * (3 - 2 * a))
view.tween("translation", to=(-4.0, 2.0, 0.0), during=beats[3], rate=lambda a: a * a * (3 - 2 * a))
s.add(view, *hud)
s.view_group = view
s.write_wire(f"{sys.argv[1]}/camera_grid.wire")
