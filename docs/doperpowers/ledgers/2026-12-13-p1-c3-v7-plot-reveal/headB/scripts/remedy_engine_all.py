"""Head B, the engine side of the remedy's check (palladion-cpu, the head's release build): the three scenes
`_check_warps` refuses for a traced plot, written again with the path its remedy makes (`_PLOT_WARP_REMEDY`,
evaluated from the message's own text), evaluated at every frame at 30 fps; prints JSON, case -> frame -> the
path's points (Manim's layout, n x 3, scene coordinates) or null where the engine draws nothing.
    cd python && python3 remedy_engine_all.py > remedy_engine_all.json"""
import json
import tempfile
from pathlib import Path

from palladion import rate as R
from palladion.animation import ApplyMatrix, Create, Uncreate
from palladion.animation.creation import _PLOT_WARP_REMEDY
from palladion.animation.tests import golden
from palladion.mobject import VMobject
from palladion.plot import Axes
from palladion.timeline import AnimationGroup, Scene, Sequential

SHEAR = [[1.0, 0.5], [0.0, 1.0]]
CASES = {"after": lambda g: Sequential(ApplyMatrix(SHEAR, g, run_time=1), Uncreate(g, rate_func=R.linear, run_time=1)),
         "beside": lambda g: AnimationGroup(ApplyMatrix(SHEAR, g, run_time=1), Create(g, run_time=1)),
         "on a part": lambda g: Sequential(Create(g, rate_func=lambda t: 0.5 * t, run_time=1),
                                           ApplyMatrix(SHEAR, g, run_time=1))}
out = {}
for name, make in CASES.items():
    plot = Axes().plot(lambda x: x * x, x_range=(-2, 2))
    path = eval(_PLOT_WARP_REMEDY, {"VMobject": VMobject, "plot": plot})
    path.node.key = "path"
    s = Scene(fps=30)
    s.add(path)
    s.timeline = make(path)
    ev = golden.Evaluated("../build/release/cpp/ir/pld-ir", s, Path(tempfile.mkdtemp()))
    out[name] = {str(f): (ev.points("path", f).tolist() if ev.visible("path", f) else None) for f in range(len(ev.frames))}
print(json.dumps(out))
