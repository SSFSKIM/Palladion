"python3 row0.py --build --out out/row0        KIND=Card|Bent : is a material on copies tried with what its rows have, or with zeros?"
import os, numpy as np, palladion as P
from palladion.core import Light
scene = P.Scene(); sun = P.Mobject(Light(kind="directional", casts_shadows=True)); scene.add(sun); kind = os.environ.get("KIND", "Card")
rows = P.Rows(place=np.array([[-1., 0, 0], [1, 0, 0]]), face=np.array([[0., 0, 1], [1, 0, 0]]))
scene.add(P.Copies(lambda r: P.Box(1, 1, .1, material=P.ShaderMaterial("row0.slang", kind, face=r.face, **({"lamps": sun} if kind == "Card" else {}))), rows)); scene.wait(1); P.run(scene)
