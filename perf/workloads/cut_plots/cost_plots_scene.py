"""K5.d cost row, the clipped-plot case (C3): 20 unfilled SampledCurves of 10^4 samples each, under a
view group, each crossing the view (x in [-12, 12]), every one a clipped curve (Screen, fill opacity 0
and untracked: scene.cpp clips_curve). The plot clip's box reaches 2^7 frames from the frame's centre
on each axis (curve_clip_half_extents: about 1,820 x 1,024 units at 16:9), so a cut is real only past
it: ten are sines (y within 5.5, inside the box), ten are steep cubics y = 5000 ((x - x0) / 12)^3, both
ends past the box's y edges. Default stroke. Mode `plots`: the sines alone, nothing cut, every draw
below K5.d's switch (kRebaseM0 = 1024). Mode `plotscut`: the sines and the cubics; a cut plot's bounds
reach the box's edge, so its draws sit at the switch when still and pass it once the pan translates y.
Two variants:
  still: the view group set once at 1x (scale 1, translation 0), nothing moves;
  pan:   the view group at 2x, its translation tweened from (0, 0) to (-1, -0.5) over the beat.
Mode `plotsxcut`: the sines and ten near-horizontal lines y = y0 + 0.001 x over x in [-3000, 3000],
cut at the box's x edges (about 1,820 units), so their draws are past the switch even when still.
Usage: tools/env python3 perf/workloads/cut_plots/cost_plots_scene.py <out> <still|pan> <plots|plotscut|plotsxcut> (README.md)"""
import sys
import numpy as np
from palladion.core import Group, SampledCurve, Scene

out, variant, mode = sys.argv[1], sys.argv[2], sys.argv[3]
s = Scene(fps=60)
beat = s.timeline = s.beat(10.0)
view = Group(type_name="View")
if variant == "still":
    view.scale = (1.0, 1.0, 1.0)
    view.translation = (0.0, 0.0, 0.0)
elif variant == "pan":
    view.scale = (2.0, 2.0, 1.0)
    view.translation = (0.0, 0.0, 0.0)
    view.tween("translation", start=(0.0, 0.0, 0.0), to=(-1.0, -0.5, 0.0), during=beat)
else:
    raise SystemExit("variant: still or pan")
for k in range(20):
    if k % 2 == 0 or mode == "plots":  # a sine across the view, inside the clip's box
        a, b, c, y0 = 0.5 + 0.1 * k, 0.5 + 0.15 * k, 0.3 * k, -3.5 + 0.35 * k
        fn = lambda x, a=a, b=b, c=c, y0=y0: y0 + a * np.sin(b * x + c)
    elif mode == "plotsxcut":  # a near-horizontal line through the view, past the box's x edges
        y0 = -3.0 + 0.6 * k / 2
        fn = lambda x, y0=y0: y0 + 0.001 * x
    else:  # a steep cubic through the view, past the clip's box at both ends
        x0 = -3.0 + 0.6 * k / 2
        fn = lambda x, x0=x0: 5000.0 * ((x - x0) / 12.0) ** 3
    span = (-3000.0, 3000.0) if mode == "plotsxcut" and k % 2 else (-12.0, 12.0)
    p = SampledCurve(fn, span, 10000)
    p.fill_opacity = 0.0
    p.stroke_color = (0.2, 0.4, 0.8)
    view.add(p)
s.add(view)
s.view_group = view
s.write_wire(f"{out}/cost_{mode}_{variant}.wire")
