"""Three cards facing the camera, each with tangents of its own (red +x, green +y, blue +z), and the same numbers as (u, v) and a second (u, v). A material shows what it is handed."""
import numpy as np, palladion as P
from palladion.core import Surface, Light
from palladion.three_d.coloring import SurfaceHandle
scene = P.Scene(fill_light=0); scene.camera.set(look_at=(0, 0, 0), distance=8, azimuth=-P.PI / 2, elevation=0, fov=.8); l = Light(kind="directional"); l.illuminance = 1e-3; scene.add(P.Mobject(l))
for row, which in enumerate((0, 1, 2)):
    m = P.ShaderMaterial("tangent.slang", "Show", which=which)
    for i, n in enumerate(np.eye(3)):
        V = np.array([(-.8, 0, -.5), (.8, 0, -.5), (.8, 0, .5), (-.8, 0, .5)]) + (2 * i - 2, 0, 1.3 - 1.3 * row); s = SurfaceHandle(Surface(positions=V, indices=[(0, 1, 2), (0, 2, 3)], uvs=np.tile(n[:2], (4, 1)), uvs2=np.tile([n[2], 0], (4, 1)), tangents=np.tile([*n, 1], (4, 1)), double_sided=True, casts_shadows=False, type_name="Mesh")); s.material = m; scene.add(s)
scene.wait(1); P.run(scene)
