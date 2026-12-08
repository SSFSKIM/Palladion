"""K1.e stand-in for W-illus: 10^4 static paths (closed cubic loops) under 100 groups,
one beat, nothing animated. Writes <out>/static_paths.wire."""
import sys
import numpy as np
from palladion.core import Group, Path, Scene

N = int(sys.argv[2]) if len(sys.argv) > 2 else 10000
s = Scene(fps=60)
s.timeline = s.beat(10.0)
verbs = np.array([0] + [3] * 8 + [4], dtype=np.uint8)
ang = np.linspace(0, 2 * np.pi, 25)
groups = []
for g in range(100):
    grp = Group(type_name="Illustration")
    grp.translation = (float(g % 10) - 5.0, float(g // 10) - 5.0, 0.0)
    for i in range(N // 100):
        pts = np.stack([np.cos(ang) * 0.05 + 0.01 * i, np.sin(ang) * 0.05], axis=1)
        p = Path(verbs, pts)
        p.fill_color = (0.2, 0.4, 0.8)
        p.fill_opacity = 1.0
        grp.add(p)
    groups.append(grp)
s.add(*groups)
s.write_wire(f"{sys.argv[1]}/static_paths.wire")
