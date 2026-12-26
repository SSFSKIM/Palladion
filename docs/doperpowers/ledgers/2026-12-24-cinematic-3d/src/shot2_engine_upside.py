import numpy as np, palladion as P
top = np.zeros((64, 64, 3), np.uint8); top[:32] = (255, 40, 40); top[32:] = (40, 80, 255)                      # red above, blue below
sq = lambda x, **k: P.Mesh([(x - 1, 0, -1), (x + 1, 0, -1), (x + 1, 0, 1), (x - 1, 0, 1)], [(0, 1, 2), (0, 2, 3)], normals=[(0, -1, 0)] * 4, uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], double_sided=True, **k)
s = P.Scene(); s.camera.set(look_at=(0, 0, 0), distance=7, azimuth=-P.PI / 2, elevation=0, fov=.6)
s.add(sq(-1.2, color=P.ImagePaint(top)), sq(1.2, material=P.ShaderMaterial("shot2_engine_upside.slang", "Shown", look=np.dstack([top, np.full((64, 64), 255, np.uint8)]), smooth=P.ShaderSampler()))); s.wait(1); P.run(s)
