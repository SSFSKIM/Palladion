import numpy as np, mesh
from through import crossings
from scenes import scene
import sys
r = scene(sys.argv[1], .0055)[3]; V, B, f = r['bodies'][-1]; E = mesh.edges(B)[0]
for t in (0, 1.4, 1.7, 1.85, 2., 3., 3.5, 4.5, 6., 7.): x = f(t); n = np.cross(x[B[:, 1]] - x[B[:, 0]], x[B[:, 2]] - x[B[:, 0]]); print(f't {t}: the arm crosses itself {len(crossings(x, E, x, B, True))} times')
