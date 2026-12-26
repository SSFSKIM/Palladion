"""How many soft cards may lie over one another. python3 layers.py <count> --at 0 --size 1920x1080 --out o"""
import sys, numpy as np, palladion as P
n = int(sys.argv.pop(1)); a = np.full((8, 8, 4), 255, np.uint8); a[..., 3] = 60
scene = P.Scene(); scene.camera.set(look_at=(0, 0, 0), distance=9, azimuth=-P.PI / 2, elevation=0, fov=.6)
rows = P.Rows(place=np.c_[np.zeros(n), np.linspace(0, 1, n), np.zeros(n)])
scene.add(P.Copies(P.Mesh([(-9, 0, -6), (9, 0, -6), (9, 0, 6), (-9, 0, 6)], [(0, 1, 2), (0, 2, 3)], uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], color=P.ImagePaint(a), casts_shadows=False), rows)); scene.wait(1); P.run(scene)
