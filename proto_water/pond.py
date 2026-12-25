import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))
import palladion as P
F = Path(__file__).parent / "pond.slang"
s = P.Scene(fps=12)
rings = P.ShaderField(F, "Rings", x=(-3, 3), y=(-3, 3), cells=(256, 256), range=(-.2, .2), seconds=s.time if hasattr(s, "time") else P.expr.time(),
                      half_side=3, drops=[(0, 0, 0, .15), (1.4, .8, .5, .1), (-1.2, -1, .9, .12), (-.8, 1.6, 1.3, .1)])
w = P.ParametricSurface(lambda u, v: (u, v, rings.at(u, v)), u_range=(-3, 3), v_range=(-3, 3), resolution=200,
                        material=P.ShaderMaterial(F, "Tinted", rings=rings, low="#0b3a55", high="#9fe3e0"))
s.add(w)
s.camera.set_view(phi=60 * P.DEGREES, theta=-60 * P.DEGREES) if hasattr(s.camera, "set_view") else None
s.wait(3)
P.run(s)
